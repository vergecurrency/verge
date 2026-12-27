// Copyright (c) 2010 Satoshi Nakamoto
// Copyright (c) 2009-2017 The Bitcoin Core developers
// Copyright (c) 2018-2025 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <rpc/blockchain.h>

#include <amount.h>
#include <chainparams.h>
#include <checkpoints.h>
#include <coins.h>
#include <consensus/consensus.h>
#include <consensus/validation.h>
#include <validation.h>
#include <core_io.h>
#include <index/txindex.h>
#include <index/posutxo.h>
#include <key_io.h>
#include <net.h>
#include <net_processing.h>
#include <netbase.h>
#include <policy/feerate.h>
#include <policy/policy.h>
#include <pos/consensus.h>
#include <pos/primitives.h>
#include <pos/pqcrypto.h>
#include <pos/state.h>
#include <pos/validation.h>
#include <pos/votepool.h>
#include <primitives/transaction.h>
#include <rpc/server.h>
#include <script/pq.h>
#include <script/interpreter.h>
#include <streams.h>
#include <sync.h>
#include <timedata.h>
#include <txdb.h>
#include <txmempool.h>
#include <util/system.h>
#include <util/strencodings.h>
#include <version.h>
#include <hash.h>
#include <validationinterface.h>
#include <warnings.h>

#include <stdint.h>

#include <univalue.h>

#include <boost/algorithm/string.hpp>
#include <boost/thread/thread.hpp> // boost::thread::interrupt

#include <algorithm>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <limits>
#include <map>
#include <set>

struct CUpdatedBlock
{
    uint256 hash;
    int height;
};

static Mutex cs_blockchange;
static std::condition_variable cond_blockchange;
static CUpdatedBlock latestblock;

static UniValue PoSCheckpointToJSON(const pos::Checkpoint* checkpoint)
{
    UniValue result(UniValue::VOBJ);
    if (checkpoint == nullptr || checkpoint->root.IsNull()) return result;

    result.pushKV("epoch", checkpoint->epoch == pos::FINAL_POW_CHECKPOINT_EPOCH
        ? -1 : static_cast<int64_t>(checkpoint->epoch));
    result.pushKV("final_pow", checkpoint->epoch == pos::FINAL_POW_CHECKPOINT_EPOCH);
    result.pushKV("slot", checkpoint->slot);
    result.pushKV("hash", checkpoint->root.GetHex());
    const CBlockIndex* index = LookupBlockIndex(checkpoint->root);
    result.pushKV("height", index == nullptr ? -1 : index->nHeight);
    return result;
}

static const pos::StakeSnapshot* GetReportingSnapshot(
    const pos::State& state, const Consensus::Params& params,
    uint64_t& eligibility_epoch)
{
    eligibility_epoch = 0;
    if (!state.HasPoS()) {
        return state.FindSnapshot(pos::INITIAL_SNAPSHOT_EPOCH);
    }
    eligibility_epoch = state.LastPoSEpoch();
    return state.FindSnapshot(pos::GetRequiredSnapshotEpoch(
        eligibility_epoch, params.nPoSSnapshotDelayEpochs));
}

static int64_t PoSEpochToJSON(uint64_t epoch)
{
    return epoch == pos::INITIAL_SNAPSHOT_EPOCH ? -1 : static_cast<int64_t>(epoch);
}

CAmount g_pos_low_stake_warning = 0;

struct PoSAmountStats {
    uint64_t count{0};
    CAmount amount{0};
    bool overflow{false};

    void Add(CAmount value)
    {
        ++count;
        if (value < 0 || value > std::numeric_limits<CAmount>::max() - amount) {
            overflow = true;
        } else if (!overflow) {
            amount += value;
        }
    }

    UniValue ToJSON() const
    {
        UniValue result(UniValue::VOBJ);
        result.pushKV("count", count);
        result.pushKV("amount", overflow ? UniValue() : ValueFromAmount(amount));
        if (overflow) result.pushKV("amount_overflow", true);
        return result;
    }
};

static UniValue PoSBlockToJSON(const CBlock& block, const CBlockIndex* index)
{
    const pos::BlockExtension& extension = block.posExtension;
    const pos::StakeProof& proof = extension.stake_proof;
    UniValue result(UniValue::VOBJ);
    result.pushKV("version", static_cast<int>(extension.version));
    result.pushKV("global_slot", proof.slot);
    result.pushKV("snapshot_epoch", PoSEpochToJSON(proof.snapshot_epoch));
    result.pushKV("snapshot_root", proof.snapshot_root.GetHex());
    result.pushKV("epoch_seed", proof.epoch_seed.GetHex());
    result.pushKV("commitment", block.hashPoSData.GetHex());
    result.pushKV("eligibility_scheme", proof.version == pos::PUBLIC_STAKE_PROOF_VERSION
        ? "public-stake-weighted-v1" : "p256-vrf");
    result.pushKV("authentication_scheme", extension.version == pos::HYBRID_POS_OBJECT_VERSION
        ? "schnorr-mldsa44-v2" : "schnorr-v1");
    UniValue proposer(UniValue::VOBJ);
    proposer.pushKV("txid", proof.bond_outpoint.hash.GetHex());
    proposer.pushKV("vout", static_cast<uint64_t>(proof.bond_outpoint.n));
    result.pushKV("proposer_bond", proposer);

    const Consensus::Params& params = Params().GetConsensus();
    // Use this block's ancestry, not the current active chain, for side branches.
    const CBlockIndex* final_pow = params.nPoSActivationHeight > 0 &&
        index->nHeight >= params.nPoSActivationHeight
        ? index->GetAncestor(params.nPoSActivationHeight - 1) : nullptr;
    pos::SlotInfo slot;
    if (final_pow != nullptr && pos::GetSlotInfo(final_pow->nTime, block.nTime, params, slot)) {
        result.pushKV("epoch", slot.epoch);
        result.pushKV("slot_in_epoch", static_cast<uint64_t>(slot.slot_in_epoch));
    }
    result.pushKV("vote_count", static_cast<uint64_t>(extension.votes.size()));
    result.pushKV("block_evidence_count", static_cast<uint64_t>(extension.block_evidence.size()));
    result.pushKV("vote_evidence_count", static_cast<uint64_t>(extension.vote_evidence.size()));
    result.pushKV("stake_proof_bytes", static_cast<uint64_t>(
        ::GetSerializeSize(proof, SER_NETWORK, PROTOCOL_VERSION)));
    result.pushKV("authorization_bytes", static_cast<uint64_t>(
        ::GetSerializeSize(extension.authorization, SER_NETWORK, PROTOCOL_VERSION)));
    result.pushKV("votes_bytes", static_cast<uint64_t>(
        ::GetSerializeSize(extension.votes, SER_NETWORK, PROTOCOL_VERSION)));
    result.pushKV("block_evidence_bytes", static_cast<uint64_t>(
        ::GetSerializeSize(extension.block_evidence, SER_NETWORK, PROTOCOL_VERSION)));
    result.pushKV("vote_evidence_bytes", static_cast<uint64_t>(
        ::GetSerializeSize(extension.vote_evidence, SER_NETWORK, PROTOCOL_VERSION)));
    result.pushKV("extension_bytes", static_cast<uint64_t>(
        ::GetSerializeSize(extension, SER_NETWORK, PROTOCOL_VERSION)));
    return result;
}

static void AddBlockStatistics(const CBlock& block, UniValue& result, int height)
{
    const bool is_pos = pos::IsPoSHeader(block.nVersion, block.nBits);
    const Consensus::Params& params = Params().GetConsensus();
    uint64_t transaction_bytes = 0;
    PoSAmountStats bonds, unbonds, pq_payments;
    for (const auto& tx : block.vtx) {
        transaction_bytes += ::GetSerializeSize(*tx, SER_NETWORK, PROTOCOL_VERSION);
        for (const CTxOut& output : tx->vout) {
            pos::BondData bond;
            pos::UnbondData unbond;
            if (params.ArePoSBondRulesActive(height) &&
                pos::ParseBondScript(output.scriptPubKey, bond)) {
                bonds.Add(output.nValue);
            } else if (params.ArePoSBondRulesActive(height) &&
                       pos::ParseUnbondScript(output.scriptPubKey, unbond)) {
                unbonds.Add(output.nValue);
            } else if (output.scriptPubKey.size() == 35 && IsPQOutputScript(output.scriptPubKey)) {
                pq_payments.Add(output.nValue);
            }
        }
    }
    UniValue sizes(UniValue::VOBJ);
    sizes.pushKV("header_bytes", static_cast<uint64_t>(
        ::GetSerializeSize(block.GetBlockHeader(), SER_NETWORK, PROTOCOL_VERSION)));
    sizes.pushKV("transaction_count_bytes", static_cast<uint64_t>(GetSizeOfCompactSize(block.vtx.size())));
    sizes.pushKV("transaction_bytes", transaction_bytes);
    sizes.pushKV("block_signature_bytes", static_cast<uint64_t>(
        ::GetSerializeSize(block.vchBlockSig, SER_NETWORK, PROTOCOL_VERSION)));
    sizes.pushKV("pos_extension_bytes", is_pos ? static_cast<uint64_t>(
        ::GetSerializeSize(block.posExtension, SER_NETWORK, PROTOCOL_VERSION)) : uint64_t{0});
    result.pushKV("size_breakdown", sizes);

    UniValue capacity(UniValue::VOBJ);
    capacity.pushKV("max_block_weight", static_cast<uint64_t>(GetMaxBlockWeight(is_pos)));
    capacity.pushKV("max_block_bytes", static_cast<uint64_t>(GetMaxBlockWeight(is_pos) / WITNESS_SCALE_FACTOR));
    capacity.pushKV("used_percent", 100.0 * GetBlockWeight(block) / GetMaxBlockWeight(is_pos));
    result.pushKV("capacity", capacity);
    UniValue outputs(UniValue::VOBJ);
    outputs.pushKV("bonds_created", bonds.ToJSON());
    outputs.pushKV("unbond_outputs_created", unbonds.ToJSON());
    outputs.pushKV("pq_payment_outputs", pq_payments.ToJSON());
    result.pushKV("output_stats", outputs);
}

static bool SnapshotContains(const pos::StakeSnapshot* snapshot,
                             const COutPoint& outpoint)
{
    if (snapshot == nullptr) return false;
    const auto entry = std::lower_bound(snapshot->entries.begin(), snapshot->entries.end(), outpoint,
        [](const pos::SnapshotEntry& item, const COutPoint& key) { return item.outpoint < key; });
    return entry != snapshot->entries.end() && entry->outpoint == outpoint;
}

static UniValue BondToJSON(const COutPoint& outpoint,
                           const pos::BondRecord& bond,
                           const pos::State& state,
                           const Consensus::Params& params,
                           int current_height,
                           const pos::StakeSnapshot* eligible_snapshot,
                           uint64_t eligibility_epoch,
                           bool active)
{
    UniValue result(UniValue::VOBJ);
    const int64_t maturity_height = static_cast<int64_t>(bond.creation_height) +
        params.nPoSStakeMaturity;
    const int confirmations = current_height >= bond.creation_height
        ? current_height - bond.creation_height + 1 : 0;
    const bool in_snapshot = active &&
        SnapshotContains(eligible_snapshot, outpoint);
    const bool eligibility_locked = active &&
        state.IsEligibilityLocked(outpoint, eligibility_epoch,
                                  current_height + 1);

    result.pushKV("txid", outpoint.hash.GetHex());
    result.pushKV("vout", static_cast<uint64_t>(outpoint.n));
    result.pushKV("active", active);
    result.pushKV("amount", ValueFromAmount(bond.value));
    result.pushKV("credential_version", static_cast<int>(bond.data.version));
    if (bond.data.version == pos::HYBRID_POS_OBJECT_VERSION) {
        result.pushKV("pq_signing_key_id", bond.data.pq_signing_key_id.GetHex());
    }
    result.pushKV("creation_height", bond.creation_height);
    result.pushKV("confirmations", confirmations);
    result.pushKV("maturity_height", maturity_height);
    result.pushKV("blocks_to_maturity",
                  std::max<int64_t>(0, maturity_height - current_height));
    result.pushKV("mature", current_height >= maturity_height);
    result.pushKV("in_eligible_snapshot", in_snapshot);
    result.pushKV("eligibility_locked", eligibility_locked);
    result.pushKV("withdrawal_locked",
                  active && state.IsWithdrawalLocked(outpoint,
                                                       current_height + 1));
    result.pushKV("eligible", in_snapshot && !eligibility_locked);
    result.pushKV("signing_public_key",
                  HexStr(bond.data.signing_public_key,
                         bond.data.signing_public_key +
                             pos::SCHNORR_PUBLIC_KEY_SIZE));
    result.pushKV("vrf_public_key",
                  HexStr(bond.data.vrf_public_key,
                         bond.data.vrf_public_key + pos::VRF_PUBLIC_KEY_SIZE));
    result.pushKV("reward_address",
                  EncodeDestination(bond.data.version == 2
                      ? CTxDestination(PQKeyHash(bond.data.pq_reward_key_id))
                      : CTxDestination(CKeyID(bond.data.reward_key_id))));
    result.pushKV("withdrawal_address",
                  EncodeDestination(bond.data.version == 2
                      ? CTxDestination(PQKeyHash(bond.data.pq_withdrawal_key_id))
                      : CTxDestination(CKeyID(bond.data.withdrawal_key_id))));

    const auto vote = state.LatestVotes().find(outpoint);
    if (vote != state.LatestVotes().end()) {
        UniValue latest_vote(UniValue::VOBJ);
        latest_vote.pushKV("source_epoch",
                           vote->second.source_epoch == pos::FINAL_POW_CHECKPOINT_EPOCH
                               ? -1 : static_cast<int64_t>(vote->second.source_epoch));
        latest_vote.pushKV("target_epoch",
                           static_cast<uint64_t>(vote->second.target_epoch));
        latest_vote.pushKV("head_slot", vote->second.head_slot);
        latest_vote.pushKV("head_block_hash",
                           vote->second.head_block_root.GetHex());
        result.pushKV("latest_vote", latest_vote);
    }
    return result;
}


CBlockIndex* GetLastBlockIndex4Algo(CBlockIndex* pindex, int algo)
{
    while (pindex && pindex->pprev && pindex->GetBlockHeader().GetAlgo() != algo)
        pindex = pindex->pprev;
    return pindex;
}

/* Calculate the difficulty for a given block index.
 */

double GetDifficulty(int algo){
    return GetDifficulty(GetLastBlockIndex4Algo(chainActive.Tip(), algo));
}

double GetDifficulty(const CBlockIndex* blockindex)
{
    if (blockindex == nullptr)
    {
        return 1.0;
    }
    if (pos::IsPoSHeader(blockindex->nVersion, blockindex->nBits) ||
        (blockindex->nBits & 0x00ffffff) == 0) {
        return 0.0;
    }

    int nShift = (blockindex->nBits >> 24) & 0xff;
    double dDiff =
        (double)0x0000ffff / (double)(blockindex->nBits & 0x00ffffff);

    while (nShift < 29)
    {
        dDiff *= 256.0;
        nShift++;
    }
    while (nShift > 29)
    {
        dDiff /= 256.0;
        nShift--;
    }

    return dDiff;
}

static int ComputeNextBlockAndDepth(const CBlockIndex* tip, const CBlockIndex* blockindex, const CBlockIndex*& next)
{
    next = tip->GetAncestor(blockindex->nHeight + 1);
    if (next && next->pprev == blockindex) {
        return tip->nHeight - blockindex->nHeight + 1;
    }
    next = nullptr;
    return blockindex == tip ? 1 : -1;
}

UniValue blockheaderToJSON(const CBlockIndex* tip, const CBlockIndex* blockindex)
{
    UniValue result(UniValue::VOBJ);
    result.pushKV("hash", blockindex->GetBlockHash().GetHex());
    const CBlockIndex* pnext;
    int confirmations = ComputeNextBlockAndDepth(tip, blockindex, pnext);
    result.pushKV("confirmations", confirmations);
    result.pushKV("height", blockindex->nHeight);
    result.pushKV("version", blockindex->nVersion);
    result.pushKV("versionHex", strprintf("%08x", blockindex->nVersion));
    result.pushKV("proof", pos::IsPoSHeader(blockindex->nVersion, blockindex->nBits) ? "pos" : "pow");
    result.pushKV("merkleroot", blockindex->hashMerkleRoot.GetHex());
    result.pushKV("time", (int64_t)blockindex->nTime);
    result.pushKV("mediantime", (int64_t)blockindex->GetMedianTimePast());
    result.pushKV("nonce", (uint64_t)blockindex->nNonce);
    result.pushKV("bits", strprintf("%08x", blockindex->nBits));
    result.pushKV("difficulty", GetDifficulty(blockindex));
    result.pushKV("chainwork", blockindex->nChainWork.GetHex());
    result.pushKV("nTx", (uint64_t)blockindex->nTx);

    if (blockindex->pprev)
        result.pushKV("previousblockhash", blockindex->pprev->GetBlockHash().GetHex());
    if (pnext)
        result.pushKV("nextblockhash", pnext->GetBlockHash().GetHex());
    return result;
}

UniValue blockToJSON(const CBlock& block, const CBlockIndex* tip, const CBlockIndex* blockindex, bool txDetails)
{
    UniValue result(UniValue::VOBJ);
    result.pushKV("hash", blockindex->GetBlockHash().GetHex());
    result.pushKV("pow_hash", block.GetPoWHash(block.GetAlgo()).GetHex());
    result.pushKV("algo", GetAlgoName(block.GetAlgo()));
    const CBlockIndex* pnext;
    int confirmations = ComputeNextBlockAndDepth(tip, blockindex, pnext);
    result.pushKV("confirmations", confirmations);
    result.pushKV("strippedsize", (int)::GetSerializeSize(block, SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS));
    result.pushKV("size", (int)::GetSerializeSize(block, SER_NETWORK, PROTOCOL_VERSION));
    result.pushKV("weight", (int)::GetBlockWeight(block));
    result.pushKV("height", blockindex->nHeight);
    result.pushKV("version", block.nVersion);
    result.pushKV("versionHex", strprintf("%08x", block.nVersion));
    result.pushKV("proof", pos::IsPoSHeader(block.nVersion, block.nBits) ? "pos" : "pow");
    result.pushKV("merkleroot", block.hashMerkleRoot.GetHex());
    UniValue txs(UniValue::VARR);
    for(const auto& tx : block.vtx)
    {
        if(txDetails)
        {
            UniValue objTx(UniValue::VOBJ);
            TxToUniv(*tx, uint256(), objTx, true, RPCSerializationFlags());
            txs.push_back(objTx);
        }
        else
            txs.push_back(tx->GetHash().GetHex());
    }
    result.pushKV("tx", txs);
    result.pushKV("time", block.GetBlockTime());
    result.pushKV("mediantime", (int64_t)blockindex->GetMedianTimePast());
    result.pushKV("nonce", (uint64_t)block.nNonce);
    result.pushKV("bits", strprintf("%08x", block.nBits));
    result.pushKV("difficulty", GetDifficulty(blockindex));
    result.pushKV("chainwork", blockindex->nChainWork.GetHex());
    result.pushKV("nTx", (uint64_t)blockindex->nTx);
    result.pushKV("signature", HexStr(block.vchBlockSig.begin(), block.vchBlockSig.end()));
    AddBlockStatistics(block, result, blockindex->nHeight);
    if (pos::IsPoSHeader(block.nVersion, block.nBits)) {
        result.pushKV("pos", PoSBlockToJSON(block, blockindex));
    }

    if (blockindex->pprev)
        result.pushKV("previousblockhash", blockindex->pprev->GetBlockHash().GetHex());
    if (pnext)
        result.pushKV("nextblockhash", pnext->GetBlockHash().GetHex());
    return result;
}

