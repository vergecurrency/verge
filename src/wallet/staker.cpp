// Copyright (c) 2026 Verge
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <wallet/staker.h>

#include <chain.h>
#include <chainparams.h>
#include <chainparamsbase.h>
#include <consensus/validation.h>
#include <miner.h>
#include <net.h>
#include <policy/policy.h>
#include <protocol.h>
#include <pos/consensus.h>
#include <pos/crypto.h>
#include <pos/pqcrypto.h>
#include <pos/validation.h>
#include <pos/votepool.h>
#include <random.h>
#include <shutdown.h>
#include <support/cleanse.h>
#include <timedata.h>
#include <util/moneystr.h>
#include <validation.h>
#include <wallet/coincontrol.h>
#include <wallet/wallet.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <exception>
#include <limits>
#include <map>
#include <mutex>
#include <set>

namespace {

using PublicKeyBytes = std::array<unsigned char, pos::SCHNORR_PUBLIC_KEY_SIZE>;
bool ShouldAttemptAutomaticBond(CWallet& wallet)
{
    const int64_t now = GetTime();
    LOCK(wallet.cs_wallet);
    return wallet.MarkAutomaticBondAttempt(now);
}

bool HasStakingPeer()
{
    return Params().NetworkIDString() == CBaseChainParams::REGTEST ||
        (g_connman &&
         g_connman->GetNodeCount(CConnman::CONNECTIONS_ALL) > 0);
}

bool BuildVote(CWallet& wallet, const pos::State& state, const COutPoint& bond_outpoint,
               const CKey& key, const CBlockIndex* head,
               const CBlockIndex* final_pow, const pos::SlotInfo& current_slot,
               const Consensus::Params& params, pos::CheckpointVote& vote)
{
    const pos::Checkpoint* source = state.LatestJustified();
    const pos::Checkpoint* target = state.LatestCheckpoint();
    if (source == nullptr || target == nullptr || source->root == target->root ||
        target->epoch == pos::FINAL_POW_CHECKPOINT_EPOCH) {
        return false;
    }
    const uint64_t snapshot_epoch = pos::GetRequiredSnapshotEpoch(
        target->epoch, params.nPoSSnapshotDelayEpochs);
    const pos::StakeSnapshot* snapshot = state.FindSnapshot(snapshot_epoch);
    if (snapshot == nullptr) return false;
    const auto member = std::lower_bound(
        snapshot->entries.begin(), snapshot->entries.end(), bond_outpoint,
        [](const pos::SnapshotEntry& entry, const COutPoint& outpoint) {
            return entry.outpoint < outpoint;
        });
    if (member == snapshot->entries.end() ||
        member->outpoint != bond_outpoint) return false;
    pos::SlotInfo head_slot;
    if (!pos::GetSlotInfo(final_pow->nTime, head->nTime, params, head_slot) ||
        head_slot.global_slot >= current_slot.global_slot) return false;

    vote.bond_outpoint = bond_outpoint;
    vote.snapshot_epoch = snapshot_epoch;
    vote.source_epoch = source->epoch;
    vote.source_checkpoint_root = source->root;
    vote.target_epoch = target->epoch;
    vote.target_checkpoint_root = target->root;
    vote.head_slot = head_slot.global_slot;
    vote.head_block_root = head->GetBlockHash();
    pos::experimental::MLDSA44Key pq_key;
    vote.version = pos::HYBRID_POS_OBJECT_VERSION;
    if (!wallet.GetPQKey(member->bond.data.pq_signing_key_id, pq_key) ||
        !pq_key.GetPublicKey(vote.pq_public_key)) return false;
    vote.pq_signature.resize(pos::MLDSA44_SIGNATURE_SIZE);
    if (!wallet.RecordPoSVoteSigning(params, vote,
                                    member->bond.data.signing_public_key)) return false;
    unsigned char auxiliary[32];
    GetRandBytes(auxiliary, sizeof(auxiliary));
    unsigned char public_key[pos::SCHNORR_PUBLIC_KEY_SIZE];
    pos::experimental::HybridPublicKey hybrid_key;
    pos::experimental::HybridSignature hybrid_signature;
    const bool signed_vote = pos::experimental::SignHybrid(key.begin(), auxiliary, pq_key,
        params.nPoSNetworkId, pos::experimental::HybridPurpose::VOTE,
        pos::GetVoteSigningHash(vote), hybrid_key, hybrid_signature);
    std::copy(hybrid_key.schnorr.begin(), hybrid_key.schnorr.end(), public_key);
    std::copy(hybrid_signature.schnorr.begin(), hybrid_signature.schnorr.end(), vote.signature);
    vote.pq_public_key = std::move(hybrid_key.mldsa);
    vote.pq_signature = std::move(hybrid_signature.mldsa);
    memory_cleanse(auxiliary, sizeof(auxiliary));
    return signed_vote &&
        std::equal(public_key, public_key + pos::SCHNORR_PUBLIC_KEY_SIZE,
                   member->bond.data.signing_public_key);
}

} // namespace

bool TryStakeBlock(CWallet& wallet, uint256& block_hash, std::string& error,
                   bool force)
{
    block_hash.SetNull();
    if (ShutdownRequested()) {
        error = "shutdown requested";
        return false;
    }
    if (!HasStakingPeer()) {
        error = "no peers available for staking";
        return false;
    }
    pos::StakeProof proof;
    pos::BondRecord selected_bond;
    CKey selected_key;
    uint32_t block_time = 0;
    uint256 parent_hash;
    std::vector<pos::CheckpointVote> votes;
    std::vector<pos::BlockEquivocationEvidence> block_evidence;
    std::vector<pos::VoteEquivocationEvidence> vote_evidence;

    {
        LOCK2(cs_main, wallet.cs_wallet);
        if (!force && !wallet.IsStakingEnabled()) {
            error = "staking is disabled";
            return false;
        }
        if (wallet.IsLocked()) {
            error = "wallet is locked";
            return false;
        }
        if (!IsChainCurrentForServices()) {
            error = "chain is still synchronizing with the best known block";
            return false;
        }
        const Consensus::Params& params = Params().GetConsensus();
        CBlockIndex* tip = chainActive.Tip();
        if (tip == nullptr || !params.IsPoSActive(tip->nHeight + 1)) {
            error = "proof of stake is not active at the next height";
            return false;
        }
        parent_hash = tip->GetBlockHash();
        const CBlockIndex* final_pow =
            chainActive[params.nPoSActivationHeight - 1];
        if (final_pow == nullptr) {
            error = "final proof-of-work anchor is unavailable";
            return false;
        }
        const uint64_t slot_seconds = params.nPoSSlotSeconds;
        if (slot_seconds == 0) {
            error = "invalid slot duration";
            return false;
        }
        const uint64_t adjusted = static_cast<uint64_t>(GetAdjustedTime());
        const uint64_t candidate = (adjusted / slot_seconds) * slot_seconds;
        if (candidate <= tip->nTime ||
            candidate > std::numeric_limits<uint32_t>::max()) {
            error = "no new canonical slot is available";
            return false;
        }
        block_time = static_cast<uint32_t>(candidate);
        pos::SlotInfo slot;
        if (!pos::GetSlotInfo(final_pow->nTime, block_time, params, slot)) {
            error = "candidate time is not a canonical proof-of-stake slot";
            return false;
        }
        if (!wallet.MarkStakingAttempt(slot.global_slot, force)) {
            error = "current slot was already evaluated";
            return false;
        }

        pos::State state = GetPoSStateSnapshot();
        pos::StateUndo preparation_undo;
        if (state.FindEpochSeed(0) == nullptr &&
            tip->nHeight == params.nPoSActivationHeight - 1) {
            uint256 initial_seed;
            if (!pos::ComputeInitialEpochSeed(
                    params.nPoSNetworkId, params.nPoSActivationHeight,
                    params.hashGenesisBlock, state.InitialPoWEntropy(),
                    initial_seed) ||
                !state.SetEpochSeed(0, initial_seed, preparation_undo)) {
                error = "failed to derive the initial epoch seed";
                return false;
            }
        }
        if (!state.PrepareEpoch(slot.epoch, tip->nHeight + 1, params,
                                preparation_undo)) {
            error = "failed to prepare skipped epoch state";
            return false;
        }
        const uint256* stored_seed = state.FindEpochSeed(slot.epoch);
        if (stored_seed == nullptr) {
            error = "epoch seed is unavailable";
            return false;
        }
        const uint256 epoch_seed = *stored_seed;
        const uint64_t snapshot_epoch = pos::GetRequiredSnapshotEpoch(
            slot.epoch, params.nPoSSnapshotDelayEpochs);
        const pos::StakeSnapshot* snapshot = state.FindSnapshot(snapshot_epoch);
        if (snapshot == nullptr) {
            error = "required stake snapshot is unavailable";
            return false;
        }
        if (snapshot->total_value <= 0) {
            error = "required stake snapshot is empty";
            return false;
        }
        pos::StakeProof public_proof;
        if (!pos::BuildPublicStakeProof(*snapshot, params.nPoSNetworkId,
                                       epoch_seed, slot.global_slot, public_proof)) {
            error = "public stake selection failed";
            return false;
        }

        std::map<PublicKeyBytes, CKey> wallet_keys;
        for (const CKeyID& key_id : wallet.GetKeys()) {
            if (ShutdownRequested()) {
                error = "shutdown requested";
                return false;
            }
            CKey key;
            PublicKeyBytes public_key{};
            if (wallet.GetKey(key_id, key) &&
                pos::GetSchnorrPublicKey(key.begin(), public_key.data())) {
                wallet_keys.emplace(public_key, key);
            }
        }

        auto& vote_pool = pos::GetVotePool();
        vote_pool.Prune(slot.epoch);
        vote_pool.RemoveObsolete(state);
        const auto adds_checkpoint_weight = [&](const pos::CheckpointVote& vote) {
            const auto previous = state.LatestVotes().find(vote.bond_outpoint);
            return previous == state.LatestVotes().end() ||
                previous->second.source_epoch != vote.source_epoch ||
                previous->second.source_checkpoint_root != vote.source_checkpoint_root ||
                previous->second.target_epoch != vote.target_epoch ||
                previous->second.target_checkpoint_root != vote.target_checkpoint_root;
        };
        const auto start = std::upper_bound(snapshot->entries.begin(), snapshot->entries.end(),
            wallet.PoSVoteCursor(), [](const COutPoint& bond, const pos::SnapshotEntry& entry) {
                return bond < entry.outpoint;
            });
        const size_t start_index = start - snapshot->entries.begin();
        size_t attempts = 0;
        bool pool_full = false;
        const size_t vote_budget = pos::MaximumVotesForVersion(pos::HYBRID_POS_OBJECT_VERSION);
        // Rotate across all bonds, covering checkpoint weight before refreshing
        // heads. Bound durable signatures even when a wallet owns many bonds.
        for (int pass = 0; pass < 2 && !pool_full && attempts < vote_budget; ++pass) {
            for (size_t scanned = 0; scanned < snapshot->entries.size() && attempts < vote_budget; ++scanned) {
                const auto& entry = snapshot->entries[(start_index + scanned) % snapshot->entries.size()];
                if (ShutdownRequested()) {
                    error = "shutdown requested";
                    return false;
                }
                const auto* source = state.LatestJustified();
                const auto* target = state.LatestCheckpoint();
                if (source == nullptr || target == nullptr || source->root == target->root) break;
                pos::CheckpointVote proposed;
                proposed.bond_outpoint = entry.outpoint;
                proposed.source_epoch = source->epoch;
                proposed.source_checkpoint_root = source->root;
                proposed.target_epoch = target->epoch;
                proposed.target_checkpoint_root = target->root;
                if (adds_checkpoint_weight(proposed) != (pass == 0)) continue;
                if (pos::CheckBondEligibility(entry.outpoint, entry.bond, state,
                        slot.epoch, tip->nHeight + 1, params) != pos::ValidationError::NONE) continue;
                PublicKeyBytes signing_public_key{};
                std::copy(std::begin(entry.bond.data.signing_public_key),
                          std::end(entry.bond.data.signing_public_key), signing_public_key.begin());
                const auto owned = wallet_keys.find(signing_public_key);
                if (owned == wallet_keys.end()) continue;
                pos::CheckpointVote pending;
                if (vote_pool.GetForBond(entry.outpoint, pending)) {
                    if (state.CanApplyVote(pending) &&
                        pos::CheckVoteHead(pending, state, slot.global_slot) == pos::ValidationError::NONE &&
                        pos::FindVoteHead(pending, tip, params) != nullptr) continue;
                    vote_pool.Remove(pos::GetVoteSigningHash(pending));
                }
                if (!vote_pool.HasCapacity(pos::SERIALIZED_HYBRID_CHECKPOINT_VOTE_SIZE)) {
                    pool_full = true;
                    break;
                }
                ++attempts;
                pos::CheckpointVote vote;
                if (!BuildVote(wallet, state, entry.outpoint, owned->second, tip,
                               final_pow, slot, params, vote)) continue;
                const pos::VotePoolResult result = vote_pool.Add(vote);
                if (result == pos::VotePoolResult::FULL) {
                    pool_full = true;
                    break;
                }
                if (result != pos::VotePoolResult::ADDED && result != pos::VotePoolResult::REPLACED) continue;
                wallet.MarkPoSVoteSubmitted(entry.outpoint);
                if (g_connman) {
                    const CInv inv(MSG_POS_VOTE, pos::GetVoteSigningHash(vote));
                    g_connman->ForEachNode([&inv](CNode* node) { node->PushInventory(inv); });
                }
            }
        }

        votes = vote_pool.GetVotes(
            pos::MaximumVotesForVersion(pos::HYBRID_POS_OBJECT_VERSION),
            [&](const pos::CheckpointVote& vote) {
                return pos::CheckVoteHead(vote, state, slot.global_slot) ==
                    pos::ValidationError::NONE &&
                    pos::FindVoteHead(vote, tip, params) != nullptr &&
                    pos::CheckCheckpointVote(vote, state,
                        params.nPoSSnapshotDelayEpochs, slot.epoch,
                        tip->nHeight + 1, params.nPoSNetworkId) ==
                            pos::ValidationError::NONE;
            }, adds_checkpoint_weight);
        for (const pos::VoteEquivocationEvidence& evidence :
             pos::GetVoteEvidencePool().GetEvidence(
                 pos::MAX_EVIDENCE_PER_BLOCK)) {
            if (pos::CheckVoteEvidence(evidence, state, slot.epoch, params.nPoSNetworkId) ==
                pos::ValidationError::NONE) {
                vote_evidence.push_back(evidence);
            }
        }
        for (const pos::BlockEquivocationEvidence& evidence :
             pos::GetBlockEvidencePool().GetEvidence(
                 pos::RemainingEvidenceBudget(vote_evidence.size()))) {
            if (pos::CheckBlockEvidence(evidence, state,
                                        params.nPoSNetworkId,
                                        slot.global_slot) ==
                pos::ValidationError::NONE) {
                block_evidence.push_back(evidence);
            }
        }

        for (const pos::SnapshotEntry& entry : snapshot->entries) {
            if (ShutdownRequested()) {
                error = "shutdown requested";
                return false;
            }
            if (pos::CheckBondEligibility(entry.outpoint, entry.bond, state,
                    slot.epoch, tip->nHeight + 1, params) !=
                    pos::ValidationError::NONE) continue;
            PublicKeyBytes signing_public_key{};
            std::copy(entry.bond.data.signing_public_key,
                      entry.bond.data.signing_public_key +
                          pos::SCHNORR_PUBLIC_KEY_SIZE,
                      signing_public_key.begin());
            const auto owned = wallet_keys.find(signing_public_key);
            if (owned == wallet_keys.end()) continue;

            if (entry.outpoint != public_proof.bond_outpoint) continue;
            proof = public_proof;
            CBlock eligibility;
            eligibility.posExtension.stake_proof = proof;
            if (pos::CheckStakeEligibility(eligibility, *snapshot, params) !=
                pos::ValidationError::NONE) continue;
            selected_bond = entry.bond;
            selected_key = owned->second;
            break;
        }
    }

    if (!selected_key.IsValid()) {
        error = "wallet has no eligible bond in the current slot";
        return false;
    }
    if (ShutdownRequested()) {
        error = "shutdown requested";
        return false;
    }
    std::unique_ptr<CBlockTemplate> block_template;
    bool signing_refused = false;
    {
        // Acquire the wallet before the assembler takes mempool.cs. The guard
        // synchronously records authorization while these locks remain held.
        LOCK2(cs_main, wallet.cs_wallet);
        if (!IsChainCurrentForServices()) {
            error = "chain is still synchronizing with the best known block";
            return false;
        }
        pos::experimental::MLDSA44Key pq_key;
        if (!wallet.GetPQKey(selected_bond.data.pq_signing_key_id, pq_key)) {
            error = "post-quantum block signing key is unavailable";
            return false;
        }
        block_template = BlockAssembler(Params()).CreateNewPoSBlock(
            proof, selected_bond, selected_key.begin(), block_time, parent_hash,
            [&](const pos::BlockAuthorization& authorization) {
                signing_refused = !wallet.RecordPoSBlockSigning(
                    Params().GetConsensus(), proof, authorization);
                return !signing_refused;
            }, votes, block_evidence, vote_evidence, &pq_key);
    }
    if (!block_template) {
        error = signing_refused
            ? "staking signing protection refused a conflicting or older block"
            : "failed to construct proof-of-stake block template";
        return false;
    }
    const std::shared_ptr<const CBlock> block =
        std::make_shared<const CBlock>(block_template->block);
    if (ShutdownRequested()) {
        error = "shutdown requested";
        return false;
    }
    if (!ProcessNewBlock(Params(), block, true, nullptr)) {
        error = "proof-of-stake block was not accepted";
        return false;
    }
    pos::BlockEquivocationEvidence detected;
    const pos::VotePoolResult authorization_result =
        pos::GetBlockAuthorizationPool().Add(
            block->posExtension.authorization, &detected);
    if (authorization_result == pos::VotePoolResult::CONFLICT) {
        if (pos::GetBlockEvidencePool().Add(detected) ==
                pos::VotePoolResult::ADDED && g_connman) {
            const CInv inv(MSG_POS_BLOCK_EVIDENCE,
                           pos::GetBlockEvidenceId(detected));
            g_connman->ForEachNode(
                [&inv](CNode* node) { node->PushInventory(inv); });
        }
    }
    block_hash = block->GetHash();
    return true;
}