static UniValue getblockcount(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getblockcount\n"
            "\nReturns the number of blocks in the longest blockchain.\n"
            "\nResult:\n"
            "n    (numeric) The current block count\n"
            "\nExamples:\n"
            + HelpExampleCli("getblockcount", "")
            + HelpExampleRpc("getblockcount", "")
        );

    LOCK(cs_main);
    return chainActive.Height();
}

static UniValue getbestblockhash(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getbestblockhash\n"
            "\nReturns the hash of the best (tip) block in the longest blockchain.\n"
            "\nResult:\n"
            "\"hex\"      (string) the block hash hex encoded\n"
            "\nExamples:\n"
            + HelpExampleCli("getbestblockhash", "")
            + HelpExampleRpc("getbestblockhash", "")
        );

    LOCK(cs_main);
    return chainActive.Tip()->GetBlockHash().GetHex();
}

void RPCNotifyBlockChange(bool ibd, const CBlockIndex * pindex)
{
    if(pindex) {
        std::lock_guard<std::mutex> lock(cs_blockchange);
        latestblock.hash = pindex->GetBlockHash();
        latestblock.height = pindex->nHeight;
    }
    cond_blockchange.notify_all();
}

static UniValue waitfornewblock(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "waitfornewblock (timeout)\n"
            "\nWaits for a specific new block and returns useful info about it.\n"
            "\nReturns the current block on timeout or exit.\n"
            "\nArguments:\n"
            "1. timeout (int, optional, default=0) Time in milliseconds to wait for a response. 0 indicates no timeout.\n"
            "\nResult:\n"
            "{                           (json object)\n"
            "  \"hash\" : {       (string) The blockhash\n"
            "  \"height\" : {     (int) Block height\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("waitfornewblock", "1000")
            + HelpExampleRpc("waitfornewblock", "1000")
        );
    int timeout = 0;
    if (!request.params[0].isNull())
        timeout = request.params[0].get_int();

    CUpdatedBlock block;
    {
        WAIT_LOCK(cs_blockchange, lock);
        block = latestblock;
        if(timeout)
            cond_blockchange.wait_for(lock, std::chrono::milliseconds(timeout), [&block]{return latestblock.height != block.height || latestblock.hash != block.hash || !IsRPCRunning(); });
        else
            cond_blockchange.wait(lock, [&block]{return latestblock.height != block.height || latestblock.hash != block.hash || !IsRPCRunning(); });
        block = latestblock;
    }
    UniValue ret(UniValue::VOBJ);
    ret.pushKV("hash", block.hash.GetHex());
    ret.pushKV("height", block.height);
    return ret;
}

static UniValue waitforblock(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "waitforblock <blockhash> (timeout)\n"
            "\nWaits for a specific new block and returns useful info about it.\n"
            "\nReturns the current block on timeout or exit.\n"
            "\nArguments:\n"
            "1. \"blockhash\" (required, string) Block hash to wait for.\n"
            "2. timeout       (int, optional, default=0) Time in milliseconds to wait for a response. 0 indicates no timeout.\n"
            "\nResult:\n"
            "{                           (json object)\n"
            "  \"hash\" : {       (string) The blockhash\n"
            "  \"height\" : {     (int) Block height\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("waitforblock", "\"0000000000079f8ef3d2c688c244eb7a4570b24c9ed7b4a8c619eb02596f8862\", 1000")
            + HelpExampleRpc("waitforblock", "\"0000000000079f8ef3d2c688c244eb7a4570b24c9ed7b4a8c619eb02596f8862\", 1000")
        );
    int timeout = 0;

    uint256 hash = uint256S(request.params[0].get_str());

    if (!request.params[1].isNull())
        timeout = request.params[1].get_int();

    CUpdatedBlock block;
    {
        WAIT_LOCK(cs_blockchange, lock);
        if(timeout)
            cond_blockchange.wait_for(lock, std::chrono::milliseconds(timeout), [&hash]{return latestblock.hash == hash || !IsRPCRunning();});
        else
            cond_blockchange.wait(lock, [&hash]{return latestblock.hash == hash || !IsRPCRunning(); });
        block = latestblock;
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("hash", block.hash.GetHex());
    ret.pushKV("height", block.height);
    return ret;
}

static UniValue waitforblockheight(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "waitforblockheight <height> (timeout)\n"
            "\nWaits for (at least) block height and returns the height and hash\n"
            "of the current tip.\n"
            "\nReturns the current block on timeout or exit.\n"
            "\nArguments:\n"
            "1. height  (required, int) Block height to wait for (int)\n"
            "2. timeout (int, optional, default=0) Time in milliseconds to wait for a response. 0 indicates no timeout.\n"
            "\nResult:\n"
            "{                           (json object)\n"
            "  \"hash\" : {       (string) The blockhash\n"
            "  \"height\" : {     (int) Block height\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("waitforblockheight", "\"100\", 1000")
            + HelpExampleRpc("waitforblockheight", "\"100\", 1000")
        );
    int timeout = 0;

    int height = request.params[0].get_int();

    if (!request.params[1].isNull())
        timeout = request.params[1].get_int();

    CUpdatedBlock block;
    {
        WAIT_LOCK(cs_blockchange, lock);
        if(timeout)
            cond_blockchange.wait_for(lock, std::chrono::milliseconds(timeout), [&height]{return latestblock.height >= height || !IsRPCRunning();});
        else
            cond_blockchange.wait(lock, [&height]{return latestblock.height >= height || !IsRPCRunning(); });
        block = latestblock;
    }
    UniValue ret(UniValue::VOBJ);
    ret.pushKV("hash", block.hash.GetHex());
    ret.pushKV("height", block.height);
    return ret;
}

static UniValue syncwithvalidationinterfacequeue(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 0) {
        throw std::runtime_error(
            "syncwithvalidationinterfacequeue\n"
            "\nWaits for the validation interface queue to catch up on everything that was there when we entered this function.\n"
            "\nExamples:\n"
            + HelpExampleCli("syncwithvalidationinterfacequeue","")
            + HelpExampleRpc("syncwithvalidationinterfacequeue","")
        );
    }
    SyncWithValidationInterfaceQueue();
    return NullUniValue;
}

static UniValue getdifficulty(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getdifficulty\n"
            "\nReturns the proof-of-work difficulty as a multiple of the minimum difficulty.\n"
            "\nResult:\n"
            "n.nnn       (numeric) the proof-of-work difficulty as a multiple of the minimum difficulty.\n"
            "\nExamples:\n"
            + HelpExampleCli("getdifficulty", "")
            + HelpExampleRpc("getdifficulty", "")
        );

    LOCK(cs_main);
    return GetDifficulty(ALGO);
}

static std::string EntryDescriptionString()
{
    return "    \"size\" : n,             (numeric) virtual transaction size as defined in BIP 141. This is different from actual serialized size for witness transactions as witness data is discounted.\n"
           "    \"fee\" : n,              (numeric) transaction fee in " + CURRENCY_UNIT + " (DEPRECATED)\n"
           "    \"modifiedfee\" : n,      (numeric) transaction fee with fee deltas used for mining priority (DEPRECATED)\n"
           "    \"time\" : n,             (numeric) local time transaction entered pool in seconds since 1 Jan 1970 GMT\n"
           "    \"height\" : n,           (numeric) block height when transaction entered pool\n"
           "    \"descendantcount\" : n,  (numeric) number of in-mempool descendant transactions (including this one)\n"
           "    \"descendantsize\" : n,   (numeric) virtual transaction size of in-mempool descendants (including this one)\n"
           "    \"descendantfees\" : n,   (numeric) modified fees (see above) of in-mempool descendants (including this one) (DEPRECATED)\n"
           "    \"ancestorcount\" : n,    (numeric) number of in-mempool ancestor transactions (including this one)\n"
           "    \"ancestorsize\" : n,     (numeric) virtual transaction size of in-mempool ancestors (including this one)\n"
           "    \"ancestorfees\" : n,     (numeric) modified fees (see above) of in-mempool ancestors (including this one) (DEPRECATED)\n"
           "    \"wtxid\" : hash,         (string) hash of serialized transaction, including witness data\n"
           "    \"fees\" : {\n"
           "        \"base\" : n,         (numeric) transaction fee in " + CURRENCY_UNIT + "\n"
           "        \"modified\" : n,     (numeric) transaction fee with fee deltas used for mining priority in " + CURRENCY_UNIT + "\n"
           "        \"ancestor\" : n,     (numeric) modified fees (see above) of in-mempool ancestors (including this one) in " + CURRENCY_UNIT + "\n"
           "        \"descendant\" : n,   (numeric) modified fees (see above) of in-mempool descendants (including this one) in " + CURRENCY_UNIT + "\n"
           "    }\n"
           "    \"depends\" : [           (array) unconfirmed transactions used as inputs for this transaction\n"
           "        \"transactionid\",    (string) parent transaction id\n"
           "       ... ]\n"
           "    \"spentby\" : [           (array) unconfirmed transactions spending outputs from this transaction\n"
           "        \"transactionid\",    (string) child transaction id\n"
           "       ... ]\n";
}

static void entryToJSON(UniValue &info, const CTxMemPoolEntry &e) EXCLUSIVE_LOCKS_REQUIRED(::mempool.cs)
{
    AssertLockHeld(mempool.cs);

    UniValue fees(UniValue::VOBJ);
    fees.pushKV("base", ValueFromAmount(e.GetFee()));
    fees.pushKV("modified", ValueFromAmount(e.GetModifiedFee()));
    fees.pushKV("ancestor", ValueFromAmount(e.GetModFeesWithAncestors()));
    fees.pushKV("descendant", ValueFromAmount(e.GetModFeesWithDescendants()));
    info.pushKV("fees", fees);

    info.pushKV("size", (int)e.GetTxSize());
    info.pushKV("fee", ValueFromAmount(e.GetFee()));
    info.pushKV("modifiedfee", ValueFromAmount(e.GetModifiedFee()));
    info.pushKV("time", e.GetTime());
    info.pushKV("height", (int)e.GetHeight());
    info.pushKV("descendantcount", e.GetCountWithDescendants());
    info.pushKV("descendantsize", e.GetSizeWithDescendants());
    info.pushKV("descendantfees", e.GetModFeesWithDescendants());
    info.pushKV("ancestorcount", e.GetCountWithAncestors());
    info.pushKV("ancestorsize", e.GetSizeWithAncestors());
    info.pushKV("ancestorfees", e.GetModFeesWithAncestors());
    info.pushKV("wtxid", mempool.vTxHashes[e.vTxHashesIdx].first.ToString());
    const CTransaction& tx = e.GetTx();
    std::set<std::string> setDepends;
    for (const CTxIn& txin : tx.vin)
    {
        if (mempool.exists(txin.prevout.hash))
            setDepends.insert(txin.prevout.hash.ToString());
    }

    UniValue depends(UniValue::VARR);
    for (const std::string& dep : setDepends)
    {
        depends.push_back(dep);
    }

    info.pushKV("depends", depends);

    UniValue spent(UniValue::VARR);
    const CTxMemPool::txiter &it = mempool.mapTx.find(tx.GetHash());
    const CTxMemPool::setEntries &setChildren = mempool.GetMemPoolChildren(it);
    for (const CTxMemPool::txiter &childiter : setChildren) {
        spent.push_back(childiter->GetTx().GetHash().ToString());
    }

    info.pushKV("spentby", spent);
}

UniValue mempoolToJSON(bool fVerbose)
{
    if (fVerbose)
    {
        LOCK(mempool.cs);
        UniValue o(UniValue::VOBJ);
        for (const CTxMemPoolEntry& e : mempool.mapTx)
        {
            const uint256& hash = e.GetTx().GetHash();
            UniValue info(UniValue::VOBJ);
            entryToJSON(info, e);
            o.pushKV(hash.ToString(), info);
        }
        return o;
    }
    else
    {
        std::vector<uint256> vtxid;
        mempool.queryHashes(vtxid);

        UniValue a(UniValue::VARR);
        for (const uint256& hash : vtxid)
            a.push_back(hash.ToString());

        return a;
    }
}

static UniValue getrawmempool(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "getrawmempool ( verbose )\n"
            "\nReturns all transaction ids in memory pool as a json array of string transaction ids.\n"
            "\nHint: use getmempoolentry to fetch a specific transaction from the mempool.\n"
            "\nArguments:\n"
            "1. verbose (boolean, optional, default=false) True for a json object, false for array of transaction ids\n"
            "\nResult: (for verbose = false):\n"
            "[                     (json array of string)\n"
            "  \"transactionid\"     (string) The transaction id\n"
            "  ,...\n"
            "]\n"
            "\nResult: (for verbose = true):\n"
            "{                           (json object)\n"
            "  \"transactionid\" : {       (json object)\n"
            + EntryDescriptionString()
            + "  }, ...\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("getrawmempool", "true")
            + HelpExampleRpc("getrawmempool", "true")
        );

    bool fVerbose = false;
    if (!request.params[0].isNull())
        fVerbose = request.params[0].get_bool();

    return mempoolToJSON(fVerbose);
}

static UniValue getmempoolancestors(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2) {
        throw std::runtime_error(
            "getmempoolancestors txid (verbose)\n"
            "\nIf txid is in the mempool, returns all in-mempool ancestors.\n"
            "\nArguments:\n"
            "1. \"txid\"                 (string, required) The transaction id (must be in mempool)\n"
            "2. verbose                  (boolean, optional, default=false) True for a json object, false for array of transaction ids\n"
            "\nResult (for verbose=false):\n"
            "[                       (json array of strings)\n"
            "  \"transactionid\"           (string) The transaction id of an in-mempool ancestor transaction\n"
            "  ,...\n"
            "]\n"
            "\nResult (for verbose=true):\n"
            "{                           (json object)\n"
            "  \"transactionid\" : {       (json object)\n"
            + EntryDescriptionString()
            + "  }, ...\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("getmempoolancestors", "\"mytxid\"")
            + HelpExampleRpc("getmempoolancestors", "\"mytxid\"")
            );
    }

    bool fVerbose = false;
    if (!request.params[1].isNull())
        fVerbose = request.params[1].get_bool();

    uint256 hash = ParseHashV(request.params[0], "parameter 1");

    LOCK(mempool.cs);

    CTxMemPool::txiter it = mempool.mapTx.find(hash);
    if (it == mempool.mapTx.end()) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Transaction not in mempool");
    }

    CTxMemPool::setEntries setAncestors;
    uint64_t noLimit = std::numeric_limits<uint64_t>::max();
    std::string dummy;
    mempool.CalculateMemPoolAncestors(*it, setAncestors, noLimit, noLimit, noLimit, noLimit, dummy, false);

    if (!fVerbose) {
        UniValue o(UniValue::VARR);
        for (CTxMemPool::txiter ancestorIt : setAncestors) {
            o.push_back(ancestorIt->GetTx().GetHash().ToString());
        }

        return o;
    } else {
        UniValue o(UniValue::VOBJ);
        for (CTxMemPool::txiter ancestorIt : setAncestors) {
            const CTxMemPoolEntry &e = *ancestorIt;
            const uint256& _hash = e.GetTx().GetHash();
            UniValue info(UniValue::VOBJ);
            entryToJSON(info, e);
            o.pushKV(_hash.ToString(), info);
        }
        return o;
    }
}

static UniValue getmempooldescendants(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2) {
        throw std::runtime_error(
            "getmempooldescendants txid (verbose)\n"
            "\nIf txid is in the mempool, returns all in-mempool descendants.\n"
            "\nArguments:\n"
            "1. \"txid\"                 (string, required) The transaction id (must be in mempool)\n"
            "2. verbose                  (boolean, optional, default=false) True for a json object, false for array of transaction ids\n"
            "\nResult (for verbose=false):\n"
            "[                       (json array of strings)\n"
            "  \"transactionid\"           (string) The transaction id of an in-mempool descendant transaction\n"
            "  ,...\n"
            "]\n"
            "\nResult (for verbose=true):\n"
            "{                           (json object)\n"
            "  \"transactionid\" : {       (json object)\n"
            + EntryDescriptionString()
            + "  }, ...\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("getmempooldescendants", "\"mytxid\"")
            + HelpExampleRpc("getmempooldescendants", "\"mytxid\"")
            );
    }

    bool fVerbose = false;
    if (!request.params[1].isNull())
        fVerbose = request.params[1].get_bool();

    uint256 hash = ParseHashV(request.params[0], "parameter 1");

    LOCK(mempool.cs);

    CTxMemPool::txiter it = mempool.mapTx.find(hash);
    if (it == mempool.mapTx.end()) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Transaction not in mempool");
    }

    CTxMemPool::setEntries setDescendants;
    mempool.CalculateDescendants(it, setDescendants);
    // CTxMemPool::CalculateDescendants will include the given tx
    setDescendants.erase(it);

    if (!fVerbose) {
        UniValue o(UniValue::VARR);
        for (CTxMemPool::txiter descendantIt : setDescendants) {
            o.push_back(descendantIt->GetTx().GetHash().ToString());
        }

        return o;
    } else {
        UniValue o(UniValue::VOBJ);
        for (CTxMemPool::txiter descendantIt : setDescendants) {
            const CTxMemPoolEntry &e = *descendantIt;
            const uint256& _hash = e.GetTx().GetHash();
            UniValue info(UniValue::VOBJ);
            entryToJSON(info, e);
            o.pushKV(_hash.ToString(), info);
        }
        return o;
    }
}

static UniValue getmempoolentry(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1) {
        throw std::runtime_error(
            "getmempoolentry txid\n"
            "\nReturns mempool data for given transaction\n"
            "\nArguments:\n"
            "1. \"txid\"                   (string, required) The transaction id (must be in mempool)\n"
            "\nResult:\n"
            "{                           (json object)\n"
            + EntryDescriptionString()
            + "}\n"
            "\nExamples:\n"
            + HelpExampleCli("getmempoolentry", "\"mytxid\"")
            + HelpExampleRpc("getmempoolentry", "\"mytxid\"")
        );
    }

    uint256 hash = ParseHashV(request.params[0], "parameter 1");

    LOCK(mempool.cs);

    CTxMemPool::txiter it = mempool.mapTx.find(hash);
    if (it == mempool.mapTx.end()) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Transaction not in mempool");
    }

    const CTxMemPoolEntry &e = *it;
    UniValue info(UniValue::VOBJ);
    entryToJSON(info, e);
    return info;
}

static UniValue getblockhash(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "getblockhash height\n"
            "\nReturns hash of block in best-block-chain at height provided.\n"
            "\nArguments:\n"
            "1. height         (numeric, required) The height index\n"
            "\nResult:\n"
            "\"hash\"         (string) The block hash\n"
            "\nExamples:\n"
            + HelpExampleCli("getblockhash", "1000")
            + HelpExampleRpc("getblockhash", "1000")
        );

    LOCK(cs_main);

    int nHeight = request.params[0].get_int();
    if (nHeight < 0 || nHeight > chainActive.Height())
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Block height out of range");

    CBlockIndex* pblockindex = chainActive[nHeight];
    return pblockindex->GetBlockHash().GetHex();
}

static UniValue getblockheader(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "getblockheader \"hash\" ( verbose )\n"
            "\nIf verbose is false, returns a string that is serialized, hex-encoded data for blockheader 'hash'.\n"
            "If verbose is true, returns an Object with information about blockheader <hash>.\n"
            "\nArguments:\n"
            "1. \"hash\"          (string, required) The block hash\n"
            "2. verbose           (boolean, optional, default=true) true for a json object, false for the hex encoded data\n"
            "\nResult (for verbose = true):\n"
            "{\n"
            "  \"hash\" : \"hash\",     (string) the block hash (same as provided)\n"
            "  \"confirmations\" : n,   (numeric) The number of confirmations, or -1 if the block is not on the main chain\n"
            "  \"height\" : n,          (numeric) The block height or index\n"
            "  \"version\" : n,         (numeric) The block version\n"
            "  \"versionHex\" : \"00000000\", (string) The block version formatted in hexadecimal\n"
            "  \"merkleroot\" : \"xxxx\", (string) The merkle root\n"
            "  \"time\" : ttt,          (numeric) The block time in seconds since epoch (Jan 1 1970 GMT)\n"
            "  \"mediantime\" : ttt,    (numeric) The median block time in seconds since epoch (Jan 1 1970 GMT)\n"
            "  \"nonce\" : n,           (numeric) The nonce\n"
            "  \"bits\" : \"1d00ffff\", (string) The bits\n"
            "  \"difficulty\" : x.xxx,  (numeric) The difficulty\n"
            "  \"chainwork\" : \"0000...1f3\"     (string) Expected number of hashes required to produce the current chain (in hex)\n"
            "  \"nTx\" : n,             (numeric) The number of transactions in the block.\n"
            "  \"previousblockhash\" : \"hash\",  (string) The hash of the previous block\n"
            "  \"nextblockhash\" : \"hash\",      (string) The hash of the next block\n"
            "}\n"
            "\nResult (for verbose=false):\n"
            "\"data\"             (string) A string that is serialized, hex-encoded data for block 'hash'.\n"
            "\nExamples:\n"
            + HelpExampleCli("getblockheader", "\"00000000c937983704a73af28acdec37b049d214adbda81d7e2a3dd146f6ed09\"")
            + HelpExampleRpc("getblockheader", "\"00000000c937983704a73af28acdec37b049d214adbda81d7e2a3dd146f6ed09\"")
        );

    LOCK(cs_main);

    std::string strHash = request.params[0].get_str();
    uint256 hash(uint256S(strHash));

    bool fVerbose = true;
    if (!request.params[1].isNull())
        fVerbose = request.params[1].get_bool();

    const CBlockIndex* pblockindex = LookupBlockIndex(hash);
    if (!pblockindex) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");
    }

    if (!fVerbose)
    {
        CDataStream ssBlock(SER_NETWORK, PROTOCOL_VERSION);
        ssBlock << pblockindex->GetBlockHeader();
        std::string strHex = HexStr(ssBlock.begin(), ssBlock.end());
        return strHex;
    }

    return blockheaderToJSON(chainActive.Tip(), pblockindex);
}

static CBlock GetBlockChecked(const CBlockIndex* pblockindex)
{
    CBlock block;
    if (IsBlockPruned(pblockindex)) {
        throw JSONRPCError(RPC_MISC_ERROR, "Block not available (pruned data)");
    }

    if (!ReadBlockFromDisk(block, pblockindex, Params().GetConsensus())) {
        // Block not found on disk. This could be because we have the block
        // header in our index but don't have the block (for example if a
        // non-whitelisted node sends us an unrequested long chain of valid
        // blocks, we add the headers to our index, but don't accept the
        // block).
        throw JSONRPCError(RPC_MISC_ERROR, "Block not found on disk");
    }

    return block;
}

static UniValue getblock(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "getblock \"blockhash\" ( verbosity ) \n"
            "\nIf verbosity is 0, returns a string that is serialized, hex-encoded data for block 'hash'.\n"
            "If verbosity is 1, returns an Object with information about block <hash>.\n"
            "If verbosity is 2, returns an Object with information about block <hash> and information about each transaction. \n"
            "\nArguments:\n"
            "1. \"blockhash\"          (string, required) The block hash\n"
            "2. verbosity              (numeric, optional, default=1) 0 for hex encoded data, 1 for a json object, and 2 for json object with transaction data\n"
            "\nResult (for verbosity = 0):\n"
            "\"data\"             (string) A string that is serialized, hex-encoded data for block 'hash'.\n"
            "\nResult (for verbosity = 1):\n"
            "{\n"
            "  \"hash\" : \"hash\",     (string) the block hash (same as provided)\n"
            "  \"confirmations\" : n,   (numeric) The number of confirmations, or -1 if the block is not on the main chain\n"
            "  \"size\" : n,            (numeric) The block size\n"
            "  \"strippedsize\" : n,    (numeric) The block size excluding witness data\n"
            "  \"weight\" : n           (numeric) The block weight as defined in BIP 141\n"
            "  \"height\" : n,          (numeric) The block height or index\n"
            "  \"version\" : n,         (numeric) The block version\n"
            "  \"versionHex\" : \"00000000\", (string) The block version formatted in hexadecimal\n"
            "  \"merkleroot\" : \"xxxx\", (string) The merkle root\n"
            "  \"tx\" : [               (array of string) The transaction ids\n"
            "     \"transactionid\"     (string) The transaction id\n"
            "     ,...\n"
            "  ],\n"
            "  \"time\" : ttt,          (numeric) The block time in seconds since epoch (Jan 1 1970 GMT)\n"
            "  \"mediantime\" : ttt,    (numeric) The median block time in seconds since epoch (Jan 1 1970 GMT)\n"
            "  \"nonce\" : n,           (numeric) The nonce\n"
            "  \"bits\" : \"1d00ffff\", (string) The bits\n"
            "  \"difficulty\" : x.xxx,  (numeric) The difficulty\n"
            "  \"chainwork\" : \"xxxx\",  (string) Expected number of hashes required to produce the chain up to this block (in hex)\n"
            "  \"nTx\" : n,             (numeric) The number of transactions in the block.\n"
            "  \"size_breakdown\" : {}, (object) Serialized header, transaction-count, transaction, block-signature, and PoS-extension bytes\n"
            "  \"capacity\" : {},       (object) Applicable block limits and weight utilization percentage\n"
            "  \"output_stats\" : {},   (object) Created bond, unbond, and PQ payment output counts and XVG amounts; not unique transfers\n"
            "  \"pos\" : {},            (object, PoS only) Epoch, slot, proposer bond, commitments, authentication, vote/evidence counts and byte sizes\n"
            "  \"previousblockhash\" : \"hash\",  (string) The hash of the previous block\n"
            "  \"nextblockhash\" : \"hash\"       (string) The hash of the next block\n"
            "}\n"
            "\nResult (for verbosity = 2):\n"
            "{\n"
            "  ...,                     Same output as verbosity = 1.\n"
            "  \"tx\" : [               (array of Objects) The transactions in the format of the getrawtransaction RPC. Different from verbosity = 1 \"tx\" result.\n"
            "         ,...\n"
            "  ],\n"
            "  ,...                     Same output as verbosity = 1.\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("getblock", "\"00000000c937983704a73af28acdec37b049d214adbda81d7e2a3dd146f6ed09\"")
            + HelpExampleRpc("getblock", "\"00000000c937983704a73af28acdec37b049d214adbda81d7e2a3dd146f6ed09\"")
        );

    LOCK(cs_main);

    std::string strHash = request.params[0].get_str();
    uint256 hash(uint256S(strHash));

    int verbosity = 1;
    if (!request.params[1].isNull()) {
        if(request.params[1].isNum())
            verbosity = request.params[1].get_int();
        else
            verbosity = request.params[1].get_bool() ? 1 : 0;
    }

    const CBlockIndex* pblockindex = LookupBlockIndex(hash);
    if (!pblockindex) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");
    }

    const CBlock block = GetBlockChecked(pblockindex);

    if (verbosity <= 0)
    {
        CDataStream ssBlock(SER_NETWORK, PROTOCOL_VERSION | RPCSerializationFlags());
        ssBlock << block;
        std::string strHex = HexStr(ssBlock.begin(), ssBlock.end());
        return strHex;
    }

    return blockToJSON(block, chainActive.Tip(), pblockindex, verbosity >= 2);
}

static UniValue getrawblockbynumber(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "getrawblockbynumber\n"
            "\nArguments:\n"
            "1. \"blockindex\" (numeric, required) The block index to search for\n"
            "\nResult:\n"
            "n    (string) an raw bdlock undecode \n"
            "\nExamples:\n"
            + HelpExampleCli("blockindex", "200000")
            + HelpExampleRpc("blockindex", "340100"));
    LOCK(cs_main);
    int nHeight = request.params[0].get_int();
    if (nHeight < 0 || nHeight > chainActive.Height())
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Block height out of range");
    CBlockIndex* pblockindex = chainActive[nHeight];
    const CBlock block = GetBlockChecked(pblockindex);
    CDataStream ssTx(SER_NETWORK, PROTOCOL_VERSION);
    ssTx << block;
    std::string strHex = HexStr(ssTx.begin(), ssTx.end());
    return strHex;
}

struct CCoinsStats
{
    int nHeight;
    uint256 hashBlock;
    uint64_t nTransactions;
    uint64_t nTransactionOutputs;
    uint64_t nBogoSize;
    uint256 hashSerialized;
    uint64_t nDiskSize;
    CAmount nTotalAmount;

    CCoinsStats() : nHeight(0), nTransactions(0), nTransactionOutputs(0), nBogoSize(0), nDiskSize(0), nTotalAmount(0) {}
};

static void ApplyStats(CCoinsStats &stats, CHashWriter& ss, const uint256& hash, const std::map<uint32_t, Coin>& outputs)
{
    assert(!outputs.empty());
    ss << hash;
    ss << VARINT(outputs.begin()->second.nHeight * 2 + outputs.begin()->second.fCoinBase ? 1u : 0u);
    stats.nTransactions++;
    for (const auto output : outputs) {
        ss << VARINT(output.first + 1);
        ss << output.second.out.scriptPubKey;
        ss << VARINT(output.second.out.nValue, VarIntMode::NONNEGATIVE_SIGNED);
        stats.nTransactionOutputs++;
        stats.nTotalAmount += output.second.out.nValue;
        stats.nBogoSize += 32 /* txid */ + 4 /* vout index */ + 4 /* height + coinbase */ + 8 /* amount */ +
                           2 /* scriptPubKey len */ + output.second.out.scriptPubKey.size() /* scriptPubKey */;
    }
    ss << VARINT(0u);
}

//! Calculate statistics about the unspent transaction output set
static bool GetUTXOStats(CCoinsView *view, CCoinsStats &stats)
{
    std::unique_ptr<CCoinsViewCursor> pcursor(view->Cursor());
    assert(pcursor);

    CHashWriter ss(SER_GETHASH, PROTOCOL_VERSION);
    stats.hashBlock = pcursor->GetBestBlock();
    {
        LOCK(cs_main);
        stats.nHeight = LookupBlockIndex(stats.hashBlock)->nHeight;
    }
    ss << stats.hashBlock;
    uint256 prevkey;
    std::map<uint32_t, Coin> outputs;
    while (pcursor->Valid()) {
        boost::this_thread::interruption_point();
        COutPoint key;
        Coin coin;
        if (pcursor->GetKey(key) && pcursor->GetValue(coin)) {
            if (!outputs.empty() && key.hash != prevkey) {
                ApplyStats(stats, ss, prevkey, outputs);
                outputs.clear();
            }
            prevkey = key.hash;
            outputs[key.n] = std::move(coin);
        } else {
            return error("%s: unable to read value", __func__);
        }
        pcursor->Next();
    }
    if (!outputs.empty()) {
        ApplyStats(stats, ss, prevkey, outputs);
    }
    stats.hashSerialized = ss.GetHash();
    stats.nDiskSize = view->EstimateSize();
    return true;
}

static UniValue pruneblockchain(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "pruneblockchain\n"
            "\nArguments:\n"
            "1. \"blockheight\"       (numeric, required) The block height to prune up to. May be set to a discrete height, or a unix timestamp\n"
            "                  to prune blocks whose block time is at least 2 hours older than the provided timestamp.\n"
            "\nResult:\n"
            "n    (numeric) Height of the last block pruned.\n"
            "\nExamples:\n"
            + HelpExampleCli("pruneblockchain", "1000")
            + HelpExampleRpc("pruneblockchain", "1000"));

    if (!fPruneMode)
        throw JSONRPCError(RPC_MISC_ERROR, "Cannot prune blocks because node is not in prune mode.");

    LOCK(cs_main);

    int heightParam = request.params[0].get_int();
    if (heightParam < 0)
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Negative block height.");

    // Height value more than a billion is too high to be a block height, and
    // too low to be a block time (corresponds to timestamp from Sep 2001).
    if (heightParam > 1000000000) {
        // Add a 2 hour buffer to include blocks which might have had old timestamps
        CBlockIndex* pindex = chainActive.FindEarliestAtLeast(heightParam - TIMESTAMP_WINDOW);
        if (!pindex) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Could not find block with at least the specified timestamp.");
        }
        heightParam = pindex->nHeight;
    }

    unsigned int height = (unsigned int) heightParam;
    unsigned int chainHeight = (unsigned int) chainActive.Height();
    if (chainHeight < Params().PruneAfterHeight())
        throw JSONRPCError(RPC_MISC_ERROR, "Blockchain is too short for pruning.");
    else if (height > chainHeight)
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Blockchain is shorter than the attempted prune height.");
    else if (height > chainHeight - MIN_BLOCKS_TO_KEEP) {
        LogPrint(BCLog::RPC, "Attempt to prune blocks close to the tip.  Retaining the minimum number of blocks.\n");
        height = chainHeight - MIN_BLOCKS_TO_KEEP;
    }

    PruneBlockFilesManual(height);
    return uint64_t(height);
}

static UniValue gettxoutsetinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "gettxoutsetinfo\n"
            "\nReturns statistics about the unspent transaction output set.\n"
            "Note this call may take some time.\n"
            "\nResult:\n"
            "{\n"
            "  \"height\":n,     (numeric) The current block height (index)\n"
            "  \"bestblock\": \"hex\",   (string) The hash of the block at the tip of the chain\n"
            "  \"transactions\": n,      (numeric) The number of transactions with unspent outputs\n"
            "  \"txouts\": n,            (numeric) The number of unspent transaction outputs\n"
            "  \"bogosize\": n,          (numeric) A meaningless metric for UTXO set size\n"
            "  \"hash_serialized_2\": \"hash\", (string) The serialized hash\n"
            "  \"disk_size\": n,         (numeric) The estimated size of the chainstate on disk\n"
            "  \"total_amount\": x.xxx          (numeric) The total amount\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("gettxoutsetinfo", "")
            + HelpExampleRpc("gettxoutsetinfo", "")
        );

    UniValue ret(UniValue::VOBJ);

    CCoinsStats stats;
    FlushStateToDisk();
    if (GetUTXOStats(pcoinsdbview.get(), stats)) {
        ret.pushKV("height", (int64_t)stats.nHeight);
        ret.pushKV("bestblock", stats.hashBlock.GetHex());
        ret.pushKV("transactions", (int64_t)stats.nTransactions);
        ret.pushKV("txouts", (int64_t)stats.nTransactionOutputs);
        ret.pushKV("bogosize", (int64_t)stats.nBogoSize);
        ret.pushKV("hash_serialized_2", stats.hashSerialized.GetHex());
        ret.pushKV("disk_size", stats.nDiskSize);
        ret.pushKV("total_amount", ValueFromAmount(stats.nTotalAmount));
    } else {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Unable to read UTXO set");
    }
    return ret;
}

UniValue gettxout(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 3)
        throw std::runtime_error(
            "gettxout \"txid\" n ( include_mempool )\n"
            "\nReturns details about an unspent transaction output.\n"
            "\nArguments:\n"
            "1. \"txid\"             (string, required) The transaction id\n"
            "2. \"n\"                (numeric, required) vout number\n"
            "3. \"include_mempool\"  (boolean, optional) Whether to include the mempool. Default: true."
            "     Note that an unspent output that is spent in the mempool won't appear.\n"
            "\nResult:\n"
            "{\n"
            "  \"bestblock\":  \"hash\",    (string) The hash of the block at the tip of the chain\n"
            "  \"confirmations\" : n,       (numeric) The number of confirmations\n"
            "  \"value\" : x.xxx,           (numeric) The transaction value in " + CURRENCY_UNIT + "\n"
            "  \"scriptPubKey\" : {         (json object)\n"
            "     \"asm\" : \"code\",       (string) \n"
            "     \"hex\" : \"hex\",        (string) \n"
            "     \"reqSigs\" : n,          (numeric) Number of required signatures\n"
            "     \"type\" : \"pubkeyhash\", (string) The type, eg pubkeyhash\n"
            "     \"addresses\" : [          (array of string) array of VERGE addresses\n"
            "        \"address\"     (string) VERGE address\n"
            "        ,...\n"
            "     ]\n"
            "  },\n"
            "  \"coinbase\" : true|false   (boolean) Coinbase or not\n"
            "}\n"

            "\nExamples:\n"
            "\nGet unspent transactions\n"
            + HelpExampleCli("listunspent", "") +
            "\nView the details\n"
            + HelpExampleCli("gettxout", "\"txid\" 1") +
            "\nAs a json rpc call\n"
            + HelpExampleRpc("gettxout", "\"txid\", 1")
        );

    LOCK(cs_main);

    UniValue ret(UniValue::VOBJ);

    std::string strHash = request.params[0].get_str();
    uint256 hash(uint256S(strHash));
    int n = request.params[1].get_int();
    COutPoint out(hash, n);
    bool fMempool = true;
    if (!request.params[2].isNull())
        fMempool = request.params[2].get_bool();

    Coin coin;
    if (fMempool) {
        LOCK(mempool.cs);
        CCoinsViewMemPool view(pcoinsTip.get(), mempool);
        if (!view.GetCoin(out, coin) || mempool.isSpent(out)) {
            return NullUniValue;
        }
    } else {
        if (!pcoinsTip->GetCoin(out, coin)) {
            return NullUniValue;
        }
    }

    const CBlockIndex* pindex = LookupBlockIndex(pcoinsTip->GetBestBlock());
    ret.pushKV("bestblock", pindex->GetBlockHash().GetHex());
    if (coin.nHeight == MEMPOOL_HEIGHT) {
        ret.pushKV("confirmations", 0);
    } else {
        ret.pushKV("confirmations", (int64_t)(pindex->nHeight - coin.nHeight + 1));
    }
    ret.pushKV("value", ValueFromAmount(coin.out.nValue));
    UniValue o(UniValue::VOBJ);
    ScriptPubKeyToUniv(coin.out.scriptPubKey, o, true);
    ret.pushKV("scriptPubKey", o);
    ret.pushKV("coinbase", (bool)coin.fCoinBase);

    return ret;
}

static UniValue verifychain(const JSONRPCRequest& request)
{
    int nCheckLevel = gArgs.GetArg("-checklevel", DEFAULT_CHECKLEVEL);
    int nCheckDepth = gArgs.GetArg("-checkblocks", DEFAULT_CHECKBLOCKS);
    if (request.fHelp || request.params.size() > 2)
        throw std::runtime_error(
            "verifychain ( checklevel nblocks )\n"
            "\nVerifies blockchain database.\n"
            "\nArguments:\n"
            "1. checklevel   (numeric, optional, 0-4, default=" + strprintf("%d", nCheckLevel) + ") How thorough the block verification is.\n"
            "2. nblocks      (numeric, optional, default=" + strprintf("%d", nCheckDepth) + ", 0=all) The number of blocks to check.\n"
            "\nResult:\n"
            "true|false       (boolean) Verified or not\n"
            "\nExamples:\n"
            + HelpExampleCli("verifychain", "")
            + HelpExampleRpc("verifychain", "")
        );

    LOCK(cs_main);

    if (!request.params[0].isNull())
        nCheckLevel = request.params[0].get_int();
    if (!request.params[1].isNull())
        nCheckDepth = request.params[1].get_int();

    return CVerifyDB().VerifyDB(Params(), pcoinsTip.get(), nCheckLevel, nCheckDepth);
}