bool EnsureAutomaticStakeBond(CWallet& wallet, uint256& txid,
                              CAmount& amount, std::string& error)
{
    txid.SetNull();
    amount = 0;
    if (ShutdownRequested()) {
        error = "shutdown requested";
        return false;
    }
    if (!HasStakingPeer()) {
        error = "no peers available for staking";
        return false;
    }
    LOCK2(cs_main, wallet.cs_wallet);
    if (!wallet.IsStakingEnabled()) {
        error = "staking is disabled";
        return false;
    }
    if (wallet.IsLocked()) {
        error = "wallet is locked";
        return false;
    }
    if (!IsChainCurrentForServices()) {
        error = "chain is still synchronizing with the best known block";
        return false;
    }

    const Consensus::Params& params = Params().GetConsensus();
    if (!params.ArePoSBondRulesActive(chainActive.Height() + 1)) {
        error = strprintf("bond rules activate at height %d",
                          params.nPoSBondRulesHeight);
        return false;
    }

    for (const auto& item : wallet.mapWallet) {
        if (ShutdownRequested()) {
            error = "shutdown requested";
            return false;
        }
        const CWalletTx& wallet_tx = item.second;
        if (wallet_tx.GetDepthInMainChain() < 0) continue;
        for (uint32_t i = 0; i < wallet_tx.tx->vout.size(); ++i) {
            pos::BondData bond;
            if (wallet_tx.GetDepthInMainChain() == 0 &&
                wallet_tx.InMempool() &&
                pos::ParseBondScript(wallet_tx.tx->vout[i].scriptPubKey, bond) &&
                !wallet.IsSpent(item.first, i)) {
                return true;
            }
        }
    }

    std::vector<COutput> coins;
    wallet.AvailableCoins(coins, true, nullptr, 1, MAX_MONEY, MAX_MONEY, 0,
                          params.nPoSStakeMaturity);
    std::sort(coins.begin(), coins.end(), [](const COutput& a, const COutput& b) {
        return a.tx->tx->vout[a.i].nValue > b.tx->tx->vout[b.i].nValue;
    });
    CAmount mature_balance = 0;
    CAmount selected_balance = 0;
    // Bound legacy inputs well below the standard transaction weight limit.
    static constexpr size_t MAX_AUTOMATIC_BOND_INPUTS = 100;
    size_t selected_inputs = 0;
    size_t selected_size = 0;
    const size_t input_size_budget = MAX_STANDARD_TX_WEIGHT / 4 - 1000;
    CCoinControl coin_control;
    coin_control.m_min_depth = params.nPoSStakeMaturity;
    for (const COutput& coin : coins) {
        if (ShutdownRequested()) {
            error = "shutdown requested";
            return false;
        }
        pos::BondData bond;
        const CTxOut& output = coin.tx->tx->vout[coin.i];
        if (coin.fSpendable &&
            !pos::ParseBondScript(output.scriptPubKey, bond)) {
            mature_balance += output.nValue;
            const int input_size = CalculateMaximumSignedInputSize(output, &wallet);
            if (input_size > 0 && selected_inputs < MAX_AUTOMATIC_BOND_INPUTS &&
                static_cast<size_t>(input_size) <= input_size_budget - selected_size) {
                selected_balance += output.nValue;
                selected_size += input_size;
                coin_control.Select(COutPoint(coin.tx->GetHash(), coin.i));
                ++selected_inputs;
            }
        }
    }
    const CAmount reserve = wallet.GetStakingReserveBalance();
    if (mature_balance <= reserve ||
        mature_balance - reserve < params.nPoSMinStake) {
        error = "mature balance above the staking reserve is below the minimum bond";
        return false;
    }
    if (std::min(selected_balance, mature_balance - reserve) < params.nPoSMinStake) {
        error = "size-limited automatic bond is below the minimum stake";
        return false;
    }

    if (wallet.GetPQKeyPoolSize(true) < 3 &&
        !(wallet.IsPQHDSeedBackedUp() && wallet.TopUpPQKeyPool(3))) {
        error = "PQ internal key pool needs a backup: unlock the wallet and save a new complete wallet backup before bonding";
        return false;
    }
    WalletBatch batch(wallet.GetDBHandle());
    const CPubKey staking_pubkey = wallet.GenerateNewKey(batch);
    CKey staking_key;
    if (!wallet.GetKey(staking_pubkey.GetID(), staking_key)) {
        error = "failed to retrieve delegated staking key";
        return false;
    }
    pos::BondData bond;
    const bool keys_ok = pos::GetSchnorrPublicKey(staking_key.begin(), bond.signing_public_key);
    if (!keys_ok) {
        error = "failed to derive delegated staking credentials";
        return false;
    }
    CReserveKey pq_signing(&wallet), pq_reward(&wallet), pq_withdrawal(&wallet);
    {
        bond.version = 2;
        if (!pq_signing.GetReservedPQKey(bond.pq_signing_key_id) ||
            !pq_reward.GetReservedPQKey(bond.pq_reward_key_id) ||
            !pq_withdrawal.GetReservedPQKey(bond.pq_withdrawal_key_id)) {
            error = "PQ internal key pool needs a backup before bonding";
            return false;
        }
        wallet.SetAddressBook(PQKeyHash(bond.pq_reward_key_id), "staking rewards", "receive");
        wallet.SetAddressBook(PQKeyHash(bond.pq_withdrawal_key_id), "staking withdrawal", "receive");
    }

    // Keep the reserve across all batches, rather than subtracting it per batch.
    amount = std::min(selected_balance, mature_balance - reserve);
    std::vector<CRecipient> recipients{
        CRecipient{pos::GetBondScript(bond), amount, true}};
    CReserveKey change_key(&wallet);
    CAmount fee = 0;
    int change_position = -1;
    CTransactionRef tx;
    if (!wallet.CreateTransaction(recipients, tx, change_key, fee,
                                  change_position, error, coin_control)) {
        amount = 0;
        return false;
    }
    for (const CTxOut& output : tx->vout) {
        pos::BondData parsed;
        if (pos::ParseBondScript(output.scriptPubKey, parsed)) {
            amount = output.nValue;
            break;
        }
    }
    if (amount < params.nPoSMinStake) {
        error = "automatic bond amount after fees is below the minimum stake";
        amount = 0;
        return false;
    }
    CValidationState validation_state;
    mapValue_t metadata;
    metadata["pos_staking_key"] = HexStr(staking_pubkey);
    metadata["pos_automatic_bond"] = "1";
    if (ShutdownRequested()) {
        error = "shutdown requested";
        amount = 0;
        return false;
    }
    pq_signing.KeepKey();
    pq_reward.KeepKey();
    pq_withdrawal.KeepKey();
    if (!wallet.CommitTransaction(tx, std::move(metadata), {}, "", change_key,
                                  g_connman.get(), validation_state) ||
        !validation_state.IsValid()) {
        error = strprintf("automatic bond transaction rejected: %s",
                          FormatStateMessage(validation_state));
        amount = 0;
        return false;
    }
    txid = tx->GetHash();
    return true;
}