/** Implementation of IsSuperMajority with better feedback */
static UniValue SoftForkMajorityDesc(int version, CBlockIndex* pindex, const Consensus::Params& consensusParams)
{
    UniValue rv(UniValue::VOBJ);
    bool activated = false;
    switch(version)
    {
        case 2:
            activated = pindex->nHeight >= consensusParams.BIP34Height;
            break;
        case 3:
            activated = pindex->nHeight >= consensusParams.BIP66Height;
            break;
        case 4:
            activated = pindex->nHeight >= consensusParams.BIP65Height;
            break;
    }
    rv.pushKV("status", activated);
    return rv;
}

static UniValue SoftForkDesc(const std::string &name, int version, CBlockIndex* pindex, const Consensus::Params& consensusParams)
{
    UniValue rv(UniValue::VOBJ);
    rv.pushKV("id", name);
    rv.pushKV("version", version);
    rv.pushKV("reject", SoftForkMajorityDesc(version, pindex, consensusParams));
    return rv;
}

static UniValue BIP9SoftForkDesc(const Consensus::Params& consensusParams, Consensus::DeploymentPos id)
{
    UniValue rv(UniValue::VOBJ);
    const ThresholdState thresholdState = VersionBitsTipState(consensusParams, id);
    switch (thresholdState) {
    case ThresholdState::DEFINED: rv.pushKV("status", "defined"); break;
    case ThresholdState::STARTED: rv.pushKV("status", "started"); break;
    case ThresholdState::LOCKED_IN: rv.pushKV("status", "locked_in"); break;
    case ThresholdState::ACTIVE: rv.pushKV("status", "active"); break;
    case ThresholdState::FAILED: rv.pushKV("status", "failed"); break;
    }
    if (ThresholdState::STARTED == thresholdState)
    {
        rv.pushKV("bit", consensusParams.vDeployments[id].bit);
    }
    rv.pushKV("startTime", consensusParams.vDeployments[id].nStartTime);
    rv.pushKV("timeout", consensusParams.vDeployments[id].nTimeout);
    rv.pushKV("since", VersionBitsTipStateSinceHeight(consensusParams, id));
    if (ThresholdState::STARTED == thresholdState)
    {
        UniValue statsUV(UniValue::VOBJ);
        BIP9Stats statsStruct = VersionBitsTipStatistics(consensusParams, id);
        statsUV.pushKV("period", statsStruct.period);
        statsUV.pushKV("threshold", statsStruct.threshold);
        statsUV.pushKV("elapsed", statsStruct.elapsed);
        statsUV.pushKV("count", statsStruct.count);
        statsUV.pushKV("possible", statsStruct.possible);
        rv.pushKV("statistics", statsUV);
    }
    return rv;
}

static void BIP9SoftForkDescPushBack(UniValue& bip9_softforks, const Consensus::Params& consensusParams, Consensus::DeploymentPos id)
{
    // Deployments with timeout value of 0 are hidden.
    // A timeout value of 0 guarantees a softfork will never be activated.
    // This is used when softfork codes are merged without specifying the deployment schedule.
    if (consensusParams.vDeployments[id].nTimeout > 0)
        bip9_softforks.pushKV(VersionBitsDeploymentInfo[id].name, BIP9SoftForkDesc(consensusParams, id));
}

UniValue getblockchaininfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getblockchaininfo\n"
            "Returns an object containing various state info regarding blockchain processing.\n"
            "\nResult:\n"
            "{\n"
            "  \"chain\": \"xxxx\",              (string) current network name as defined in BIP70 (main, test, regtest)\n"
            "  \"blocks\": xxxxxx,             (numeric) the current number of blocks processed in the server\n"
            "  \"headers\": xxxxxx,            (numeric) the current number of headers we have validated\n"
            "  \"bestblockhash\": \"...\",       (string) the hash of the currently best block\n"
            "  \"reorgprotectionmode\": \"...\", (string) pow-depth or pos-finality\n"
            "  \"maxreorgdepth\": n,            (numeric or null) PoW rollback limit; null under PoS finality\n"
            "  \"reorgprotectedheight\": n,     (numeric or null) protected height, if available\n"
            "  \"reorgprotectedhash\": \"...\",   (string or null) hash at the protected height\n"
            "  \"difficulty\": xxxxxx,         (numeric) the current difficulty\n"
            "  \"mediantime\": xxxxxx,         (numeric) median time for the current best block\n"
            "  \"verificationprogress\": xxxx, (numeric) estimate of verification progress [0..1]\n"
            "  \"initialblockdownload\": xxxx, (bool) (debug information) estimate of whether this node is in Initial Block Download mode.\n"
            "  \"chaincurrentforservices\": xxxx, (bool) whether the active chain contains the best known validated header.\n"
            "  \"chainwork\": \"xxxx\"           (string) total amount of work in active chain, in hexadecimal\n"
            "  \"size_on_disk\": xxxxxx,       (numeric) the estimated size of the block and undo files on disk\n"
            "  \"pruned\": xx,                 (boolean) if the blocks are subject to pruning\n"
            "  \"pruneheight\": xxxxxx,        (numeric) lowest-height complete block stored (only present if pruning is enabled)\n"
            "  \"automatic_pruning\": xx,      (boolean) whether automatic pruning is enabled (only present if pruning is enabled)\n"
            "  \"prune_target_size\": xxxxxx,  (numeric) the target size used by pruning (only present if automatic pruning is enabled)\n"
            "  \"softforks\": [                (array) status of softforks in progress\n"
            "     {\n"
            "        \"id\": \"xxxx\",           (string) name of softfork\n"
            "        \"version\": xx,          (numeric) block version\n"
            "        \"reject\": {             (object) progress toward rejecting pre-softfork blocks\n"
            "           \"status\": xx,        (boolean) true if threshold reached\n"
            "        },\n"
            "     }, ...\n"
            "  ],\n"
            "  \"bip9_softforks\": {           (object) status of BIP9 softforks in progress\n"
            "     \"xxxx\" : {                 (string) name of the softfork\n"
            "        \"status\": \"xxxx\",       (string) one of \"defined\", \"started\", \"locked_in\", \"active\", \"failed\"\n"
            "        \"bit\": xx,              (numeric) the bit (0-28) in the block version field used to signal this softfork (only for \"started\" status)\n"
            "        \"startTime\": xx,        (numeric) the minimum median time past of a block at which the bit gains its meaning\n"
            "        \"timeout\": xx,          (numeric) the median time past of a block at which the deployment is considered failed if not yet locked in\n"
            "        \"since\": xx,            (numeric) height of the first block to which the status applies\n"
            "        \"statistics\": {         (object) numeric statistics about BIP9 signalling for a softfork (only for \"started\" status)\n"
            "           \"period\": xx,        (numeric) the length in blocks of the BIP9 signalling period \n"
            "           \"threshold\": xx,     (numeric) the number of blocks with the version bit set required to activate the feature \n"
            "           \"elapsed\": xx,       (numeric) the number of blocks elapsed since the beginning of the current period \n"
            "           \"count\": xx,         (numeric) the number of blocks with the version bit set in the current period \n"
            "           \"possible\": xx       (boolean) returns false if there are not enough blocks left in this period to pass activation threshold \n"
            "        }\n"
            "     }\n"
            "  }\n"
            "  \"warnings\" : \"...\",           (string) any network and blockchain warnings.\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("getblockchaininfo", "")
            + HelpExampleRpc("getblockchaininfo", "")
        );

    LOCK(cs_main);

    UniValue obj(UniValue::VOBJ);
    obj.pushKV("chain",                 Params().NetworkIDString());
    obj.pushKV("blocks",                (int)chainActive.Height());
    obj.pushKV("headers",               pindexBestHeader ? pindexBestHeader->nHeight : -1);
    obj.pushKV("bestblockhash",         chainActive.Tip()->GetBlockHash().GetHex());
    const bool pos_finality = Params().GetConsensus().IsPoSActive(chainActive.Height() + 1);
    const CBlockIndex* protected_block = nullptr;
    if (pos_finality) {
        const pos::Checkpoint& finalized = GetPoSStateView().Finalized();
        if (!finalized.root.IsNull()) protected_block = LookupBlockIndex(finalized.root);
    } else {
        protected_block = chainActive[std::max(0, chainActive.Height() - MAX_AUTOMATIC_REORG_DEPTH)];
    }
    obj.pushKV("reorgprotectionmode", pos_finality ? "pos-finality" : "pow-depth");
    obj.pushKV("maxreorgdepth", pos_finality ? UniValue() : UniValue(MAX_AUTOMATIC_REORG_DEPTH));
    obj.pushKV("reorgprotectedheight", protected_block ? UniValue(protected_block->nHeight) : UniValue());
    obj.pushKV("reorgprotectedhash", protected_block ? UniValue(protected_block->GetBlockHash().GetHex()) : UniValue());
    obj.pushKV("difficulty",            (double)GetDifficulty(chainActive.Tip()));
    obj.pushKV("mediantime",            (int64_t)chainActive.Tip()->GetMedianTimePast());
    obj.pushKV("verificationprogress",  GuessVerificationProgress(Params().TxData(), chainActive.Tip()));
    obj.pushKV("initialblockdownload",  IsInitialBlockDownload());
    obj.pushKV("chaincurrentforservices", IsChainCurrentForServices());
    obj.pushKV("chainwork",             chainActive.Tip()->nChainWork.GetHex());
    obj.pushKV("size_on_disk",          CalculateCurrentUsage());
    obj.pushKV("pruned",                fPruneMode);
    if (fPruneMode) {
        CBlockIndex* block = chainActive.Tip();
        assert(block);
        while (block->pprev && (block->pprev->nStatus & BLOCK_HAVE_DATA)) {
            block = block->pprev;
        }

        obj.pushKV("pruneheight",        block->nHeight);

        // if 0, execution bypasses the whole if block.
        bool automatic_pruning = (gArgs.GetArg("-prune", 0) != 1);
        obj.pushKV("automatic_pruning",  automatic_pruning);
        if (automatic_pruning) {
            obj.pushKV("prune_target_size",  nPruneTarget);
        }
    }

    const Consensus::Params& consensusParams = Params().GetConsensus();
    CBlockIndex* tip = chainActive.Tip();
    UniValue softforks(UniValue::VARR);
    UniValue bip9_softforks(UniValue::VOBJ);
    softforks.push_back(SoftForkDesc("bip34", 2, tip, consensusParams));
    softforks.push_back(SoftForkDesc("bip66", 3, tip, consensusParams));
    softforks.push_back(SoftForkDesc("bip65", 4, tip, consensusParams));
    for (int pos = Consensus::DEPLOYMENT_CSV; pos != Consensus::MAX_VERSION_BITS_DEPLOYMENTS; ++pos) {
        BIP9SoftForkDescPushBack(bip9_softforks, consensusParams, static_cast<Consensus::DeploymentPos>(pos));
    }
    obj.pushKV("softforks",             softforks);
    obj.pushKV("bip9_softforks", bip9_softforks);

    obj.pushKV("warnings", GetWarnings("statusbar"));
    return obj;
}

static UniValue getpqinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || !request.params.empty()) {
        throw std::runtime_error(
            "getpqinfo\n"
            "Returns schema-versioned public PQ/PQPoS network capabilities and the active chain context.\n"
            "Available before and after activation; no wallet, txindex or posutxoindex is required.\n"
            "Static network, activation, addresses, headers, transactions and signing objects describe\n"
            "the configured protocol, not whether an operation is currently permitted. Consult chain\n"
            "for tip identity, synchronization and next-block activation status.\n"
            "This does not export keys or specify the Core wallet's key derivation. Clients must pin\n"
            "their expected network/genesis and supported rules; server metadata is not a trust root.\n"
            "\nResult objects: schema_version, network, network_id, genesis_hash, atomic_units_per_coin,\n"
            "chain, activation, addresses, headers, transactions, signing, limits.\n"
            "Amounts and sizes are integer atomic units and bytes, respectively.\n"
            "\nExamples:\n"
            + HelpExampleCli("getpqinfo", "")
            + HelpExampleRpc("getpqinfo", ""));
    }

    const bool backend_available = pos::experimental::MLDSA44Available();
    LOCK(cs_main);
    const CBlockIndex* tip = chainActive.Tip();
    if (tip == nullptr) {
        throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD, "Active chain is not initialized");
    }
    const CChainParams& chainparams = Params();
    const Consensus::Params& params = chainparams.GetConsensus();
    const int next_height = tip->nHeight + 1;
    const bool next_pos = params.IsPoSActive(next_height);

    UniValue result(UniValue::VOBJ);
    result.pushKV("schema_version", 1);
    result.pushKV("network", chainparams.NetworkIDString());
    result.pushKV("network_id", static_cast<uint64_t>(params.nPoSNetworkId));
    result.pushKV("genesis_hash", chainparams.GenesisBlock().GetHash().GetHex());
    result.pushKV("atomic_units_per_coin", static_cast<int64_t>(COIN));

    UniValue chain(UniValue::VOBJ);
    chain.pushKV("height", tip->nHeight);
    chain.pushKV("best_block_hash", tip->GetBlockHash().GetHex());
    chain.pushKV("initial_block_download", IsInitialBlockDownload());
    chain.pushKV("current_for_services", IsChainCurrentForServices());
    chain.pushKV("pos_active", params.IsPoSActive(tip->nHeight));
    chain.pushKV("next_block_height", next_height);
    chain.pushKV("next_block_proof", next_pos ? "pos" : "pow");
    chain.pushKV("pq_spending_active", params.ArePQRulesActive(next_height));
    result.pushKV("chain", chain);

    UniValue activation(UniValue::VOBJ);
    activation.pushKV("bond_rules_height", params.nPoSBondRulesHeight);
    activation.pushKV("pq_spending_height", params.nPoSBondRulesHeight);
    activation.pushKV("pos_height", params.nPoSActivationHeight);
    result.pushKV("activation", activation);

    UniValue addresses(UniValue::VOBJ), accepted_hrps(UniValue::VARR);
    addresses.pushKV("encoding", "bech32m");
    addresses.pushKV("hrp", chainparams.Bech32PQHRP());
    accepted_hrps.push_back(chainparams.Bech32PQHRP());
    const std::string& network = chainparams.NetworkIDString();
    if (network == CBaseChainParams::MAIN) accepted_hrps.push_back("xvgpq");
    else if (network == CBaseChainParams::TESTNET) accepted_hrps.push_back("xvgtpq");
    else if (network == CBaseChainParams::REGTEST) accepted_hrps.push_back("xvgrpq");
    addresses.pushKV("accepted_hrps", accepted_hrps);
    addresses.pushKV("has_witness_version", false);
    addresses.pushKV("key_id_bytes", 32);
    addresses.pushKV("single_key_payload_bytes", 32);
    addresses.pushKV("single_key_script_type", "pq_keyhash");
    addresses.pushKV("multisig_payload_version", 1);
    addresses.pushKV("multisig_payload_bytes", 33);
    addresses.pushKV("multisig_script_type", "pq_multisig");
    result.pushKV("addresses", addresses);

    UniValue headers(UniValue::VOBJ);
    headers.pushKV("pow_bytes", 80);
    headers.pushKV("pos_bytes", 112);
    headers.pushKV("pos_version_bit", static_cast<uint64_t>(pos::BLOCK_VERSION_POS));
    headers.pushKV("pos_discriminator_nbits", 0);
    headers.pushKV("pos_required_nonce", 0);
    headers.pushKV("pow_block_id_hash", "scrypt-1024-1-1-256");
    headers.pushKV("pos_block_id_hash", "sha256d");
    result.pushKV("headers", headers);

    UniValue transactions(UniValue::VOBJ);
    transactions.pushKV("timestamp", true);
    transactions.pushKV("segwit", false);
    transactions.pushKV("pos_version", TRANSACTION_VERSION_POS_REPLAY_PROTECTED);
    transactions.pushKV("pos_replay_marker", static_cast<uint64_t>(TRANSACTION_POS_REPLAY_MARKER));
    transactions.pushKV("pos_sighash_flag", SIGHASH_POS_FORKID);
    result.pushKV("transactions", transactions);

    UniValue signing(UniValue::VOBJ);
    signing.pushKV("algorithm", "ML-DSA-44");
    signing.pushKV("backend_available", backend_available);
    signing.pushKV("key_seed_bytes", static_cast<uint64_t>(pos::experimental::MLDSA44_SEED_SIZE));
    signing.pushKV("public_key_bytes", static_cast<uint64_t>(PQ_PUBLIC_KEY_BYTES));
    signing.pushKV("signature_bytes", static_cast<uint64_t>(PQ_SIGNATURE_BYTES));
    signing.pushKV("key_id_hash", "sha256d");
    signing.pushKV("key_id_domain", "Verge/PQKey/MLDSA44/v1");
    const auto& context = pos::experimental::PQTransactionContext();
    signing.pushKV("transaction_context", std::string(context.begin(), context.end()));
    signing.pushKV("pos_replay_domain", "VergePoS/TxSignature/v1");
    signing.pushKV("producer_authentication", "schnorr-mldsa44-v2");
    signing.pushKV("eligibility_scheme", "public-stake-weighted-v1");
    result.pushKV("signing", signing);

    UniValue limits(UniValue::VOBJ);
    limits.pushKV("next_block_max_weight", static_cast<uint64_t>(GetMaxBlockWeight(next_pos)));
    limits.pushKV("next_block_max_bytes", static_cast<uint64_t>(GetMaxBlockWeight(next_pos) / WITNESS_SCALE_FACTOR));
    limits.pushKV("standard_transaction_max_bytes", static_cast<uint64_t>(MAX_STANDARD_TX_WEIGHT / WITNESS_SCALE_FACTOR));
    limits.pushKV("pre_pos_script_sig_max_bytes", static_cast<uint64_t>(MAX_SCRIPT_SIZE));
    limits.pushKV("pq_multisig_script_sig_max_bytes", static_cast<uint64_t>(PQ_MULTISIG_MAX_SCRIPTSIG_BYTES));
    limits.pushKV("pq_multisig_max_keys", static_cast<uint64_t>(PQ_MULTISIG_MAX_KEYS));
    limits.pushKV("pq_signature_sigop_cost", static_cast<uint64_t>(PQ_SIGOP_COST));
    result.pushKV("limits", limits);
    return result;
}