StakeSigningKeys GetStakeSigningKeys(const CWallet& wallet)
{
    StakeSigningKeys keys;
    for (const CKeyID& id : wallet.GetKeys()) {
        CPubKey pubkey;
        if (!wallet.GetPubKey(id, pubkey) || pubkey.size() < 33) continue;
        // A Schnorr public key is the X coordinate that follows the prefix byte.
        std::array<unsigned char, 32> key;
        std::copy(pubkey.begin() + 1, pubkey.begin() + 33, key.begin());
        keys.insert(key);
    }
    return keys;
}

bool HaveStakeSigningKeys(const CWallet& wallet, const StakeSigningKeys& keys, const pos::BondData& bond)
{
    std::array<unsigned char, 32> key;
    static_assert(sizeof(bond.signing_public_key) == sizeof(key), "Schnorr public key size");
    std::copy(std::begin(bond.signing_public_key), std::end(bond.signing_public_key), key.begin());
    return keys.count(key) != 0 && (bond.version != 2 || wallet.HavePQKey(bond.pq_signing_key_id));
}

static std::vector<WalletUnbondingInfo> GetWalletUnbondingsLocked(CWallet& wallet)
{
    AssertLockHeld(cs_main);
    AssertLockHeld(wallet.cs_wallet);
    std::vector<WalletUnbondingInfo> result;
    const int64_t next_height = static_cast<int64_t>(chainActive.Height()) + 1;
    for (const auto& item : wallet.mapWallet) {
        const CWalletTx& tx = item.second;
        const int depth = tx.GetDepthInMainChain();
        if (depth < 0 || tx.isAbandoned()) continue;
        for (uint32_t i = 0; i < tx.tx->vout.size(); ++i) {
            pos::UnbondData unbond;
            if (wallet.IsSpent(item.first, i) ||
                !pos::ParseUnbondScript(tx.tx->vout[i].scriptPubKey, unbond) ||
                !(unbond.version == 2 ? wallet.HavePQKey(unbond.pq_withdrawal_key_id) : wallet.HaveKey(CKeyID(unbond.withdrawal_key_id)))) continue;
            WalletUnbondingInfo info;
            info.txid = item.first;
            info.vout = i;
            info.amount = tx.tx->vout[i].nValue;
            info.confirmations = depth;
            info.encoded_unlock_height = unbond.unlock_height;
            info.unlock_height = tx.GetUnbondUnlockHeight(unbond);
            info.blocks_until_unlock = std::max<int64_t>(
                0, info.unlock_height - next_height);
            info.withdrawal_key_id = unbond.withdrawal_key_id;
            info.pq_withdrawal_key_id = unbond.pq_withdrawal_key_id;
            result.push_back(std::move(info));
        }
    }
    return result;
}

std::vector<WalletUnbondingInfo> GetWalletUnbondings(CWallet& wallet)
{
    LOCK2(cs_main, wallet.cs_wallet);
    return GetWalletUnbondingsLocked(wallet);
}

std::vector<WalletStakeBondInfo> GetWalletStakeBonds(CWallet& wallet)
{
    LOCK2(cs_main, wallet.cs_wallet);
    std::vector<WalletStakeBondInfo> bonds;
    const CBlockIndex* tip = chainActive.Tip();
    if (tip == nullptr) return bonds;

    pos::State state = GetPoSStateSnapshot();
    const Consensus::Params& params = Params().GetConsensus();
    const std::vector<WalletUnbondingInfo> unbondings = GetWalletUnbondingsLocked(wallet);
    std::set<COutPoint> pending_bonds;
    for (const WalletUnbondingInfo& unbond : unbondings) {
        if (unbond.confirmations != 0) continue;
        const CWalletTx* tx = wallet.GetWalletTx(unbond.txid);
        if (tx == nullptr) continue;
        for (const CTxIn& input : tx->tx->vin) {
            pending_bonds.insert(input.prevout);
        }
    }
    uint64_t eligibility_epoch = 0;
    const pos::StakeSnapshot* snapshot =
        state.FindSnapshot(pos::INITIAL_SNAPSHOT_EPOCH);
    const CBlockIndex* final_pow = params.nPoSActivationHeight > 0
        ? chainActive[params.nPoSActivationHeight - 1] : nullptr;
    if (final_pow != nullptr && params.IsPoSActive(tip->nHeight + 1) &&
        params.nPoSSlotSeconds > 0) {
        const uint64_t candidate = std::max(
            static_cast<uint64_t>(std::max<int64_t>(0, GetAdjustedTime())) /
                params.nPoSSlotSeconds,
            static_cast<uint64_t>(tip->nTime) / params.nPoSSlotSeconds + 1) *
            params.nPoSSlotSeconds;
        pos::SlotInfo slot;
        pos::StateUndo undo;
        snapshot = nullptr;
        if (candidate <= std::numeric_limits<uint32_t>::max() &&
            pos::GetSlotInfo(final_pow->nTime,
                             static_cast<uint32_t>(candidate), params, slot) &&
            state.PrepareEpoch(slot.epoch, tip->nHeight + 1, params, undo)) {
            eligibility_epoch = slot.epoch;
            snapshot = state.FindSnapshot(pos::GetRequiredSnapshotEpoch(
                slot.epoch, params.nPoSSnapshotDelayEpochs));
        }
    }

    for (const auto& item : state.Bonds()) {
        const COutPoint& outpoint = item.first;
        const pos::BondRecord& bond = item.second;
        if (!(bond.data.version == 2 ? wallet.HavePQKey(bond.data.pq_withdrawal_key_id) : wallet.HaveKey(CKeyID(bond.data.withdrawal_key_id)))) continue;
        if (pending_bonds.count(outpoint) != 0) continue;

        const bool in_snapshot = snapshot != nullptr &&
            std::any_of(snapshot->entries.begin(), snapshot->entries.end(),
                        [&outpoint](const pos::SnapshotEntry& entry) {
                            return entry.outpoint == outpoint;
                        });
        WalletStakeBondInfo info;
        info.txid = outpoint.hash;
        info.vout = outpoint.n;
        info.amount = bond.value;
        info.creation_height = bond.creation_height;
        info.confirmations = tip->nHeight >= bond.creation_height
            ? tip->nHeight - bond.creation_height + 1 : 0;
        info.mature = tip->nHeight >=
            static_cast<int64_t>(bond.creation_height) +
                params.nPoSStakeMaturity;
        info.eligibility_locked = state.IsEligibilityLocked(
            outpoint, eligibility_epoch, tip->nHeight + 1);
        info.withdrawal_locked = state.IsWithdrawalLocked(
            outpoint, tip->nHeight + 1);
        info.eligible = in_snapshot && !info.eligibility_locked;
        bonds.push_back(std::move(info));
    }
    for (const WalletUnbondingInfo& unbond : unbondings) {
        WalletStakeBondInfo info;
        info.txid = unbond.txid;
        info.vout = unbond.vout;
        info.amount = unbond.amount;
        info.confirmations = unbond.confirmations;
        info.unbond_pending = unbond.confirmations == 0;
        info.unlock_height = unbond.unlock_height;
        info.blocks_until_unlock = unbond.blocks_until_unlock;
        bonds.push_back(std::move(info));
    }
    return bonds;
}