static UniValue getposinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || !request.params.empty()) {
        throw std::runtime_error(
            "getposinfo\n"
            "Returns network-wide proof-of-stake activation, bond, snapshot, "
            "voting, and finality state.\n"
            "trusted_checkpoint includes configured, maximum_age_blocks and refresh_recommended; configured checkpoints also include height, hash and age_blocks. The refresh recommendation is a bootstrap warning, not a block-validity rule.\n"
            "\nExamples:\n"
            + HelpExampleCli("getposinfo", "")
            + HelpExampleRpc("getposinfo", ""));
    }

    std::vector<CNodeStats> peer_stats;
    std::map<NodeId, CNodeStateStats> peer_state_stats;
    if (g_connman) {
        g_connman->GetNodeStats(peer_stats);
        for (const CNodeStats& peer : peer_stats) {
            CNodeStateStats stats;
            if (GetNodeStateStats(peer.nodeid, stats)) {
                peer_state_stats.emplace(peer.nodeid, std::move(stats));
            }
        }
    }

    LOCK(cs_main);
    const CBlockIndex* tip = chainActive.Tip();
    if (tip == nullptr) {
        throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD,
                           "Block chain is not initialized");
    }

    const Consensus::Params& params = Params().GetConsensus();
    const pos::State& state = GetPoSStateView();
    uint64_t eligibility_epoch = 0;
    const pos::StakeSnapshot* eligible_snapshot = GetReportingSnapshot(
        state, params, eligibility_epoch);
    const pos::StakeSnapshot* initial_snapshot =
        state.FindSnapshot(pos::INITIAL_SNAPSHOT_EPOCH);

    CAmount total_bond_value = 0;
    CAmount largest_bond_value = 0;
    using BondOwnerKey = boost::variant<CKeyID, PQKeyHash>;
    std::set<BondOwnerKey> reward_keys;
    std::set<BondOwnerKey> withdrawal_keys;
    for (const auto& item : state.Bonds()) {
        if (MoneyRange(total_bond_value + item.second.value)) {
            total_bond_value += item.second.value;
        }
        largest_bond_value = std::max(largest_bond_value, item.second.value);
        const pos::BondData& bond = item.second.data;
        if (bond.version == pos::HYBRID_POS_OBJECT_VERSION) {
            reward_keys.emplace(PQKeyHash(bond.pq_reward_key_id));
            withdrawal_keys.emplace(PQKeyHash(bond.pq_withdrawal_key_id));
        } else {
            reward_keys.emplace(CKeyID(bond.reward_key_id));
            withdrawal_keys.emplace(CKeyID(bond.withdrawal_key_id));
        }
    }
    CAmount latest_vote_weight = 0;
    CAmount eligible_vote_weight = 0;
    uint64_t eligible_latest_votes = 0;
    for (const auto& item : state.LatestVotes()) {
        const CAmount weight = state.GetVoteWeight(item.second);
        if (weight > 0 && MoneyRange(latest_vote_weight + weight)) {
            latest_vote_weight += weight;
        }
        if (eligible_snapshot != nullptr && weight > 0 &&
            item.second.snapshot_epoch == eligible_snapshot->source_epoch &&
            SnapshotContains(eligible_snapshot, item.first) &&
            MoneyRange(eligible_vote_weight + weight)) {
            eligible_vote_weight += weight;
            ++eligible_latest_votes;
        }
    }

    UniValue result(UniValue::VOBJ);
    const int current_height = tip->nHeight;
    const bool active = params.IsPoSActive(current_height);
    result.pushKV("active", active);
    result.pushKV("status", active ? "active" : "waiting_for_activation");
    result.pushKV("current_height", current_height);
    result.pushKV("best_block_hash", tip->GetBlockHash().GetHex());
    result.pushKV("best_block_time", static_cast<int64_t>(tip->nTime));
    result.pushKV("best_block_age", std::max<int64_t>(
        0, GetAdjustedTime() - static_cast<int64_t>(tip->nTime)));
    result.pushKV("initial_block_download", IsInitialBlockDownload());
    result.pushKV("chain_current_for_services", IsChainCurrentForServices());
    result.pushKV("adjusted_time", GetAdjustedTime());
    result.pushKV("local_time_offset", GetTimeOffset());
    result.pushKV("activation_height", params.nPoSActivationHeight);
    result.pushKV("bond_rules_height", params.nPoSBondRulesHeight);
    result.pushKV("bond_rules_active",
                  params.ArePoSBondRulesActive(current_height + 1));
    result.pushKV("blocks_until_activation", std::max<int64_t>(
        0, static_cast<int64_t>(params.nPoSActivationHeight) - current_height));
    result.pushKV("next_block_proof",
                  params.IsPoSActive(current_height + 1) ? "pos" : "pow");
    result.pushKV("minimum_bond", ValueFromAmount(params.nPoSMinStake));
    result.pushKV("bond_maturity", static_cast<uint64_t>(params.nPoSStakeMaturity));
    result.pushKV("unbonding_blocks", static_cast<uint64_t>(params.nPoSUnbondingBlocks));
    result.pushKV("slot_seconds", static_cast<uint64_t>(params.nPoSSlotSeconds));
    result.pushKV("eligibility_scheme", "public-stake-weighted-v1");
    result.pushKV("authentication_scheme", "schnorr-mldsa44-v2");
    result.pushKV("pq_spending_active", params.ArePQRulesActive(current_height + 1));
    result.pushKV("epoch_slots", static_cast<uint64_t>(params.nPoSEpochSlots));
    result.pushKV("snapshot_delay_epochs",
                  static_cast<uint64_t>(params.nPoSSnapshotDelayEpochs));
    result.pushKV("state_block_hash", state.BestBlock().GetHex());
    result.pushKV("tracked_bonds", static_cast<uint64_t>(state.Bonds().size()));
    result.pushKV("tracked_bond_value", ValueFromAmount(total_bond_value));
    result.pushKV("largest_bond_value", ValueFromAmount(largest_bond_value));
    result.pushKV("largest_bond_percent", total_bond_value > 0
        ? 100.0 * static_cast<double>(largest_bond_value) /
              static_cast<double>(total_bond_value)
        : 0.0);
    result.pushKV("unique_reward_keys",
                  static_cast<uint64_t>(reward_keys.size()));
    result.pushKV("unique_withdrawal_keys",
                  static_cast<uint64_t>(withdrawal_keys.size()));
    result.pushKV("latest_votes",
                  static_cast<uint64_t>(state.LatestVotes().size()));
    result.pushKV("latest_vote_weight", ValueFromAmount(latest_vote_weight));
    result.pushKV("eligible_latest_votes", eligible_latest_votes);
    result.pushKV("eligible_latest_vote_weight",
                  ValueFromAmount(eligible_vote_weight));

    if (state.HasPoS()) {
        result.pushKV("current_epoch", state.LastPoSEpoch());
        const CBlockIndex* final_pow = params.nPoSActivationHeight > 0
            ? chainActive[params.nPoSActivationHeight - 1] : nullptr;
        pos::SlotInfo slot;
        if (final_pow != nullptr &&
            pos::GetSlotInfo(final_pow->nTime, tip->nTime, params, slot)) {
            result.pushKV("current_slot",
                          static_cast<uint64_t>(slot.slot_in_epoch));
            result.pushKV("global_slot", slot.global_slot);
            const uint64_t elapsed_slots =
                static_cast<uint64_t>(slot.slot_in_epoch) + 1;
            uint64_t epoch_blocks = 0;
            for (const CBlockIndex* index = tip;
                 index != nullptr && pos::IsPoSHeader(index->nVersion, index->nBits);
                 index = index->pprev) {
                pos::SlotInfo index_slot;
                if (!pos::GetSlotInfo(final_pow->nTime, index->nTime, params,
                                      index_slot) ||
                    index_slot.epoch != slot.epoch) {
                    break;
                }
                ++epoch_blocks;
            }
            result.pushKV("current_epoch_blocks", epoch_blocks);
            result.pushKV("current_epoch_elapsed_slots", elapsed_slots);
            result.pushKV("current_epoch_missed_slots",
                          elapsed_slots > epoch_blocks
                              ? elapsed_slots - epoch_blocks : 0);
            result.pushKV("current_epoch_occupied_percent",
                          elapsed_slots > 0
                              ? 100.0 * static_cast<double>(epoch_blocks) /
                                    static_cast<double>(elapsed_slots)
                              : 0.0);
            const int64_t adjusted_time = std::max<int64_t>(0, GetAdjustedTime());
            const uint64_t adjusted_slot =
                static_cast<uint64_t>(adjusted_time) / params.nPoSSlotSeconds;
            result.pushKV("tip_slot_lag",
                          adjusted_slot > slot.global_slot
                              ? adjusted_slot - slot.global_slot : 0);
            result.pushKV("seconds_until_next_slot",
                          params.nPoSSlotSeconds -
                              static_cast<uint64_t>(adjusted_time) %
                                  params.nPoSSlotSeconds);
        }
    }

    UniValue initial(UniValue::VOBJ);
    initial.pushKV("available", initial_snapshot != nullptr);
    if (initial_snapshot != nullptr) {
        initial.pushKV("source_height", initial_snapshot->source_height);
        initial.pushKV("bonds",
                       static_cast<uint64_t>(initial_snapshot->entries.size()));
        initial.pushKV("value", ValueFromAmount(initial_snapshot->total_value));
        initial.pushKV("root", initial_snapshot->root.GetHex());
    }
    result.pushKV("initial_snapshot", initial);

    UniValue eligible(UniValue::VOBJ);
    eligible.pushKV("available", eligible_snapshot != nullptr);
    eligible.pushKV("eligibility_epoch", eligibility_epoch);
    if (eligible_snapshot != nullptr) {
        eligible.pushKV("source_epoch",
                        eligible_snapshot->source_epoch == pos::INITIAL_SNAPSHOT_EPOCH
                            ? -1 : static_cast<int64_t>(eligible_snapshot->source_epoch));
        eligible.pushKV("source_height", eligible_snapshot->source_height);
        eligible.pushKV("bonds",
                        static_cast<uint64_t>(eligible_snapshot->entries.size()));
        eligible.pushKV("value", ValueFromAmount(eligible_snapshot->total_value));
        eligible.pushKV("root", eligible_snapshot->root.GetHex());
        eligible.pushKV("vote_participation_percent",
                        eligible_snapshot->total_value > 0
                            ? 100.0 * static_cast<double>(eligible_vote_weight) /
                                  static_cast<double>(eligible_snapshot->total_value)
                            : 0.0);
        std::vector<pos::SnapshotEntry> concentration =
            eligible_snapshot->entries;
        std::sort(concentration.begin(), concentration.end(),
                  [](const pos::SnapshotEntry& a,
                     const pos::SnapshotEntry& b) {
                      if (a.bond.value != b.bond.value) {
                          return a.bond.value > b.bond.value;
                      }
                      return a.outpoint < b.outpoint;
                  });
        UniValue largest(UniValue::VARR);
        CAmount largest_ten_value = 0;
        const size_t limit = std::min<size_t>(10, concentration.size());
        for (size_t i = 0; i < limit; ++i) {
            const pos::SnapshotEntry& snapshot_entry = concentration[i];
            if (MoneyRange(largest_ten_value + snapshot_entry.bond.value)) {
                largest_ten_value += snapshot_entry.bond.value;
            }
            UniValue bond(UniValue::VOBJ);
            bond.pushKV("txid", snapshot_entry.outpoint.hash.GetHex());
            bond.pushKV("vout",
                        static_cast<uint64_t>(snapshot_entry.outpoint.n));
            bond.pushKV("amount",
                        ValueFromAmount(snapshot_entry.bond.value));
            bond.pushKV("percent", eligible_snapshot->total_value > 0
                ? 100.0 * static_cast<double>(snapshot_entry.bond.value) /
                      static_cast<double>(eligible_snapshot->total_value)
                : 0.0);
            largest.push_back(bond);
        }
        eligible.pushKV("largest_ten_value",
                        ValueFromAmount(largest_ten_value));
        eligible.pushKV("largest_ten_percent",
                        eligible_snapshot->total_value > 0
                            ? 100.0 * static_cast<double>(largest_ten_value) /
                                  static_cast<double>(eligible_snapshot->total_value)
                            : 0.0);
        eligible.pushKV("largest_bonds", largest);
        eligible.pushKV("concentration_basis", "individual bond outpoints; operator identity cannot be inferred on-chain");
    }
    result.pushKV("eligible_snapshot", eligible);
    result.pushKV("latest_checkpoint",
                  PoSCheckpointToJSON(state.LatestCheckpoint()));
    result.pushKV("latest_justified",
                  PoSCheckpointToJSON(state.LatestJustified()));
    result.pushKV("finalized", PoSCheckpointToJSON(&state.Finalized()));

    const pos::Checkpoint* latest_checkpoint = state.LatestCheckpoint();
    const pos::Checkpoint& finalized_checkpoint = state.Finalized();
    if (latest_checkpoint != nullptr &&
        latest_checkpoint->epoch != pos::FINAL_POW_CHECKPOINT_EPOCH) {
        const uint64_t lag =
            finalized_checkpoint.epoch == pos::FINAL_POW_CHECKPOINT_EPOCH
                ? latest_checkpoint->epoch + 1
                : (latest_checkpoint->epoch >= finalized_checkpoint.epoch
                       ? latest_checkpoint->epoch - finalized_checkpoint.epoch
                       : 0);
        result.pushKV("finality_lag_epochs", lag);
    }

    UniValue trusted(UniValue::VOBJ);
    trusted.pushKV("configured", params.nPoSTrustedCheckpointHeight >= 0 &&
                                     !params.hashPoSTrustedCheckpoint.IsNull());
    trusted.pushKV("refresh_recommended", pos::NeedsTrustedCheckpointRefresh(params, current_height));
    trusted.pushKV("maximum_age_blocks", static_cast<int64_t>(params.nPoSUnbondingBlocks));
    if (params.nPoSTrustedCheckpointHeight >= 0 &&
        !params.hashPoSTrustedCheckpoint.IsNull()) {
        trusted.pushKV("height", params.nPoSTrustedCheckpointHeight);
        trusted.pushKV("hash", params.hashPoSTrustedCheckpoint.GetHex());
        trusted.pushKV("age_blocks", std::max<int64_t>(0,
            static_cast<int64_t>(current_height) - params.nPoSTrustedCheckpointHeight));
    }
    result.pushKV("trusted_checkpoint", trusted);

    UniValue network(UniValue::VOBJ);
    network.pushKV("p2p_enabled", g_connman != nullptr);
    network.pushKV("network_active",
                   g_connman != nullptr && g_connman->GetNetworkActive());
    network.pushKV("connections", static_cast<uint64_t>(peer_stats.size()));
    network.pushKV("local_protocol_version", PROTOCOL_VERSION);
    uint64_t inbound = 0;
    uint64_t outbound = 0;
    uint64_t peers_at_tip = 0;
    uint64_t matching_protocol = 0;
    uint64_t lower_protocol = 0;
    uint64_t higher_protocol = 0;
    uint64_t whitelisted = 0;
    uint64_t manual = 0;
    uint64_t bytes_sent = 0;
    uint64_t bytes_received = 0;
    double total_ping = 0.0;
    uint64_t ping_samples = 0;
    std::map<Network, uint64_t> peers_by_network;
    int minimum_starting_height = peer_stats.empty()
        ? -1 : std::numeric_limits<int>::max();
    int maximum_starting_height = -1;
    std::vector<int64_t> offsets;
    UniValue peers(UniValue::VARR);
    for (const CNodeStats& peer : peer_stats) {
        peer.fInbound ? ++inbound : ++outbound;
        if (peer.nVersion == PROTOCOL_VERSION) ++matching_protocol;
        else if (peer.nVersion < PROTOCOL_VERSION) ++lower_protocol;
        else ++higher_protocol;
        if (peer.fWhitelisted) ++whitelisted;
        if (peer.m_manual_connection) ++manual;
        bytes_sent += peer.nSendBytes;
        bytes_received += peer.nRecvBytes;
        ++peers_by_network[peer.addr.GetNetwork()];
        if (peer.dPingTime > 0.0) {
            total_ping += peer.dPingTime;
            ++ping_samples;
        }
        minimum_starting_height = std::min(minimum_starting_height,
                                           peer.nStartingHeight);
        maximum_starting_height = std::max(maximum_starting_height,
                                           peer.nStartingHeight);
        offsets.push_back(peer.nTimeOffset);

        UniValue item(UniValue::VOBJ);
        item.pushKV("id", peer.nodeid);
        item.pushKV("inbound", peer.fInbound);
        item.pushKV("manual", peer.m_manual_connection);
        item.pushKV("version", peer.nVersion);
        item.pushKV("subversion", peer.cleanSubVer);
        item.pushKV("services", strprintf("%016x", peer.nServices));
        item.pushKV("starting_height", peer.nStartingHeight);
        item.pushKV("time_offset", peer.nTimeOffset);
        item.pushKV("connected_since", peer.nTimeConnected);
        item.pushKV("last_send", peer.nLastSend);
        item.pushKV("last_receive", peer.nLastRecv);
        if (peer.dPingTime > 0.0) item.pushKV("ping_time", peer.dPingTime);
        const auto state_stats = peer_state_stats.find(peer.nodeid);
        if (state_stats != peer_state_stats.end()) {
            item.pushKV("synced_headers", state_stats->second.nSyncHeight);
            item.pushKV("synced_blocks", state_stats->second.nCommonHeight);
            item.pushKV("blocks_in_flight",
                        static_cast<uint64_t>(state_stats->second.vHeightInFlight.size()));
            item.pushKV("misbehavior_score", state_stats->second.nMisbehavior);
            if (state_stats->second.nCommonHeight >= current_height) {
                ++peers_at_tip;
            }
        }
        peers.push_back(item);
    }
    network.pushKV("inbound", inbound);
    network.pushKV("outbound", outbound);
    network.pushKV("peers_at_tip", peers_at_tip);
    network.pushKV("matching_protocol", matching_protocol);
    network.pushKV("lower_protocol", lower_protocol);
    network.pushKV("higher_protocol", higher_protocol);
    network.pushKV("manual", manual);
    network.pushKV("whitelisted", whitelisted);
    network.pushKV("bytes_sent", bytes_sent);
    network.pushKV("bytes_received", bytes_received);
    if (ping_samples > 0) {
        network.pushKV("average_ping_time",
                       total_ping / static_cast<double>(ping_samples));
    }
    UniValue network_counts(UniValue::VOBJ);
    for (const auto& count : peers_by_network) {
        network_counts.pushKV(GetNetworkName(count.first), count.second);
    }
    network.pushKV("connections_by_network", network_counts);
    network.pushKV("minimum_starting_height", minimum_starting_height);
    network.pushKV("maximum_starting_height", maximum_starting_height);
    if (!offsets.empty()) {
        std::sort(offsets.begin(), offsets.end());
        network.pushKV("median_peer_time_offset",
                       offsets[offsets.size() / 2]);
        network.pushKV("minimum_peer_time_offset", offsets.front());
        network.pushKV("maximum_peer_time_offset", offsets.back());
    }
    network.pushKV("peers", peers);
    result.pushKV("network", network);
    return result;
}

static UniValue BuildPoSNetworkStats(const CBlockIndex* tip, const pos::State& state,
                                    const Consensus::Params& params)
{
    UniValue result(UniValue::VOBJ);
    result.pushKV("schema_version", 1);
    result.pushKV("network", Params().NetworkIDString());
    result.pushKV("height", tip->nHeight);
    result.pushKV("bestblockhash", tip->GetBlockHash().GetHex());
    if (tip->pprev != nullptr) result.pushKV("previousblockhash", tip->pprev->GetBlockHash().GetHex());
    result.pushKV("state_block_hash", state.BestBlock().GetHex());
    result.pushKV("block_time", static_cast<int64_t>(tip->nTime));
    result.pushKV("active", params.IsPoSActive(tip->nHeight));
    const bool next_pos = params.IsPoSActive(tip->nHeight + 1);
    result.pushKV("next_block_proof", next_pos ? "pos" : "pow");
    result.pushKV("bond_rules_active", params.ArePoSBondRulesActive(tip->nHeight + 1));
    result.pushKV("pq_spending_active", params.ArePQRulesActive(tip->nHeight + 1));
    result.pushKV("eligibility_scheme", "public-stake-weighted-v1");
    result.pushKV("authentication_scheme", "schnorr-mldsa44-v2");

    UniValue rules(UniValue::VOBJ);
    rules.pushKV("activation_height", params.nPoSActivationHeight);
    rules.pushKV("bond_rules_height", params.nPoSBondRulesHeight);
    rules.pushKV("minimum_bond", ValueFromAmount(params.nPoSMinStake));
    rules.pushKV("bond_maturity", static_cast<uint64_t>(params.nPoSStakeMaturity));
    rules.pushKV("unbonding_blocks", static_cast<uint64_t>(params.nPoSUnbondingBlocks));
    rules.pushKV("slot_seconds", static_cast<uint64_t>(params.nPoSSlotSeconds));
    rules.pushKV("epoch_slots", static_cast<uint64_t>(params.nPoSEpochSlots));
    rules.pushKV("snapshot_delay_epochs", static_cast<uint64_t>(params.nPoSSnapshotDelayEpochs));
    rules.pushKV("next_block_max_weight", static_cast<uint64_t>(GetMaxBlockWeight(next_pos)));
    rules.pushKV("next_block_max_bytes", static_cast<uint64_t>(GetMaxBlockWeight(next_pos) / WITNESS_SCALE_FACTOR));
    rules.pushKV("max_votes_per_pos_block", static_cast<uint64_t>(pos::MaximumVotesForVersion(
        pos::HYBRID_POS_OBJECT_VERSION)));
    rules.pushKV("max_evidence_per_pos_block", static_cast<uint64_t>(pos::MAX_EVIDENCE_PER_BLOCK));
    result.pushKV("rules", rules);

    uint64_t eligibility_epoch = 0;
    const pos::StakeSnapshot* snapshot = GetReportingSnapshot(state, params, eligibility_epoch);
    PoSAmountStats total, immature, awaiting_activation, awaiting_snapshot, eligible, locked, projected;
    // A bond created after this height cannot mature by activation.
    const int64_t last_bond_height = static_cast<int64_t>(params.nPoSActivationHeight) - params.nPoSStakeMaturity;
    // Both collections are ordered by outpoint, allowing a linear merge rather
    // than a snapshot scan for every bond. No wallet or UTXO-set scan is needed.
    size_t snapshot_position = 0;
    for (const auto& item : state.Bonds()) {
        const COutPoint& outpoint = item.first;
        const pos::BondRecord& bond = item.second;
        total.Add(bond.value);
        if (bond.creation_height <= last_bond_height) projected.Add(bond.value);
        while (snapshot != nullptr && snapshot_position < snapshot->entries.size() &&
               snapshot->entries[snapshot_position].outpoint < outpoint) {
            ++snapshot_position;
        }
        const bool in_snapshot = snapshot != nullptr && snapshot_position < snapshot->entries.size() &&
            snapshot->entries[snapshot_position].outpoint == outpoint;
        if (static_cast<int64_t>(bond.creation_height) + params.nPoSStakeMaturity > tip->nHeight) {
            immature.Add(bond.value);
        } else if (!params.IsPoSActive(tip->nHeight + 1)) {
            awaiting_activation.Add(bond.value);
        } else if (state.IsEligibilityLocked(outpoint, eligibility_epoch, tip->nHeight + 1)) {
            locked.Add(bond.value);
        } else if (!in_snapshot) {
            awaiting_snapshot.Add(bond.value);
        } else {
            eligible.Add(bond.value);
        }
    }
    UniValue bonds(UniValue::VOBJ);
    bonds.pushKV("total", total.ToJSON());
    bonds.pushKV("immature", immature.ToJSON());
    bonds.pushKV("awaiting_activation", awaiting_activation.ToJSON());
    bonds.pushKV("awaiting_snapshot", awaiting_snapshot.ToJSON());
    bonds.pushKV("eligible", eligible.ToJSON());
    bonds.pushKV("eligibility_locked", locked.ToJSON());
    bonds.pushKV("unbonding_totals_available", false);
    bonds.pushKV("mempool_included", false);
    result.pushKV("bonds", bonds);

    // Regtest leaves activation unscheduled by default, so there is nothing to prepare for.
    const bool scheduled = params.nPoSActivationHeight != std::numeric_limits<int>::max();
    if (scheduled && !next_pos && params.ArePoSBondRulesActive(tip->nHeight + 1)) {
        UniValue readiness(UniValue::VOBJ);
        readiness.pushKV("last_bond_height", last_bond_height);
        readiness.pushKV("blocks_remaining", std::max<int64_t>(0, last_bond_height - tip->nHeight));
        readiness.pushKV("projected_stake", projected.ToJSON());
        readiness.pushKV("low_stake", projected.amount < g_pos_low_stake_warning);
        result.pushKV("activation_readiness", readiness);
    }

    UniValue snapshot_info(UniValue::VOBJ);
    snapshot_info.pushKV("available", snapshot != nullptr);
    snapshot_info.pushKV("eligibility_epoch", eligibility_epoch);
    snapshot_info.pushKV("concentration_basis", "bond_outpoints_not_operators");
    if (snapshot != nullptr) {
        snapshot_info.pushKV("source_epoch", PoSEpochToJSON(snapshot->source_epoch));
        snapshot_info.pushKV("source_height", snapshot->source_height);
        snapshot_info.pushKV("root", snapshot->root.GetHex());
        snapshot_info.pushKV("bonds", static_cast<uint64_t>(snapshot->entries.size()));
        snapshot_info.pushKV("amount", ValueFromAmount(snapshot->total_value));
        std::multiset<CAmount> largest;
        for (const auto& entry : snapshot->entries) {
            largest.insert(entry.bond.value);
            if (largest.size() > 10) largest.erase(largest.begin());
        }
        CAmount largest_ten = 0;
        for (CAmount amount : largest) largest_ten += amount;
        const CAmount largest_bond = largest.empty() ? 0 : *largest.rbegin();
        snapshot_info.pushKV("largest_bond_amount", ValueFromAmount(largest_bond));
        snapshot_info.pushKV("largest_ten_amount", ValueFromAmount(largest_ten));
        snapshot_info.pushKV("largest_bond_percent", snapshot->total_value > 0
            ? 100.0 * largest_bond / snapshot->total_value : 0.0);
        snapshot_info.pushKV("largest_ten_percent", snapshot->total_value > 0
            ? 100.0 * largest_ten / snapshot->total_value : 0.0);
    }
    result.pushKV("eligible_snapshot", snapshot_info);

    UniValue finality(UniValue::VOBJ);
    finality.pushKV("latest_checkpoint", PoSCheckpointToJSON(state.LatestCheckpoint()));
    finality.pushKV("latest_justified", PoSCheckpointToJSON(state.LatestJustified()));
    finality.pushKV("finalized", PoSCheckpointToJSON(&state.Finalized()));
    const CBlockIndex* finalized_index = LookupBlockIndex(state.Finalized().root);
    if (finalized_index != nullptr) {
        finality.pushKV("finalized_block_time", static_cast<int64_t>(finalized_index->nTime));
        finality.pushKV("unfinalized_blocks", std::max(0, tip->nHeight - finalized_index->nHeight));
    }
    result.pushKV("finality", finality);

    UniValue voting(UniValue::VOBJ);
    const pos::Checkpoint* target = state.LatestCheckpoint();
    const pos::StakeSnapshot* voting_snapshot = target != nullptr &&
        target->epoch != pos::FINAL_POW_CHECKPOINT_EPOCH
        ? state.FindSnapshot(pos::GetRequiredSnapshotEpoch(target->epoch, params.nPoSSnapshotDelayEpochs))
        : nullptr;
    voting.pushKV("available", voting_snapshot != nullptr);
    if (voting_snapshot != nullptr) {
        voting.pushKV("target", PoSCheckpointToJSON(target));
        voting.pushKV("snapshot_epoch", PoSEpochToJSON(voting_snapshot->source_epoch));
        voting.pushKV("eligible_amount", ValueFromAmount(voting_snapshot->total_value));
        const CAmount required = (voting_snapshot->total_value / 3) * 2 +
            ((voting_snapshot->total_value % 3) * 2 + 2) / 3;
        voting.pushKV("required_amount", ValueFromAmount(required));
        std::map<std::pair<uint64_t, uint256>, PoSAmountStats> links;
        for (const auto& item : state.LatestVotes()) {
            const pos::CheckpointVote& vote = item.second;
            if (vote.target_epoch != target->epoch || vote.target_checkpoint_root != target->root ||
                vote.snapshot_epoch != voting_snapshot->source_epoch) continue;
            const pos::Checkpoint* source = state.FindJustified(vote.source_epoch);
            if (source == nullptr || source->root != vote.source_checkpoint_root) continue;
            const CAmount weight = state.GetVoteWeight(vote);
            if (weight > 0) links[{vote.source_epoch, vote.source_checkpoint_root}].Add(weight);
        }
        UniValue link_info(UniValue::VARR);
        CAmount best_link_weight = 0;
        for (const auto& item : links) {
            UniValue link = item.second.ToJSON();
            link.pushKV("source", PoSCheckpointToJSON(state.FindJustified(item.first.first)));
            link.pushKV("participation_percent", voting_snapshot->total_value > 0
                ? 100.0 * item.second.amount / voting_snapshot->total_value : 0.0);
            link.pushKV("quorum_reached", required > 0 && item.second.amount >= required);
            link_info.push_back(link);
            best_link_weight = std::max(best_link_weight, item.second.amount);
        }
        voting.pushKV("links", link_info);
        voting.pushKV("best_link_amount", ValueFromAmount(best_link_weight));
        voting.pushKV("best_link_participation_percent", voting_snapshot->total_value > 0
            ? 100.0 * best_link_weight / voting_snapshot->total_value : 0.0);
        voting.pushKV("quorum_reached", required > 0 && best_link_weight >= required);
        voting.pushKV("target_justified", state.FindJustified(target->epoch) != nullptr);
    }
    result.pushKV("voting", voting);

    UniValue production(UniValue::VOBJ);
    const CBlockIndex* final_pow = params.nPoSActivationHeight > 0 &&
        tip->nHeight >= params.nPoSActivationHeight
        ? tip->GetAncestor(params.nPoSActivationHeight - 1) : nullptr;
    pos::SlotInfo tip_slot;
    const bool has_slot = final_pow != nullptr &&
        pos::GetSlotInfo(final_pow->nTime, tip->nTime, params, tip_slot);
    production.pushKV("available", has_slot);
    if (has_slot) {
        uint64_t epoch_blocks = 0;
        for (const CBlockIndex* index = tip; index != nullptr && pos::IsPoSHeader(index->nVersion, index->nBits);
             index = index->pprev) {
            pos::SlotInfo slot;
            if (!pos::GetSlotInfo(final_pow->nTime, index->nTime, params, slot) ||
                slot.epoch != tip_slot.epoch) break;
            ++epoch_blocks;
        }
        production.pushKV("tip_epoch", tip_slot.epoch);
        production.pushKV("tip_slot_in_epoch", static_cast<uint64_t>(tip_slot.slot_in_epoch));
        production.pushKV("tip_global_slot", tip_slot.global_slot);
        production.pushKV("tip_epoch_blocks", epoch_blocks);
    }
    result.pushKV("production", production);
    return result;
}

static void AddPoSNetworkHealth(UniValue& result, const CBlockIndex* tip,
                                const Consensus::Params& params, int64_t now)
{
    const UniValue& production = result["production"];
    const ChainObservationStats observations = GetChainObservationStats();
    UniValue monitoring(UniValue::VOBJ);
    monitoring.pushKV("local_only", true);
    monitoring.pushKV("process_start_time", GetStartupTime());
    monitoring.pushKV("counters_reset_time", observations.reset_time > 0 ? observations.reset_time : GetStartupTime());
    monitoring.pushKV("disconnected_blocks", observations.disconnected_blocks);
    monitoring.pushKV("replacement_events", observations.replacement_events);
    monitoring.pushKV("replacements_during_sync", observations.replacements_during_sync);
    monitoring.pushKV("max_replacement_depth", observations.max_replacement_depth);
    if (observations.replacement_events > 0) {
        UniValue last(UniValue::VOBJ);
        last.pushKV("time", observations.last_replacement_time);
        last.pushKV("depth", observations.last_replacement_depth);
        last.pushKV("old_tip", observations.last_old_tip.GetHex());
        last.pushKV("new_tip", observations.last_new_tip.GetHex());
        last.pushKV("fork", observations.last_fork.GetHex());
        monitoring.pushKV("last_replacement", last);
    }
    result.pushKV("monitoring", monitoring);
    UniValue flags(UniValue::VARR), thresholds(UniValue::VOBJ), health(UniValue::VOBJ);
    const int64_t stale_seconds = static_cast<int64_t>(params.nPoSSlotSeconds) * 6;
    thresholds.pushKV("stale_tip_seconds", stale_seconds);
    thresholds.pushKV("finality_lag_epochs", 3);
    thresholds.pushKV("participation_grace_slots", static_cast<uint64_t>(params.nPoSEpochSlots / 2));
    const bool syncing = result["initial_block_download"].get_bool();
    if (syncing) {
        flags.push_back("initial_sync");
    } else {
        // The last PoW tip can itself go stale while waiting for the first PoS block.
        const bool next_pos = params.IsPoSActive(tip->nHeight + 1);
        if (next_pos && now - tip->nTime > stale_seconds) flags.push_back("stale_tip");
        const UniValue& snapshot = result["eligible_snapshot"];
        if (!snapshot["available"].get_bool()) {
            if (next_pos) flags.push_back("missing_snapshot");
        } else if (snapshot["bonds"].get_int64() == 0) {
            // The initial snapshot is known before activation. Warn as soon as it is empty.
            flags.push_back("empty_snapshot");
        }
        // Before the snapshot exists there may still be time to bond, so warn early. A later
        // snapshot can also list bonds that have since been withdrawn. An empty one has its own flag.
        const UniValue& readiness = result["activation_readiness"];
        if (!readiness.isNull()) {
            if (readiness["projected_stake"]["count"].get_int64() == 0) {
                if (!snapshot["available"].get_bool() || snapshot["bonds"].get_int64() > 0) flags.push_back("no_projected_stake");
            } else if (readiness["low_stake"].get_bool()) {
                flags.push_back("low_projected_stake");
            }
        }
        if (!production["clock_behind_tip"].isNull() && production["clock_behind_tip"].get_bool()) flags.push_back("clock_behind_tip");
        const UniValue& lag = result["finality"]["wallclock_lag_epochs"];
        if (!lag.isNull() && lag.get_int64() > 3) flags.push_back("finality_delayed");
        const UniValue& voting = result["voting"];
        if (voting["available"].get_bool() && !voting["target_justified"].get_bool() &&
            !voting["quorum_reached"].get_bool() && !production["clock_epoch"].isNull() &&
            production["clock_epoch"].get_int64() == voting["target"]["epoch"].get_int64() &&
            production["clock_slot_in_epoch"].get_int64() >= params.nPoSEpochSlots / 2) {
            flags.push_back("low_checkpoint_participation");
        }
        const UniValue& index = result["utxo_index"];
        if (index["enabled"].get_bool() && !index["available"].get_bool()) flags.push_back("utxo_index_unavailable");
    }
    health.pushKV("scope", "local_observer");
    health.pushKV("status", syncing ? "syncing" : (flags.empty() ? "ok" : "warning"));
    health.pushKV("flags", flags);
    health.pushKV("thresholds", thresholds);
    result.pushKV("health", health);
}

static UniValue getposnetworkstats(const JSONRPCRequest& request)
{
    if (request.fHelp || !request.params.empty()) {
        throw std::runtime_error(
            "getposnetworkstats\n"
            "Returns wallet-independent, confirmed PoS network statistics for collectors.\n"
            "Bond lifecycle groups are disjoint counts and XVG amounts. Unbonding UTXO totals and mempool transactions are not included.\n"
            "Voting reports latest stored support for individual source/target checkpoint links, not online stake.\n"
            "Production separates the chain-tip epoch from the wall-clock epoch; missed slots exclude the open slot.\n"
            "Before activation, activation_readiness reports the last useful bonding height, blocks remaining and stake that will be mature in time.\n"
            "Health flags include no_projected_stake while no bond will be mature at activation, low_projected_stake below -poslowstakewarning, empty_snapshot as soon as the stake snapshot is empty and stale_tip while waiting for the first or subsequent PoS blocks.\n"
            "Results include network, height, bestblockhash, state_block_hash, rules, bonds, eligible_snapshot, voting, finality and production.\n"
            "Chain-derived aggregates are cached for one tip. Collectors must store history and roll back unfinalized reorganizations.\n"
            + HelpExampleCli("getposnetworkstats", "")
            + HelpExampleRpc("getposnetworkstats", ""));
    }
    LOCK(cs_main);
    const CBlockIndex* tip = chainActive.Tip();
    if (tip == nullptr) throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD, "Block chain is not initialized");
    const pos::State& state = GetPoSStateView();
    if (state.BestBlock() != tip->GetBlockHash()) {
        throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD, "PoS state is not synchronized with the chain tip");
    }
    const Consensus::Params& params = Params().GetConsensus();
    // Guarded by cs_main. Retain one small summary, never per-tip state copies.
    static uint256 cached_tip;
    static UniValue cached;
    if (cached.isNull() || cached_tip != tip->GetBlockHash()) {
        cached = BuildPoSNetworkStats(tip, state, params);
        cached_tip = tip->GetBlockHash();
    }
    UniValue result = cached;
    const int64_t now = GetAdjustedTime();
    result.pushKV("observed_time", GetTime());
    result.pushKV("adjusted_time", now);
    result.pushKV("local_time_offset", GetTimeOffset());
    result.pushKV("initial_block_download", IsInitialBlockDownload());
    result.pushKV("best_block_age", std::max<int64_t>(0, now - tip->nTime));
    UniValue production = result["production"];
    const CBlockIndex* final_pow = params.nPoSActivationHeight > 0 &&
        tip->nHeight >= params.nPoSActivationHeight
        ? tip->GetAncestor(params.nPoSActivationHeight - 1) : nullptr;
    pos::SlotInfo clock;
    const int64_t aligned_time = params.nPoSSlotSeconds > 0 && now >= 0
        ? now - now % params.nPoSSlotSeconds : -1;
    if (production["available"].get_bool() && final_pow != nullptr && aligned_time >= 0 &&
        aligned_time <= std::numeric_limits<uint32_t>::max() &&
        pos::GetSlotInfo(final_pow->nTime, static_cast<uint32_t>(aligned_time), params, clock)) {
        production.pushKV("clock_epoch", clock.epoch);
        production.pushKV("clock_slot_in_epoch", static_cast<uint64_t>(clock.slot_in_epoch));
        production.pushKV("clock_global_slot", clock.global_slot);
        production.pushKV("seconds_until_next_slot", params.nPoSSlotSeconds - now % params.nPoSSlotSeconds);
        const uint64_t tip_slot = production["tip_global_slot"].get_int64();
        const bool behind = clock.global_slot < tip_slot;
        production.pushKV("clock_behind_tip", behind);
        production.pushKV("tip_slot_lag", behind ? uint64_t{0} : clock.global_slot - tip_slot);
        if (!behind) {
            const uint64_t blocks = clock.epoch == state.LastPoSEpoch()
                ? production["tip_epoch_blocks"].get_int64() : 0;
            const uint64_t completed_blocks = blocks - (blocks > 0 && clock.global_slot == tip_slot ? 1 : 0);
            production.pushKV("clock_epoch_blocks", blocks);
            production.pushKV("completed_slots", static_cast<uint64_t>(clock.slot_in_epoch));
            production.pushKV("missed_slots", static_cast<uint64_t>(clock.slot_in_epoch) - completed_blocks);
            production.pushKV("occupied_percent", clock.slot_in_epoch > 0
                ? UniValue(100.0 * completed_blocks / clock.slot_in_epoch) : UniValue());
        }
        UniValue finality = result["finality"];
        const pos::Checkpoint& finalized = state.Finalized();
        finality.pushKV("wallclock_lag_epochs", finalized.epoch == pos::FINAL_POW_CHECKPOINT_EPOCH
            ? clock.epoch + 1 : (clock.epoch > finalized.epoch ? clock.epoch - finalized.epoch : 0));
        result.pushKV("finality", finality);
    }
    result.pushKV("production", production);
    UniValue index(UniValue::VOBJ);
    if (g_posutxoindex) {
        index = g_posutxoindex->GetInfo(tip->nHeight, tip->GetBlockHash());
    } else {
        index.pushKV("enabled", false);
        index.pushKV("available", false);
        index.pushKV("status", "disabled");
    }
    if (index["available"].get_bool()) {
        UniValue bonds = result["bonds"];
        bonds.pushKV("unbonding_totals_available", true);
        bonds.pushKV("unbonding_locked", index["balances"]["unbonding_locked"]);
        bonds.pushKV("unbonding_unlocked", index["balances"]["unbonding_unlocked"]);
        result.pushKV("bonds", bonds);
    }
    result.pushKV("utxo_index", index);
    AddPoSNetworkHealth(result, tip, params, now);
    return result;
}