bool UnbondWalletStake(CWallet& wallet, const uint256& txid, uint32_t vout,
                       WalletUnbondResult& result, std::string& error)
{
    result = WalletUnbondResult{};
    wallet.BlockUntilSyncedToCurrentChain();
    LOCK2(cs_main, wallet.cs_wallet);
    if (wallet.IsLocked()) {
        error = "wallet is locked";
        return false;
    }
    if (!IsChainCurrentForServices()) {
        error = "chain is still synchronizing with the best known block";
        return false;
    }

    const Consensus::Params& params = Params().GetConsensus();
    if (!params.ArePoSBondRulesActive(chainActive.Height() + 1)) {
        error = strprintf("bond rules activate at height %d",
                          params.nPoSBondRulesHeight);
        return false;
    }

    const COutPoint outpoint(txid, vout);
    const Coin& coin = pcoinsTip->AccessCoin(outpoint);
    if (coin.IsSpent()) {
        error = "bond output does not exist or is already spent";
        return false;
    }
    pos::BondData bond;
    if (!pos::ParseBondScript(coin.out.scriptPubKey, bond)) {
        error = "selected output is not a proof-of-stake bond";
        return false;
    }
    if (!(bond.version == 2 ? wallet.HavePQKey(bond.pq_withdrawal_key_id) : wallet.HaveKey(CKeyID(bond.withdrawal_key_id)))) {
        error = "wallet does not control the withdrawal key";
        return false;
    }
    if (wallet.IsSpent(txid, vout)) {
        error = "bond already has a pending spend";
        return false;
    }
    if (GetPoSStateView().IsWithdrawalLocked(
            outpoint, chainActive.Height() + 1)) {
        error = "bond withdrawal is locked by equivocation evidence";
        return false;
    }
    const int64_t unlock_height = static_cast<int64_t>(chainActive.Height()) +
        1 + params.nPoSUnbondingBlocks;
    if (unlock_height > std::numeric_limits<uint32_t>::max()) {
        error = "unbond height is out of range";
        return false;
    }

    pos::UnbondData unbond_data;
    unbond_data.version = bond.version;
    unbond_data.pq_withdrawal_key_id = bond.pq_withdrawal_key_id;
    unbond_data.unlock_height = static_cast<uint32_t>(unlock_height);
    unbond_data.withdrawal_key_id = bond.withdrawal_key_id;
    const CAmount principal = coin.out.nValue;
    std::vector<CRecipient> recipients{
        CRecipient{pos::GetUnbondScript(unbond_data), principal, false}};
    CCoinControl coin_control;
    coin_control.Select(outpoint);
    coin_control.fAllowOtherInputs = true;
    CReserveKey change_key(&wallet);
    CAmount fee = 0;
    int change_position = -1;
    CTransactionRef tx;
    if (!wallet.CreateTransaction(recipients, tx, change_key, fee,
                                  change_position, error, coin_control)) {
        LogPrintf("Unable to create unbond transaction for %s:%u: %s\n",
                  txid.ToString(), vout, error);
        return false;
    }
    CValidationState validation_state;
    if (!wallet.CommitTransaction(tx, {}, {}, "", change_key,
                                  g_connman.get(), validation_state) ||
        !validation_state.IsValid()) {
        error = strprintf("unbond transaction rejected: %s",
                          FormatStateMessage(validation_state));
        return false;
    }
    result.txid = tx->GetHash();
    result.unlock_height = unlock_height;
    result.amount = principal;
    return true;
}

void StakeWallets()
{
    if (ShutdownRequested()) return;
    for (const std::shared_ptr<CWallet>& wallet : GetWallets()) {
        if (ShutdownRequested()) return;
        try {
            uint256 bond_txid;
            CAmount bond_amount = 0;
            std::string bond_error;
            if (ShouldAttemptAutomaticBond(*wallet) &&
                EnsureAutomaticStakeBond(*wallet, bond_txid, bond_amount,
                                         bond_error) && !bond_txid.IsNull()) {
                LogPrintf("Created automatic stake bond %s for %s with wallet %s\n",
                          bond_txid.ToString(), FormatMoney(bond_amount),
                          wallet->GetName());
            }
            uint256 block_hash;
            std::string error;
            if (TryStakeBlock(*wallet, block_hash, error)) {
                LogPrintf("Produced proof-of-stake block %s with wallet %s\n",
                          block_hash.ToString(), wallet->GetName());
            }
        } catch (const std::exception& exception) {
            LogPrintf("Staking worker error for wallet %s: %s\n",
                      wallet->GetName(), exception.what());
        } catch (...) {
            LogPrintf("Unknown staking worker error for wallet %s\n",
                      wallet->GetName());
        }
    }
}