static UniValue getposutxostats(const JSONRPCRequest& request)
{
    if (request.fHelp || !request.params.empty()) {
        throw std::runtime_error(
            "getposutxostats\n"
            "Returns exact wallet-independent UTXO balance aggregates when -posutxoindex=1.\n"
            "The optional index is disabled by default. It stores totals and withdrawal-height buckets, not individual UTXOs.\n"
            "A matching checkpoint is reused at startup; missing/stale checkpoints are rebuilt from existing chainstate.\n"
            "Balances are disjoint UTXO categories, not necessarily spendable balances; mempool is excluded.\n"
            + HelpExampleCli("getposutxostats", "")
            + HelpExampleRpc("getposutxostats", ""));
    }
    LOCK(cs_main);
    if (!g_posutxoindex) {
        UniValue result(UniValue::VOBJ);
        result.pushKV("enabled", false);
        result.pushKV("available", false);
        result.pushKV("status", "disabled");
        return result;
    }
    const CBlockIndex* tip = chainActive.Tip();
    if (tip == nullptr) throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD, "Block chain is not initialized");
    UniValue result = g_posutxoindex->GetInfo(tip->nHeight, tip->GetBlockHash());
    result.pushKV("network", Params().NetworkIDString());
    result.pushKV("observed_time", GetTime());
    result.pushKV("mempool_included", false);
    return result;
}

static UniValue getposbonds(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 2) {
        throw std::runtime_error(
            "getposbonds ( count cursor )\n"
            "Returns a wallet-independent page of active bonds, ordered by outpoint.\n"
            "count defaults to 100 and must be between 1 and 1000.\n"
            "Pass the returned next_cursor object unchanged for the next page.\n"
            "A cursor is bound to bestblockhash; restart pagination if the tip changes.\n"
            + HelpExampleCli("getposbonds", "100")
            + HelpExampleRpc("getposbonds", "100"));
    }
    RPCTypeCheck(request.params, {UniValue::VNUM, UniValue::VOBJ}, true);
    const int64_t count = request.params[0].isNull() ? 100 : request.params[0].get_int64();
    if (count < 1 || count > 1000) throw JSONRPCError(RPC_INVALID_PARAMETER, "count must be between 1 and 1000");
    LOCK(cs_main);
    const CBlockIndex* tip = chainActive.Tip();
    if (tip == nullptr) throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD, "Block chain is not initialized");
    const pos::State& state = GetPoSStateView();
    const auto& bonds = state.Bonds();
    auto entry = bonds.begin();
    if (!request.params[1].isNull()) {
        const UniValue& cursor = request.params[1];
        RPCTypeCheckObj(cursor, {{"bestblockhash", UniValue::VSTR}, {"txid", UniValue::VSTR}, {"vout", UniValue::VNUM}}, false, true);
        if (ParseHashV(cursor["bestblockhash"], "bestblockhash") != tip->GetBlockHash()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Chain tip changed; restart pagination");
        }
        const int64_t vout = cursor["vout"].get_int64();
        if (vout < 0 || vout > std::numeric_limits<uint32_t>::max()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "cursor vout is out of range");
        }
        entry = bonds.upper_bound(COutPoint(ParseHashV(cursor["txid"], "txid"), static_cast<uint32_t>(vout)));
    }
    const Consensus::Params& params = Params().GetConsensus();
    uint64_t epoch = 0;
    const pos::StakeSnapshot* snapshot = GetReportingSnapshot(state, params, epoch);
    UniValue page(UniValue::VARR), cursor;
    for (int64_t i = 0; i < count && entry != bonds.end(); ++i) {
        const auto current = entry++;
        page.push_back(BondToJSON(current->first, current->second, state, params, tip->nHeight, snapshot, epoch, true));
        if (entry != bonds.end()) {
            cursor.setObject();
            cursor.pushKV("bestblockhash", tip->GetBlockHash().GetHex());
            cursor.pushKV("txid", current->first.hash.GetHex());
            cursor.pushKV("vout", static_cast<uint64_t>(current->first.n));
        } else {
            cursor = UniValue();
        }
    }
    UniValue result(UniValue::VOBJ);
    result.pushKV("height", tip->nHeight);
    result.pushKV("bestblockhash", tip->GetBlockHash().GetHex());
    result.pushKV("total", static_cast<uint64_t>(bonds.size()));
    result.pushKV("bonds", page);
    result.pushKV("next_cursor", cursor);
    return result;
}

static UniValue getpospoolinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || !request.params.empty()) {
        throw std::runtime_error(
            "getpospoolinfo\n"
            "Returns node-local pending PoS vote and evidence pool usage and limits.\n"
            "Byte counts are serialized payload bytes, not total process memory.\n"
            "Each pool is sampled atomically; this is not network-wide participation.\n"
            + HelpExampleCli("getpospoolinfo", "")
            + HelpExampleRpc("getpospoolinfo", ""));
    }
    auto pool_json = [](const pos::PoolStats& stats, size_t entries, size_t bytes) {
        UniValue pool(UniValue::VOBJ);
        pool.pushKV("entries", static_cast<uint64_t>(stats.entries));
        pool.pushKV("serialized_bytes", static_cast<uint64_t>(stats.serialized_bytes));
        pool.pushKV("max_entries", static_cast<uint64_t>(entries));
        pool.pushKV("max_serialized_bytes", static_cast<uint64_t>(bytes));
        pool.pushKV("byte_utilization_percent", bytes > 0 ? 100.0 * stats.serialized_bytes / bytes : 0.0);
        return pool;
    };
    UniValue result(UniValue::VOBJ);
    result.pushKV("local_only", true);
    result.pushKV("observed_time", GetTime());
    result.pushKV("votes", pool_json(pos::GetVotePool().GetStats(), pos::MAX_VOTE_POOL_ENTRIES, pos::MAX_VOTE_POOL_BYTES));
    result.pushKV("vote_evidence", pool_json(pos::GetVoteEvidencePool().GetStats(), pos::MAX_VOTE_EVIDENCE_POOL_ENTRIES, pos::MAX_VOTE_EVIDENCE_POOL_BYTES));
    result.pushKV("block_evidence", pool_json(pos::GetBlockEvidencePool().GetStats(), pos::MAX_BLOCK_EVIDENCE_POOL_ENTRIES, pos::MAX_BLOCK_EVIDENCE_POOL_BYTES));
    UniValue authorizations(UniValue::VOBJ);
    authorizations.pushKV("entries", static_cast<uint64_t>(pos::GetBlockAuthorizationPool().Size()));
    authorizations.pushKV("max_entries", static_cast<uint64_t>(pos::MAX_BLOCK_AUTHORIZATION_POOL_ENTRIES));
    result.pushKV("block_authorizations", authorizations);
    return result;
}

static UniValue getbondinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 2) {
        throw std::runtime_error(
            "getbondinfo \"txid\" vout\n"
            "Returns the public proof-of-stake consensus record for a bond.\n"
            "\nArguments:\n"
            "1. \"txid\"  (string, required) bond transaction id\n"
            "2. vout      (numeric, required) bond output index\n"
            "\nExamples:\n"
            + HelpExampleCli("getbondinfo", "\"txid\" 0")
            + HelpExampleRpc("getbondinfo", "\"txid\", 0"));
    }
    const uint256 txid = ParseHashV(request.params[0], "txid");
    const int output_index = request.params[1].get_int();
    if (output_index < 0) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "vout must be non-negative");
    }

    LOCK(cs_main);
    const CBlockIndex* tip = chainActive.Tip();
    if (tip == nullptr) {
        throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD,
                           "Block chain is not initialized");
    }
    const COutPoint outpoint(txid, static_cast<uint32_t>(output_index));
    const Consensus::Params& params = Params().GetConsensus();
    const pos::State& state = GetPoSStateView();
    const pos::BondRecord* bond = state.FindBond(outpoint);
    const bool active = bond != nullptr;
    if (bond == nullptr) bond = state.FindHistoricalBond(outpoint);
    if (bond == nullptr) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY,
                           "Bond record not found");
    }
    uint64_t eligibility_epoch = 0;
    const pos::StakeSnapshot* eligible_snapshot = GetReportingSnapshot(
        state, params, eligibility_epoch);
    return BondToJSON(outpoint, *bond, state, params, tip->nHeight,
                      eligible_snapshot, eligibility_epoch, active);
}

/** Comparison function for sorting the getchaintips heads.  */
struct CompareBlocksByHeight
{
    bool operator()(const CBlockIndex* a, const CBlockIndex* b) const
    {
        /* Make sure that unequal blocks with the same height do not compare
           equal. Use the pointers themselves to make a distinction. */

        if (a->nHeight != b->nHeight)
          return (a->nHeight > b->nHeight);

        return a < b;
    }
};

static UniValue getchaintips(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getchaintips\n"
            "Return information about all known tips in the block tree,"
            " including the main chain as well as orphaned branches.\n"
            "\nResult:\n"
            "[\n"
            "  {\n"
            "    \"height\": xxxx,         (numeric) height of the chain tip\n"
            "    \"hash\": \"xxxx\",         (string) block hash of the tip\n"
            "    \"branchlen\": 0          (numeric) zero for main chain\n"
            "    \"status\": \"active\"      (string) \"active\" for the main chain\n"
            "  },\n"
            "  {\n"
            "    \"height\": xxxx,\n"
            "    \"hash\": \"xxxx\",\n"
            "    \"branchlen\": 1          (numeric) length of branch connecting the tip to the main chain\n"
            "    \"status\": \"xxxx\"        (string) status of the chain (active, valid-fork, valid-headers, headers-only, invalid)\n"
            "  }\n"
            "]\n"
            "Possible values for status:\n"
            "1.  \"invalid\"               This branch contains at least one invalid block\n"
            "2.  \"headers-only\"          Not all blocks for this branch are available, but the headers are valid\n"
            "3.  \"valid-headers\"         All blocks are available for this branch, but they were never fully validated\n"
            "4.  \"valid-fork\"            This branch is not part of the active chain, but is fully validated\n"
            "5.  \"active\"                This is the tip of the active main chain, which is certainly valid\n"
            "\nExamples:\n"
            + HelpExampleCli("getchaintips", "")
            + HelpExampleRpc("getchaintips", "")
        );

    LOCK(cs_main);

    /*
     * Idea:  the set of chain tips is chainActive.tip, plus orphan blocks which do not have another orphan building off of them.
     * Algorithm:
     *  - Make one pass through mapBlockIndex, picking out the orphan blocks, and also storing a set of the orphan block's pprev pointers.
     *  - Iterate through the orphan blocks. If the block isn't pointed to by another orphan, it is a chain tip.
     *  - add chainActive.Tip()
     */
    std::set<const CBlockIndex*, CompareBlocksByHeight> setTips;
    std::set<const CBlockIndex*> setOrphans;
    std::set<const CBlockIndex*> setPrevs;

    for (const std::pair<const uint256, CBlockIndex*>& item : mapBlockIndex)
    {
        if (!chainActive.Contains(item.second)) {
            setOrphans.insert(item.second);
            setPrevs.insert(item.second->pprev);
        }
    }

    for (std::set<const CBlockIndex*>::iterator it = setOrphans.begin(); it != setOrphans.end(); ++it)
    {
        if (setPrevs.erase(*it) == 0) {
            setTips.insert(*it);
        }
    }

    // Always report the currently active tip.
    setTips.insert(chainActive.Tip());

    /* Construct the output array.  */
    UniValue res(UniValue::VARR);
    for (const CBlockIndex* block : setTips)
    {
        UniValue obj(UniValue::VOBJ);
        obj.pushKV("height", block->nHeight);
        obj.pushKV("hash", block->phashBlock->GetHex());

        const int branchLen = block->nHeight - chainActive.FindFork(block)->nHeight;
        obj.pushKV("branchlen", branchLen);

        std::string status;
        if (chainActive.Contains(block)) {
            // This block is part of the currently active chain.
            status = "active";
        } else if (block->nStatus & BLOCK_FAILED_MASK) {
            // This block or one of its ancestors is invalid.
            status = "invalid";
        } else if (block->nChainTx == 0) {
            // This block cannot be connected because full block data for it or one of its parents is missing.
            status = "headers-only";
        } else if (block->IsValid(BLOCK_VALID_SCRIPTS)) {
            // This block is fully validated, but no longer part of the active chain. It was probably the active block once, but was reorganized.
            status = "valid-fork";
        } else if (block->IsValid(BLOCK_VALID_TREE)) {
            // The headers for this block are valid, but it has not been validated. It was probably never part of the most-work chain.
            status = "valid-headers";
        } else {
            // No clue.
            status = "unknown";
        }
        obj.pushKV("status", status);

        res.push_back(obj);
    }

    return res;
}

UniValue mempoolInfoToJSON()
{
    LOCK(mempool.cs);
    UniValue ret(UniValue::VOBJ);
    ret.pushKV("size", (int64_t) mempool.size());
    ret.pushKV("bytes", (int64_t) mempool.GetTotalTxSize());
    ret.pushKV("usage", (int64_t) mempool.DynamicMemoryUsage());
    size_t maxmempool = gArgs.GetArg("-maxmempool", DEFAULT_MAX_MEMPOOL_SIZE) * 1000000;
    ret.pushKV("maxmempool", (int64_t) maxmempool);
    ret.pushKV("mempoolminfee", ValueFromAmount(std::max(mempool.GetMinFee(maxmempool), ::minRelayTxFee).GetFeePerK()));
    ret.pushKV("minrelaytxfee", ValueFromAmount(::minRelayTxFee.GetFeePerK()));
    UniValue staking(UniValue::VOBJ);
    staking.pushKV("local_only", true);
    staking.pushKV("gross_outputs", true);
    staking.pushKV("sequence", static_cast<uint64_t>(mempool.GetTransactionsUpdated()));
    for (bool unbond : {false, true}) {
        const MempoolStakeStats stats = mempool.GetStakeStats(unbond);
        UniValue category(UniValue::VOBJ);
        category.pushKV("transactions", stats.transactions);
        category.pushKV("outputs", stats.outputs);
        const bool overflow = stats.amount > arith_uint256(static_cast<uint64_t>(std::numeric_limits<CAmount>::max()));
        category.pushKV("amount", overflow ? UniValue() : ValueFromAmount(static_cast<CAmount>(stats.amount.GetLow64())));
        category.pushKV("amount_overflow", overflow);
        category.pushKV("oldest_time", stats.transactions > 0 ? UniValue(stats.oldest_time) : UniValue());
        category.pushKV("oldest_age", stats.transactions > 0
            ? UniValue(std::max<int64_t>(0, GetTime() - stats.oldest_time)) : UniValue());
        staking.pushKV(unbond ? "unbondings" : "bonds", category);
    }
    ret.pushKV("staking", staking);

    return ret;
}

static UniValue getmempoolinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getmempoolinfo\n"
            "\nReturns details on the active state of the TX memory pool.\n"
            "\nResult:\n"
            "{\n"
            "  \"size\": xxxxx,               (numeric) Current tx count\n"
            "  \"bytes\": xxxxx,              (numeric) Sum of all virtual transaction sizes as defined in BIP 141. Differs from actual serialized size because witness data is discounted\n"
            "  \"usage\": xxxxx,              (numeric) Total memory usage for the mempool\n"
            "  \"maxmempool\": xxxxx,         (numeric) Maximum memory usage for the mempool\n"
            "  \"mempoolminfee\": xxxxx       (numeric) Minimum fee rate in " + CURRENCY_UNIT + "/kB for tx to be accepted. Is the maximum of minrelaytxfee and minimum mempool fee\n"
            "  \"minrelaytxfee\": xxxxx       (numeric) Current minimum relay fee for transactions\n"
            "  \"staking\": {},              (object) Node-local pending bond/unbond gross output counts, XVG amounts and oldest admission times\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("getmempoolinfo", "")
            + HelpExampleRpc("getmempoolinfo", "")
        );

    return mempoolInfoToJSON();
}

static UniValue preciousblock(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "preciousblock \"blockhash\"\n"
            "\nTreats a block as if it were received before others with the same work.\n"
            "\nA later preciousblock call can override the effect of an earlier one.\n"
            "\nThe effects of preciousblock are not retained across restarts.\n"
            "\nArguments:\n"
            "1. \"blockhash\"   (string, required) the hash of the block to mark as precious\n"
            "\nResult:\n"
            "\nExamples:\n"
            + HelpExampleCli("preciousblock", "\"blockhash\"")
            + HelpExampleRpc("preciousblock", "\"blockhash\"")
        );

    std::string strHash = request.params[0].get_str();
    uint256 hash(uint256S(strHash));
    CBlockIndex* pblockindex;

    {
        LOCK(cs_main);
        pblockindex = LookupBlockIndex(hash);
        if (!pblockindex) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");
        }
    }

    CValidationState state;
    PreciousBlock(state, Params(), pblockindex);

    if (!state.IsValid()) {
        throw JSONRPCError(RPC_DATABASE_ERROR, FormatStateMessage(state));
    }

    return NullUniValue;
}

static UniValue invalidateblock(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "invalidateblock \"blockhash\"\n"
            "\nPermanently marks a block as invalid, as if it violated a consensus rule.\n"
            "\nArguments:\n"
            "1. \"blockhash\"   (string, required) the hash of the block to mark as invalid\n"
            "\nResult:\n"
            "\nExamples:\n"
            + HelpExampleCli("invalidateblock", "\"blockhash\"")
            + HelpExampleRpc("invalidateblock", "\"blockhash\"")
        );

    std::string strHash = request.params[0].get_str();
    uint256 hash(uint256S(strHash));
    CValidationState state;

    {
        LOCK(cs_main);
        CBlockIndex* pblockindex = LookupBlockIndex(hash);
        if (!pblockindex) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");
        }

        InvalidateBlock(state, Params(), pblockindex);
    }

    if (state.IsValid()) {
        ActivateBestChain(state, Params());
    }

    if (!state.IsValid()) {
        throw JSONRPCError(RPC_DATABASE_ERROR, FormatStateMessage(state));
    }

    return NullUniValue;
}

static UniValue reconsiderblock(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "reconsiderblock \"blockhash\"\n"
            "\nRemoves invalidity status of a block and its descendants, reconsider them for activation.\n"
            "This can be used to undo the effects of invalidateblock.\n"
            "Stored PoS blocks are fully revalidated before becoming fork-choice candidates again.\n"
            "\nArguments:\n"
            "1. \"blockhash\"   (string, required) the hash of the block to reconsider\n"
            "\nResult:\n"
            "\nExamples:\n"
            + HelpExampleCli("reconsiderblock", "\"blockhash\"")
            + HelpExampleRpc("reconsiderblock", "\"blockhash\"")
        );

    std::string strHash = request.params[0].get_str();
    uint256 hash(uint256S(strHash));

    {
        LOCK(cs_main);
        CBlockIndex* pblockindex = LookupBlockIndex(hash);
        if (!pblockindex) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");
        }

        ResetBlockFailureFlags(pblockindex);
    }

    CValidationState state;
    ActivateBestChain(state, Params());

    if (!state.IsValid()) {
        throw JSONRPCError(RPC_DATABASE_ERROR, FormatStateMessage(state));
    }

    return NullUniValue;
}

static UniValue getchaintxstats(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 2)
        throw std::runtime_error(
            "getchaintxstats ( nblocks blockhash )\n"
            "\nCompute statistics about the total number and rate of transactions in the chain.\n"
            "\nArguments:\n"
            "1. nblocks      (numeric, optional) Size of the window in number of blocks (default: one month).\n"
            "2. \"blockhash\"  (string, optional) The hash of the block that ends the window.\n"
            "\nResult:\n"
            "{\n"
            "  \"time\": xxxxx,                         (numeric) The timestamp for the final block in the window in UNIX format.\n"
            "  \"txcount\": xxxxx,                      (numeric) The total number of transactions in the chain up to that point.\n"
            "  \"window_final_block_hash\": \"...\",      (string) The hash of the final block in the window.\n"
            "  \"window_block_count\": xxxxx,           (numeric) Size of the window in number of blocks.\n"
            "  \"window_tx_count\": xxxxx,              (numeric) The number of transactions in the window. Only returned if \"window_block_count\" is > 0.\n"
            "  \"window_interval\": xxxxx,              (numeric) The elapsed time in the window in seconds. Only returned if \"window_block_count\" is > 0.\n"
            "  \"txrate\": x.xx,                        (numeric) The average rate of transactions per second in the window. Only returned if \"window_interval\" is > 0.\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("getchaintxstats", "")
            + HelpExampleRpc("getchaintxstats", "2016")
        );

    const CBlockIndex* pindex;
    int blockcount = 30 * 24 * 60 * 60 / Params().GetConsensus().nPowTargetSpacing; // By default: 1 month

    if (request.params[1].isNull()) {
        LOCK(cs_main);
        pindex = chainActive.Tip();
    } else {
        uint256 hash = uint256S(request.params[1].get_str());
        LOCK(cs_main);
        pindex = LookupBlockIndex(hash);
        if (!pindex) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");
        }
        if (!chainActive.Contains(pindex)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Block is not in main chain");
        }
    }

    assert(pindex != nullptr);

    if (request.params[0].isNull()) {
        blockcount = std::max(0, std::min(blockcount, pindex->nHeight - 1));
    } else {
        blockcount = request.params[0].get_int();

        if (blockcount < 0 || (blockcount > 0 && blockcount >= pindex->nHeight)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid block count: should be between 0 and the block's height - 1");
        }
    }

    const CBlockIndex* pindexPast = pindex->GetAncestor(pindex->nHeight - blockcount);
    int nTimeDiff = pindex->GetMedianTimePast() - pindexPast->GetMedianTimePast();
    int nTxDiff = pindex->nChainTx - pindexPast->nChainTx;

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("time", (int64_t)pindex->nTime);
    ret.pushKV("txcount", (int64_t)pindex->nChainTx);
    ret.pushKV("window_final_block_hash", pindex->GetBlockHash().GetHex());
    ret.pushKV("window_block_count", blockcount);
    if (blockcount > 0) {
        ret.pushKV("window_tx_count", nTxDiff);
        ret.pushKV("window_interval", nTimeDiff);
        if (nTimeDiff > 0) {
            ret.pushKV("txrate", ((double)nTxDiff) / nTimeDiff);
        }
    }

    return ret;
}

template<typename T>
static T CalculateTruncatedMedian(std::vector<T>& scores)
{
    size_t size = scores.size();
    if (size == 0) {
        return 0;
    }

    std::sort(scores.begin(), scores.end());
    if (size % 2 == 0) {
        return (scores[size / 2 - 1] + scores[size / 2]) / 2;
    } else {
        return scores[size / 2];
    }
}

template<typename T>
static inline bool SetHasKeys(const std::set<T>& set) {return false;}
template<typename T, typename Tk, typename... Args>
static inline bool SetHasKeys(const std::set<T>& set, const Tk& key, const Args&... args)
{
    return (set.count(key) != 0) || SetHasKeys(set, args...);
}

// outpoint (needed for the utxo index) + nHeight + fCoinBase
static constexpr size_t PER_UTXO_OVERHEAD = sizeof(COutPoint) + sizeof(uint32_t) + sizeof(bool);

static UniValue getblockstats(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 4) {
        throw std::runtime_error(
            "getblockstats hash_or_height ( stats )\n"
            "\nCompute per block statistics for a given window. All amounts are in satoshis.\n"
            "It won't work for some heights with pruning.\n"
            "It won't work without -txindex for utxo_size_inc, *fee or *feerate stats.\n"
            "\nArguments:\n"
            "1. \"hash_or_height\"     (string or numeric, required) The block hash or height of the target block\n"
            "2. \"stats\"              (array,  optional) Values to plot, by default all values (see result below)\n"
            "    [\n"
            "      \"height\",         (string, optional) Selected statistic\n"
            "      \"time\",           (string, optional) Selected statistic\n"
            "      ,...\n"
            "    ]\n"
            "\nResult:\n"
            "{                           (json object)\n"
            "  \"avgfee\": xxxxx,          (numeric) Average fee in the block\n"
            "  \"avgfeerate\": xxxxx,      (numeric) Average feerate (in satoshis per virtual byte)\n"
            "  \"avgtxsize\": xxxxx,       (numeric) Average transaction size\n"
            "  \"blockhash\": xxxxx,       (string) The block hash (to check for potential reorgs)\n"
            "  \"height\": xxxxx,          (numeric) The height of the block\n"
            "  \"ins\": xxxxx,             (numeric) The number of inputs (excluding coinbase)\n"
            "  \"maxfee\": xxxxx,          (numeric) Maximum fee in the block\n"
            "  \"maxfeerate\": xxxxx,      (numeric) Maximum feerate (in satoshis per virtual byte)\n"
            "  \"maxtxsize\": xxxxx,       (numeric) Maximum transaction size\n"
            "  \"medianfee\": xxxxx,       (numeric) Truncated median fee in the block\n"
            "  \"medianfeerate\": xxxxx,   (numeric) Truncated median feerate (in satoshis per virtual byte)\n"
            "  \"mediantime\": xxxxx,      (numeric) The block median time past\n"
            "  \"mediantxsize\": xxxxx,    (numeric) Truncated median transaction size\n"
            "  \"minfee\": xxxxx,          (numeric) Minimum fee in the block\n"
            "  \"minfeerate\": xxxxx,      (numeric) Minimum feerate (in satoshis per virtual byte)\n"
            "  \"mintxsize\": xxxxx,       (numeric) Minimum transaction size\n"
            "  \"outs\": xxxxx,            (numeric) The number of outputs\n"
            "  \"subsidy\": xxxxx,         (numeric) The block subsidy\n"
            "  \"swtotal_size\": xxxxx,    (numeric) Total size of all segwit transactions\n"
            "  \"swtotal_weight\": xxxxx,  (numeric) Total weight of all segwit transactions divided by segwit scale factor (4)\n"
            "  \"swtxs\": xxxxx,           (numeric) The number of segwit transactions\n"
            "  \"time\": xxxxx,            (numeric) The block time\n"
            "  \"total_out\": xxxxx,       (numeric) Total amount in all outputs (excluding coinbase and thus reward [ie subsidy + totalfee])\n"
            "  \"total_size\": xxxxx,      (numeric) Total size of all non-coinbase transactions\n"
            "  \"total_weight\": xxxxx,    (numeric) Total weight of all non-coinbase transactions divided by segwit scale factor (4)\n"
            "  \"totalfee\": xxxxx,        (numeric) The fee total\n"
            "  \"txs\": xxxxx,             (numeric) The number of transactions (excluding coinbase)\n"
            "  \"utxo_increase\": xxxxx,   (numeric) The increase/decrease in the number of unspent outputs\n"
            "  \"utxo_size_inc\": xxxxx,   (numeric) The increase/decrease in size for the utxo index (not discounting op_return and similar)\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("getblockstats", "1000 '[\"minfeerate\",\"avgfeerate\"]'")
            + HelpExampleRpc("getblockstats", "1000 '[\"minfeerate\",\"avgfeerate\"]'")
        );
    }

    LOCK(cs_main);

    CBlockIndex* pindex;
    if (request.params[0].isNum()) {
        const int height = request.params[0].get_int();
        const int current_tip = chainActive.Height();
        if (height < 0) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Target block height %d is negative", height));
        }
        if (height > current_tip) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Target block height %d after current tip %d", height, current_tip));
        }

        pindex = chainActive[height];
    } else {
        const std::string strHash = request.params[0].get_str();
        const uint256 hash(uint256S(strHash));
        pindex = LookupBlockIndex(hash);
        if (!pindex) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");
        }
        if (!chainActive.Contains(pindex)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Block is not in chain %s", Params().NetworkIDString()));
        }
    }

    assert(pindex != nullptr);

    std::set<std::string> stats;
    if (!request.params[1].isNull()) {
        const UniValue stats_univalue = request.params[1].get_array();
        for (unsigned int i = 0; i < stats_univalue.size(); i++) {
            const std::string stat = stats_univalue[i].get_str();
            stats.insert(stat);
        }
    }

    const CBlock block = GetBlockChecked(pindex);

    const bool do_all = stats.size() == 0; // Calculate everything if nothing selected (default)
    const bool do_mediantxsize = do_all || stats.count("mediantxsize") != 0;
    const bool do_medianfee = do_all || stats.count("medianfee") != 0;
    const bool do_medianfeerate = do_all || stats.count("medianfeerate") != 0;
    const bool loop_inputs = do_all || do_medianfee || do_medianfeerate ||
        SetHasKeys(stats, "utxo_size_inc", "totalfee", "avgfee", "avgfeerate", "minfee", "maxfee", "minfeerate", "maxfeerate");
    const bool loop_outputs = do_all || loop_inputs || stats.count("total_out");
    const bool do_calculate_size = do_mediantxsize ||
        SetHasKeys(stats, "total_size", "avgtxsize", "mintxsize", "maxtxsize", "swtotal_size");
    const bool do_calculate_weight = do_all || SetHasKeys(stats, "total_weight", "avgfeerate", "swtotal_weight", "avgfeerate", "medianfeerate", "minfeerate", "maxfeerate");
    const bool do_calculate_sw = do_all || SetHasKeys(stats, "swtxs", "swtotal_size", "swtotal_weight");

    CAmount maxfee = 0;
    CAmount maxfeerate = 0;
    CAmount minfee = MAX_MONEY;
    CAmount minfeerate = MAX_MONEY;
    CAmount total_out = 0;
    CAmount totalfee = 0;
    int64_t inputs = 0;
    int64_t maxtxsize = 0;
    int64_t mintxsize = MAX_BLOCK_SERIALIZED_SIZE;
    int64_t outputs = 0;
    int64_t swtotal_size = 0;
    int64_t swtotal_weight = 0;
    int64_t swtxs = 0;
    int64_t total_size = 0;
    int64_t total_weight = 0;
    int64_t utxo_size_inc = 0;
    std::vector<CAmount> fee_array;
    std::vector<CAmount> feerate_array;
    std::vector<int64_t> txsize_array;

    for (const auto& tx : block.vtx) {
        outputs += tx->vout.size();

        CAmount tx_total_out = 0;
        if (loop_outputs) {
            for (const CTxOut& out : tx->vout) {
                tx_total_out += out.nValue;
                utxo_size_inc += GetSerializeSize(out, SER_NETWORK, PROTOCOL_VERSION) + PER_UTXO_OVERHEAD;
            }
        }

        if (tx->IsCoinBase()) {
            continue;
        }

        inputs += tx->vin.size(); // Don't count coinbase's fake input
        total_out += tx_total_out; // Don't count coinbase reward

        int64_t tx_size = 0;
        if (do_calculate_size) {

            tx_size = tx->GetTotalSize();
            if (do_mediantxsize) {
                txsize_array.push_back(tx_size);
            }
            maxtxsize = std::max(maxtxsize, tx_size);
            mintxsize = std::min(mintxsize, tx_size);
            total_size += tx_size;
        }

        int64_t weight = 0;
        if (do_calculate_weight) {
            weight = GetTransactionWeight(*tx);
            total_weight += weight;
        }

        if (do_calculate_sw && tx->HasWitness()) {
            ++swtxs;
            swtotal_size += tx_size;
            swtotal_weight += weight;
        }

        if (loop_inputs) {

            if (!g_txindex) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "One or more of the selected stats requires -txindex enabled");
            }
            CAmount tx_total_in = 0;
            for (const CTxIn& in : tx->vin) {
                CTransactionRef tx_in;
                uint256 hashBlock;
                if (!GetTransaction(in.prevout.hash, tx_in, Params().GetConsensus(), hashBlock, false)) {
                    throw JSONRPCError(RPC_INTERNAL_ERROR, std::string("Unexpected internal error (tx index seems corrupt)"));
                }

                CTxOut prevoutput = tx_in->vout[in.prevout.n];

                tx_total_in += prevoutput.nValue;
                utxo_size_inc -= GetSerializeSize(prevoutput, SER_NETWORK, PROTOCOL_VERSION) + PER_UTXO_OVERHEAD;
            }

            CAmount txfee = tx_total_in - tx_total_out;
            assert(MoneyRange(txfee));
            if (do_medianfee) {
                fee_array.push_back(txfee);
            }
            maxfee = std::max(maxfee, txfee);
            minfee = std::min(minfee, txfee);
            totalfee += txfee;

            // New feerate uses satoshis per virtual byte instead of per serialized byte
            CAmount feerate = weight ? (txfee * WITNESS_SCALE_FACTOR) / weight : 0;
            if (do_medianfeerate) {
                feerate_array.push_back(feerate);
            }
            maxfeerate = std::max(maxfeerate, feerate);
            minfeerate = std::min(minfeerate, feerate);
        }
    }

    UniValue ret_all(UniValue::VOBJ);
    ret_all.pushKV("avgfee", (block.vtx.size() > 1) ? totalfee / (block.vtx.size() - 1) : 0);
    ret_all.pushKV("avgfeerate", total_weight ? (totalfee * WITNESS_SCALE_FACTOR) / total_weight : 0); // Unit: sat/vbyte
    ret_all.pushKV("avgtxsize", (block.vtx.size() > 1) ? total_size / (block.vtx.size() - 1) : 0);
    ret_all.pushKV("blockhash", pindex->GetBlockHash().GetHex());
    ret_all.pushKV("height", (int64_t)pindex->nHeight);
    ret_all.pushKV("ins", inputs);
    ret_all.pushKV("maxfee", maxfee);
    ret_all.pushKV("maxfeerate", maxfeerate);
    ret_all.pushKV("maxtxsize", maxtxsize);
    ret_all.pushKV("medianfee", CalculateTruncatedMedian(fee_array));
    ret_all.pushKV("medianfeerate", CalculateTruncatedMedian(feerate_array));
    ret_all.pushKV("mediantime", pindex->GetMedianTimePast());
    ret_all.pushKV("mediantxsize", CalculateTruncatedMedian(txsize_array));
    ret_all.pushKV("minfee", (minfee == MAX_MONEY) ? 0 : minfee);
    ret_all.pushKV("minfeerate", (minfeerate == MAX_MONEY) ? 0 : minfeerate);
    ret_all.pushKV("mintxsize", mintxsize == MAX_BLOCK_SERIALIZED_SIZE ? 0 : mintxsize);
    ret_all.pushKV("outs", outputs);
    ret_all.pushKV("subsidy", GetBlockSubsidy(pindex->nHeight, Params().GetConsensus()));
    ret_all.pushKV("swtotal_size", swtotal_size);
    ret_all.pushKV("swtotal_weight", swtotal_weight);
    ret_all.pushKV("swtxs", swtxs);
    ret_all.pushKV("time", pindex->GetBlockTime());
    ret_all.pushKV("total_out", total_out);
    ret_all.pushKV("total_size", total_size);
    ret_all.pushKV("total_weight", total_weight);
    ret_all.pushKV("totalfee", totalfee);
    ret_all.pushKV("txs", (int64_t)block.vtx.size());
    ret_all.pushKV("utxo_increase", outputs - inputs);
    ret_all.pushKV("utxo_size_inc", utxo_size_inc);

    if (do_all) {
        return ret_all;
    }

    UniValue ret(UniValue::VOBJ);
    for (const std::string& stat : stats) {
        const UniValue& value = ret_all[stat];
        if (value.isNull()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid selected statistic %s", stat));
        }
        ret.pushKV(stat, value);
    }
    return ret;
}

static UniValue savemempool(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0) {
        throw std::runtime_error(
            "savemempool\n"
            "\nDumps the mempool to disk. It will fail until the previous dump is fully loaded.\n"
            "\nExamples:\n"
            + HelpExampleCli("savemempool", "")
            + HelpExampleRpc("savemempool", "")
        );
    }

    if (!g_is_mempool_loaded) {
        throw JSONRPCError(RPC_MISC_ERROR, "The mempool was not loaded yet");
    }

    if (!DumpMempool()) {
        throw JSONRPCError(RPC_MISC_ERROR, "Unable to dump mempool to disk");
    }

    return NullUniValue;
}

static const CRPCCommand commands[] =
{ //  category              name                      actor (function)         argNames
  //  --------------------- ------------------------  -----------------------  ----------
    { "blockchain",         "getblockchaininfo",      &getblockchaininfo,      {} },
    { "blockchain",         "getpqinfo",              &getpqinfo,              {} },
    { "blockchain",         "getposinfo",             &getposinfo,             {} },
    { "blockchain",         "getposnetworkstats",     &getposnetworkstats,     {} },
    { "blockchain",         "getposbonds",            &getposbonds,            {"count", "cursor"} },
    { "blockchain",         "getpospoolinfo",         &getpospoolinfo,         {} },
    { "blockchain",         "getposutxostats",        &getposutxostats,        {} },
    { "blockchain",         "getbondinfo",            &getbondinfo,            {"txid", "vout"} },
    { "blockchain",         "getchaintxstats",        &getchaintxstats,        {"nblocks", "blockhash"} },
    { "blockchain",         "getblockstats",          &getblockstats,          {"hash_or_height", "stats"} },
    { "blockchain",         "getbestblockhash",       &getbestblockhash,       {} },
    { "blockchain",         "getblockcount",          &getblockcount,          {} },
    { "blockchain",         "getblock",               &getblock,               {"blockhash","verbosity|verbose"} },
    { "blockchain",         "getblockhash",           &getblockhash,           {"height"} },
    { "blockchain",         "getblockheader",         &getblockheader,         {"blockhash","verbose"} },
    { "blockchain",         "getchaintips",           &getchaintips,           {} },
    { "blockchain",         "getdifficulty",          &getdifficulty,          {} },
    { "blockchain",         "getmempoolancestors",    &getmempoolancestors,    {"txid","verbose"} },
    { "blockchain",         "getmempooldescendants",  &getmempooldescendants,  {"txid","verbose"} },
    { "blockchain",         "getmempoolentry",        &getmempoolentry,        {"txid"} },
    { "blockchain",         "getmempoolinfo",         &getmempoolinfo,         {} },
    { "blockchain",         "getrawmempool",          &getrawmempool,          {"verbose"} },
    { "blockchain",         "gettxout",               &gettxout,               {"txid","n","include_mempool"} },
    { "blockchain",         "gettxoutsetinfo",        &gettxoutsetinfo,        {} },
    { "blockchain",         "pruneblockchain",        &pruneblockchain,        {"height"} },
    { "blockchain",         "savemempool",            &savemempool,            {} },
    { "blockchain",         "verifychain",            &verifychain,            {"checklevel","nblocks"} },

    { "blockchain",         "preciousblock",          &preciousblock,          {"blockhash"} },

    /* Not shown in help */
    { "hidden",             "invalidateblock",        &invalidateblock,        {"blockhash"} },
    { "hidden",             "reconsiderblock",        &reconsiderblock,        {"blockhash"} },
    { "hidden",             "waitfornewblock",        &waitfornewblock,        {"timeout"} },
    { "hidden",             "waitforblock",           &waitforblock,           {"blockhash","timeout"} },
    { "hidden",             "waitforblockheight",     &waitforblockheight,     {"height","timeout"} },
    { "hidden",             "syncwithvalidationinterfacequeue", &syncwithvalidationinterfacequeue, {} },
};

void RegisterBlockchainRPCCommands(CRPCTable &t)
{
    for (unsigned int vcidx = 0; vcidx < ARRAYLEN(commands); vcidx++)
        t.appendCommand(commands[vcidx].name, &commands[vcidx]);
}
