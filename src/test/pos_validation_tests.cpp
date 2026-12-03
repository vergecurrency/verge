// Copyright (c) 2026 Verge
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <arith_uint256.h>
#include <chain.h>
#include <chainparams.h>
#include <pos/block.h>
#include <pos/consensus.h>
#include <pos/crypto.h>
#include <pos/pqcrypto.h>
#include <streams.h>
#include <pos/validation.h>
#include <pos/vrf.h>
#include <primitives/block.h>
#include <pubkey.h>
#include <script/standard.h>
#include <test/setup_common.h>

#include <boost/test/unit_test.hpp>

#include <cstring>
#include <limits>

namespace {

struct FixtureData {
    unsigned char secret[32]{};
    pos::StakeSnapshot snapshot;
    CBlock block;
};

void SignVote(const unsigned char secret[32], const pos::experimental::MLDSA44Key& pq_key,
              uint32_t network, pos::CheckpointVote& vote)
{
    vote.version = pos::HYBRID_POS_OBJECT_VERSION;
    unsigned char auxiliary[32]{};
    pos::experimental::HybridPublicKey public_key;
    pos::experimental::HybridSignature signature;
    BOOST_REQUIRE(pos::experimental::SignHybrid(secret, auxiliary, pq_key, network,
        pos::experimental::HybridPurpose::VOTE, pos::GetVoteSigningHash(vote), public_key, signature));
    std::copy(signature.schnorr.begin(), signature.schnorr.end(), vote.signature);
    vote.pq_public_key = std::move(public_key.mldsa);
    vote.pq_signature = std::move(signature.mldsa);
}

FixtureData MakeFixture(bool hybrid = true)
{
    FixtureData fixture;
    fixture.secret[31] = 3;
    unsigned char auxiliary[32]{};

    pos::SnapshotEntry entry;
    entry.outpoint = COutPoint(uint256S("01"), 0);
    entry.bond.value = 1000 * COIN;
    entry.bond.creation_height = 1;
    entry.bond.data.vrf_public_key[0] = 0x02;
    std::memset(entry.bond.data.vrf_public_key + 1, 2,
                pos::VRF_PUBLIC_KEY_SIZE - 1);
    entry.bond.data.reward_key_id.SetHex("03");
    entry.bond.data.withdrawal_key_id.SetHex("04");

    fixture.snapshot.source_epoch = pos::INITIAL_SNAPSHOT_EPOCH;
    fixture.snapshot.source_height = 760;
    fixture.snapshot.total_value = entry.bond.value;
    fixture.snapshot.entries.push_back(entry);
    fixture.snapshot.root =
        pos::ComputeSnapshotRoot(fixture.snapshot.entries);

    pos::StakeProof& proof = fixture.block.posExtension.stake_proof;
    proof.bond_outpoint = entry.outpoint;
    proof.slot = 10;
    proof.snapshot_epoch = fixture.snapshot.source_epoch;
    proof.snapshot_root = fixture.snapshot.root;
    proof.epoch_seed = uint256S("05");
    std::memcpy(proof.vrf_public_key, entry.bond.data.vrf_public_key,
                pos::VRF_PUBLIC_KEY_SIZE);
    std::memset(proof.vrf_output, 6, pos::VRF_OUTPUT_SIZE);
    std::memset(proof.vrf_proof, 7, pos::VRF_PROOF_SIZE);

    pos::BlockAuthorization& authorization =
        fixture.block.posExtension.authorization;
    authorization.network_id = 3;
    authorization.parent_block_root = uint256S("08");
    authorization.candidate_header_hash = uint256S("09");
    authorization.slot = proof.slot;
    authorization.bond_outpoint = proof.bond_outpoint;
    authorization.stake_proof_hash =
        pos::GetTaggedHash(pos::HashDomain::STAKE_PROOF, proof);
    authorization.fee_reward_transaction_hash = uint256S("10");
    authorization.parent_randomness = proof.epoch_seed;

    BOOST_REQUIRE(pos::SignSchnorr(
        fixture.secret, pos::GetBlockSigningHash(authorization), auxiliary,
        authorization.signature, proof.signing_public_key));
    std::memcpy(fixture.snapshot.entries[0].bond.data.signing_public_key,
                proof.signing_public_key, pos::SCHNORR_PUBLIC_KEY_SIZE);
    fixture.snapshot.root =
        pos::ComputeSnapshotRoot(fixture.snapshot.entries);
    proof.snapshot_root = fixture.snapshot.root;
    authorization.stake_proof_hash =
        pos::GetTaggedHash(pos::HashDomain::STAKE_PROOF, proof);
    BOOST_REQUIRE(pos::SignSchnorr(
        fixture.secret, pos::GetBlockSigningHash(authorization), auxiliary,
        authorization.signature, proof.signing_public_key));

    CMutableTransaction reward;
    reward.vin.resize(1);
    reward.vin[0].prevout.SetNull();
    reward.vout.emplace_back(
        CENT, GetScriptForDestination(
                  CKeyID(fixture.snapshot.entries[0].bond.data.reward_key_id)));
    reward.vout.emplace_back(
        0, pos::GetBlockCommitmentScript(
               pos::GetBlockCommitment(fixture.block.posExtension)));
    if (hybrid) {
        auto& data = fixture.snapshot.entries[0].bond.data;
        data.version = pos::HYBRID_POS_OBJECT_VERSION;
        std::fill(std::begin(data.vrf_public_key), std::end(data.vrf_public_key), 0);
        data.reward_key_id.SetNull();
        data.withdrawal_key_id.SetNull();
        pos::experimental::MLDSA44Key pq_key;
        BOOST_REQUIRE(pq_key.MakeNewKey());
        std::vector<unsigned char> public_key;
        BOOST_REQUIRE(pq_key.GetPublicKey(public_key));
        data.pq_signing_key_id = pos::experimental::GetMLDSA44KeyId(public_key);
        data.pq_reward_key_id = uint256S("03");
        data.pq_withdrawal_key_id = uint256S("04");
        fixture.snapshot.root = pos::ComputeSnapshotRoot(fixture.snapshot.entries);
        BOOST_REQUIRE(pos::BuildPublicStakeProof(fixture.snapshot, 3, uint256S("05"), 10, proof));
        fixture.block.posExtension.version = authorization.version = pos::HYBRID_POS_OBJECT_VERSION;
        authorization.stake_proof_hash = pos::GetTaggedHash(pos::HashDomain::STAKE_PROOF, proof);
        pos::experimental::HybridPublicKey key;
        pos::experimental::HybridSignature signature;
        BOOST_REQUIRE(pos::experimental::SignHybrid(fixture.secret, auxiliary, pq_key, 3,
            pos::experimental::HybridPurpose::BLOCK, pos::GetBlockSigningHash(authorization), key, signature));
        std::copy(signature.schnorr.begin(), signature.schnorr.end(), authorization.signature);
        authorization.pq_public_key = std::move(key.mldsa);
        authorization.pq_signature = std::move(signature.mldsa);
        reward.vout[0].scriptPubKey = GetScriptForDestination(PQKeyHash(data.pq_reward_key_id));
        reward.vout[1].scriptPubKey = pos::GetBlockCommitmentScript(pos::GetBlockCommitment(fixture.block.posExtension));
    }
    fixture.block.vtx.push_back(MakeTransactionRef(reward));
    return fixture;
}

struct BondValidationFixture {
    Consensus::Params params{Params().GetConsensus()};
    pos::State state;
    pos::BondData data;
    COutPoint outpoint;
    unsigned char secret[32]{};
    pos::experimental::MLDSA44Key pq_key;

    BondValidationFixture()
    {
        params.nPoSBondRulesHeight = 1;
        params.nPoSActivationHeight = 1000;
        params.nPoSStakeMaturity = 720;
        params.nPoSUnbondingBlocks = 5;
        secret[31] = 3;
        BOOST_REQUIRE(pos::GetSchnorrPublicKey(secret, data.signing_public_key));
        data.version = pos::HYBRID_POS_OBJECT_VERSION;
        BOOST_REQUIRE(pq_key.MakeNewKey());
        std::vector<unsigned char> public_key;
        BOOST_REQUIRE(pq_key.GetPublicKey(public_key));
        data.pq_signing_key_id = data.pq_reward_key_id = data.pq_withdrawal_key_id =
            pos::experimental::GetMLDSA44KeyId(public_key);
        CMutableTransaction tx;
        tx.vin.emplace_back(COutPoint(uint256S("09"), 0));
        tx.vout.emplace_back(params.nPoSMinStake, pos::GetBondScript(data));
        outpoint = COutPoint(tx.GetHash(), 0);
        CBlock creation;
        creation.vtx.push_back(MakeTransactionRef(tx));
        pos::StateUndo undo;
        BOOST_REQUIRE(state.ApplyBlock(creation, 1, false, 0, 0, params, undo));
        CBlock snapshot;
        BOOST_REQUIRE(state.ApplyBlock(snapshot, 760, false, 0, 0, params, undo));
        BOOST_REQUIRE(state.SetEpochSeed(0, uint256S("01"), undo));
    }
};

} // namespace

BOOST_FIXTURE_TEST_SUITE(pos_validation_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(snapshot_and_authorization)
{
    FixtureData fixture = MakeFixture();
    BOOST_CHECK(pos::CheckStakeAuthorization(
                    fixture.block, fixture.snapshot,
                    pos::INITIAL_SNAPSHOT_EPOCH) ==
                pos::ValidationError::NONE);

    fixture.block.posExtension.authorization.signature[0] ^= 1;
    BOOST_CHECK(pos::CheckStakeAuthorization(
                    fixture.block, fixture.snapshot,
                    pos::INITIAL_SNAPSHOT_EPOCH) ==
                pos::ValidationError::AUTHORIZATION_SIGNATURE);
    const FixtureData classical = MakeFixture(false);
    BOOST_CHECK(pos::CheckStakeAuthorization(classical.block, classical.snapshot,
        pos::INITIAL_SNAPSHOT_EPOCH) == pos::ValidationError::AUTHORIZATION_SIGNATURE);
}

BOOST_AUTO_TEST_CASE(hybrid_authorization_requires_the_immutable_bond_key)
{
    namespace pq = pos::experimental;
    if (!pq::MLDSA44Available()) return;
    FixtureData fixture = MakeFixture();
    auto& data = fixture.snapshot.entries[0].bond.data;
    data.version = pos::HYBRID_POS_OBJECT_VERSION;
    std::fill(std::begin(data.vrf_public_key), std::end(data.vrf_public_key), 0);
    data.reward_key_id.SetNull();
    data.withdrawal_key_id.SetNull();
    data.pq_reward_key_id = uint256S("02");
    data.pq_withdrawal_key_id = uint256S("03");
    pq::MLDSA44Key key;
    BOOST_REQUIRE(key.MakeNewKey());
    std::vector<unsigned char> public_key;
    BOOST_REQUIRE(key.GetPublicKey(public_key));
    data.pq_signing_key_id = pq::GetMLDSA44KeyId(public_key);
    BOOST_REQUIRE(pos::IsValid(data));
    fixture.snapshot.root = pos::ComputeSnapshotRoot(fixture.snapshot.entries);
    auto& proof = fixture.block.posExtension.stake_proof;
    proof.version = pos::PUBLIC_STAKE_PROOF_VERSION;
    proof.snapshot_root = fixture.snapshot.root;
    std::fill(std::begin(proof.vrf_public_key), std::end(proof.vrf_public_key), 0);
    std::fill(std::begin(proof.vrf_proof), std::end(proof.vrf_proof), 0);
    auto& authorization = fixture.block.posExtension.authorization;
    authorization.version = pos::HYBRID_POS_OBJECT_VERSION;
    authorization.stake_proof_hash = pos::GetTaggedHash(pos::HashDomain::STAKE_PROOF, proof);
    pq::HybridPublicKey hybrid_key;
    pq::HybridSignature signature;
    unsigned char auxiliary[32]{};
    BOOST_REQUIRE(pq::SignHybrid(fixture.secret, auxiliary, key, authorization.network_id,
        pq::HybridPurpose::BLOCK, pos::GetBlockSigningHash(authorization), hybrid_key, signature));
    std::copy(signature.schnorr.begin(), signature.schnorr.end(), authorization.signature);
    authorization.pq_public_key = hybrid_key.mldsa;
    authorization.pq_signature = signature.mldsa;
    BOOST_CHECK(pos::CheckStakeAuthorization(fixture.block, fixture.snapshot,
        pos::INITIAL_SNAPSHOT_EPOCH) == pos::ValidationError::NONE);
    authorization.pq_signature[0] ^= 1;
    BOOST_CHECK(pos::CheckStakeAuthorization(fixture.block, fixture.snapshot,
        pos::INITIAL_SNAPSHOT_EPOCH) == pos::ValidationError::AUTHORIZATION_SIGNATURE);
    authorization.pq_signature[0] ^= 1;
    data.pq_signing_key_id = uint256S("1234");
    BOOST_CHECK(pos::CheckStakeAuthorization(fixture.block, fixture.snapshot,
        pos::INITIAL_SNAPSHOT_EPOCH) == pos::ValidationError::AUTHORIZATION_SIGNATURE);
    data.pq_signing_key_id = pq::GetMLDSA44KeyId(public_key);
    ++authorization.network_id;
    BOOST_CHECK(pos::CheckStakeAuthorization(fixture.block, fixture.snapshot,
        pos::INITIAL_SNAPSHOT_EPOCH) == pos::ValidationError::AUTHORIZATION_SIGNATURE);
}

BOOST_AUTO_TEST_CASE(versioned_bond_records_preserve_legacy_encoding)
{
    FixtureData fixture = MakeFixture(false);
    auto bond = fixture.snapshot.entries[0].bond;
    BOOST_CHECK_EQUAL(GetSerializeSize(bond, SER_DISK, 0), 117U);
    CDataStream legacy(SER_DISK, 0);
    legacy << bond.value << bond.creation_height << bond.data.signing_public_key
           << bond.data.vrf_public_key << bond.data.reward_key_id << bond.data.withdrawal_key_id;
    CDataStream actual(SER_DISK, 0);
    actual << bond;
    BOOST_CHECK(std::equal(legacy.begin(), legacy.end(), actual.begin(), actual.end()));
    bond.data.version = pos::HYBRID_POS_OBJECT_VERSION;
    std::fill(std::begin(bond.data.vrf_public_key), std::end(bond.data.vrf_public_key), 0);
    bond.data.reward_key_id.SetNull();
    bond.data.withdrawal_key_id.SetNull();
    bond.data.pq_signing_key_id = uint256S("01");
    bond.data.pq_reward_key_id = uint256S("02");
    bond.data.pq_withdrawal_key_id = uint256S("03");
    BOOST_REQUIRE(pos::IsValid(bond.data));
    actual.clear();
    actual << bond;
    BOOST_CHECK_EQUAL(actual.size(), 149U);
    pos::BondRecord decoded;
    actual >> decoded;
    BOOST_CHECK(pos::IsValid(decoded.data));
    BOOST_CHECK(decoded.data.pq_signing_key_id == bond.data.pq_signing_key_id);
    BOOST_CHECK(decoded.data.pq_reward_key_id == bond.data.pq_reward_key_id);
    BOOST_CHECK(decoded.data.pq_withdrawal_key_id == bond.data.pq_withdrawal_key_id);
    legacy >> decoded;
    BOOST_CHECK_EQUAL(decoded.data.version, pos::POS_OBJECT_VERSION);
    BOOST_CHECK(decoded.data.pq_signing_key_id.IsNull());
    actual.clear();
    actual << CAmount{-1} << uint8_t{255};
    BOOST_CHECK_THROW(actual >> decoded, std::ios_base::failure);
}

BOOST_AUTO_TEST_CASE(parent_authentication_rejects_nonmembers_and_bad_proofs_without_mutation)
{
    BondValidationFixture fixture;
    CBlock block = MakeFixture().block;
    auto& proof = block.posExtension.stake_proof;
    BOOST_REQUIRE(pos::BuildPublicStakeProof(
        *fixture.state.FindSnapshot(pos::INITIAL_SNAPSHOT_EPOCH),
        fixture.params.nPoSNetworkId, *fixture.state.FindEpochSeed(0), 100, proof));
    auto& authorization = block.posExtension.authorization;
    block.posExtension.version = authorization.version = pos::HYBRID_POS_OBJECT_VERSION;
    authorization.network_id = fixture.params.nPoSNetworkId;
    authorization.parent_randomness = proof.epoch_seed;
    authorization.bond_outpoint = proof.bond_outpoint;
    authorization.slot = proof.slot;
    authorization.stake_proof_hash = pos::GetTaggedHash(pos::HashDomain::STAKE_PROOF, proof);
    unsigned char auxiliary[32]{};
    pos::experimental::HybridPublicKey public_key;
    pos::experimental::HybridSignature signature;
    BOOST_REQUIRE(pos::experimental::SignHybrid(fixture.secret, auxiliary, fixture.pq_key,
        fixture.params.nPoSNetworkId, pos::experimental::HybridPurpose::BLOCK,
        pos::GetBlockSigningHash(authorization), public_key, signature));
    std::copy(signature.schnorr.begin(), signature.schnorr.end(), authorization.signature);
    authorization.pq_public_key = std::move(public_key.mldsa);
    authorization.pq_signature = std::move(signature.mldsa);
    const uint256 before = SerializeHash(fixture.state);
    BOOST_CHECK(pos::CheckProducerAtParent(block, fixture.state, 0, 1000,
        fixture.params) == pos::ValidationError::NONE);
    const CBlock valid = block;
    proof.bond_outpoint.n += 1;
    BOOST_CHECK(pos::CheckProducerAtParent(block, fixture.state, 0, 1000,
        fixture.params) == pos::ValidationError::BOND_MISSING);
    block = valid;
    block.posExtension.stake_proof.vrf_proof[1] ^= 1;
    block.posExtension.authorization.signature[0] ^= 1;
    BOOST_CHECK(pos::CheckProducerAtParent(block, fixture.state, 0, 1000,
        fixture.params) == pos::ValidationError::AUTHORIZATION_SIGNATURE);
    block = valid;
    block.posExtension.stake_proof.epoch_seed = uint256S("bad");
    BOOST_CHECK(pos::CheckProducerAtParent(block, fixture.state, 0, 1000,
        fixture.params) == pos::ValidationError::AUTHORIZATION_MISMATCH);
    BOOST_CHECK(SerializeHash(fixture.state) == before);
}

BOOST_AUTO_TEST_CASE(commitment_reward_and_fee_limit)
{
    FixtureData fixture = MakeFixture();
    const pos::BondRecord& bond = fixture.snapshot.entries[0].bond;
    BOOST_CHECK(pos::CheckReward(fixture.block, bond, CENT) ==
                pos::ValidationError::NONE);
    BOOST_CHECK(pos::CheckReward(fixture.block, bond, CENT - 1) ==
                pos::ValidationError::REWARD_AMOUNT);

    CMutableTransaction altered(*fixture.block.vtx.front());
    altered.vout[0].scriptPubKey = CScript() << OP_TRUE;
    fixture.block.vtx[0] = MakeTransactionRef(altered);
    BOOST_CHECK(pos::CheckReward(fixture.block, bond, CENT) ==
                pos::ValidationError::REWARD_DESTINATION);
}

BOOST_AUTO_TEST_CASE(snapshot_epoch_selection)
{
    BOOST_CHECK_EQUAL(pos::GetRequiredSnapshotEpoch(0, 2),
                      pos::INITIAL_SNAPSHOT_EPOCH);
    BOOST_CHECK_EQUAL(pos::GetRequiredSnapshotEpoch(1, 2),
                      pos::INITIAL_SNAPSHOT_EPOCH);
    BOOST_CHECK_EQUAL(pos::GetRequiredSnapshotEpoch(2, 2), 0U);
    BOOST_CHECK_EQUAL(pos::GetRequiredSnapshotEpoch(10, 2), 8U);
}

BOOST_AUTO_TEST_CASE(signed_surround_evidence_includes_final_pow_source)
{
    BondValidationFixture fixture;
    for (uint64_t source : {uint64_t{0}, pos::FINAL_POW_CHECKPOINT_EPOCH}) {
        pos::CheckpointVote outer;
        outer.bond_outpoint = fixture.outpoint;
        outer.source_epoch = source;
        outer.source_checkpoint_root = uint256S("10");
        outer.target_epoch = 3;
        outer.target_checkpoint_root = uint256S("11");
        outer.head_slot = 500;
        outer.head_block_root = uint256S("12");
        pos::CheckpointVote inner = outer;
        inner.source_epoch = 1;
        inner.source_checkpoint_root = uint256S("13");
        inner.target_epoch = 2;
        inner.target_checkpoint_root = uint256S("14");
        SignVote(fixture.secret, fixture.pq_key, fixture.params.nPoSNetworkId, outer);
        SignVote(fixture.secret, fixture.pq_key, fixture.params.nPoSNetworkId, inner);
        pos::VoteEquivocationEvidence evidence;
        evidence.version = pos::HYBRID_POS_OBJECT_VERSION;
        evidence.first = outer;
        evidence.second = inner;
        if (pos::GetVoteSigningHash(evidence.second) < pos::GetVoteSigningHash(evidence.first)) {
            std::swap(evidence.first, evidence.second);
        }
        BOOST_CHECK(pos::CheckVoteEvidence(evidence, fixture.state, 3, fixture.params.nPoSNetworkId) == pos::ValidationError::NONE);
        BOOST_CHECK(pos::CheckVoteEvidence(evidence, fixture.state, 2, fixture.params.nPoSNetworkId) == pos::ValidationError::VOTE_CHECKPOINT);
        evidence.second.signature[0] ^= 1;
        BOOST_CHECK(pos::CheckVoteEvidence(evidence, fixture.state, 3, fixture.params.nPoSNetworkId) == pos::ValidationError::EVIDENCE_SIGNATURE);
    }
}

BOOST_AUTO_TEST_CASE(producer_eligibility_obeys_delayed_penalty_not_withdrawal_lock)
{
    BondValidationFixture fixture;
    const pos::BondRecord* stored = fixture.state.FindBond(fixture.outpoint);
    BOOST_REQUIRE(stored != nullptr);
    const pos::BondRecord bond = *stored;
    BOOST_CHECK(pos::CheckBondEligibility(fixture.outpoint, bond, fixture.state, 0, 720,
                                         fixture.params) == pos::ValidationError::BOND_IMMATURE);
    BOOST_CHECK(pos::CheckBondEligibility(fixture.outpoint, bond, fixture.state, 0, 721,
                                         fixture.params) == pos::ValidationError::NONE);
    pos::BlockEquivocationEvidence evidence;
    evidence.version = evidence.first.version = evidence.second.version = pos::HYBRID_POS_OBJECT_VERSION;
    evidence.first.network_id = fixture.params.nPoSNetworkId;
    evidence.first.parent_block_root = uint256S("20");
    evidence.first.candidate_header_hash = uint256S("21");
    evidence.first.slot = 10;
    evidence.first.bond_outpoint = fixture.outpoint;
    evidence.first.stake_proof_hash = uint256S("22");
    evidence.first.fee_reward_transaction_hash = uint256S("23");
    evidence.first.parent_randomness = uint256S("24");
    evidence.second = evidence.first;
    evidence.second.candidate_header_hash = uint256S("25");
    unsigned char auxiliary[32]{};
    for (pos::BlockAuthorization* authorization : {&evidence.first, &evidence.second}) {
        pos::experimental::HybridPublicKey public_key;
        pos::experimental::HybridSignature signature;
        BOOST_REQUIRE(pos::experimental::SignHybrid(fixture.secret, auxiliary, fixture.pq_key,
            fixture.params.nPoSNetworkId, pos::experimental::HybridPurpose::BLOCK,
            pos::GetBlockSigningHash(*authorization), public_key, signature));
        std::copy(signature.schnorr.begin(), signature.schnorr.end(), authorization->signature);
        authorization->pq_public_key = std::move(public_key.mldsa);
        authorization->pq_signature = std::move(signature.mldsa);
    }
    if (pos::GetBlockSigningHash(evidence.second) < pos::GetBlockSigningHash(evidence.first)) {
        std::swap(evidence.first, evidence.second);
    }
    BOOST_REQUIRE(pos::CheckBlockEvidence(evidence, fixture.state, fixture.params.nPoSNetworkId, 100) ==
                  pos::ValidationError::NONE);
    CBlock offense;
    offense.nVersion = 2 | pos::BLOCK_VERSION_POS;
    offense.hashPrevBlock = uint256S("aa");
    offense.nTime = 3000;
    offense.posExtension.stake_proof.slot = 100;
    offense.posExtension.block_evidence.push_back(evidence);
    pos::StateUndo offense_undo;
    BOOST_REQUIRE(fixture.state.ApplyBlock(offense, 1000, true, 0, 0, fixture.params, offense_undo));
    BOOST_CHECK(fixture.state.IsWithdrawalLocked(fixture.outpoint, 1000));
    BOOST_CHECK(pos::CheckBondEligibility(fixture.outpoint, bond, fixture.state, 0, 1000,
                                         fixture.params) == pos::ValidationError::NONE);
    pos::StateUndo epoch_undo;
    BOOST_REQUIRE(fixture.state.PrepareEpoch(1, 1001, fixture.params, epoch_undo));
    BOOST_CHECK(pos::CheckBondEligibility(fixture.outpoint, bond, fixture.state, 1, 1001,
                                         fixture.params) == pos::ValidationError::BOND_LOCKED);
    BOOST_CHECK(pos::CheckBondEligibility(fixture.outpoint, bond, fixture.state, 1, 1005,
                                         fixture.params) == pos::ValidationError::BOND_LOCKED);
    BOOST_CHECK(!fixture.state.IsWithdrawalLocked(fixture.outpoint, 1006));
    BOOST_CHECK(pos::CheckBondEligibility(fixture.outpoint, bond, fixture.state, 1, 1006,
                                         fixture.params) == pos::ValidationError::NONE);
    BOOST_CHECK(fixture.state.UndoBlock(epoch_undo));
    BOOST_CHECK(fixture.state.IsWithdrawalLocked(fixture.outpoint, 1000));
    BOOST_CHECK(pos::CheckBondEligibility(fixture.outpoint, bond, fixture.state, 0, 1000,
                                         fixture.params) == pos::ValidationError::NONE);
    BOOST_CHECK(fixture.state.UndoBlock(offense_undo));
    BOOST_CHECK(!fixture.state.IsWithdrawalLocked(fixture.outpoint, 1000));
    auto future_bond = bond;
    future_bond.creation_height = std::numeric_limits<int32_t>::max() - 10;
    BOOST_CHECK(pos::CheckBondEligibility(fixture.outpoint, future_bond, fixture.state, 0,
        std::numeric_limits<int32_t>::max(), fixture.params) == pos::ValidationError::BOND_IMMATURE);
}

BOOST_AUTO_TEST_CASE(checkpoint_vote_freshness_precedes_crypto)
{
    pos::CheckpointVote vote;
    vote.bond_outpoint = COutPoint(uint256S("11"), 0);
    vote.snapshot_epoch = 1;
    vote.source_epoch = 2;
    vote.source_checkpoint_root = uint256S("12");
    vote.target_epoch = 3;
    vote.target_checkpoint_root = uint256S("13");
    vote.head_slot = 100;
    vote.head_block_root = uint256S("14");
    vote.signature[0] = 1;
    pos::State state;

    BOOST_CHECK(pos::CheckCheckpointVote(vote, state, 2, 10, 1000) ==
                pos::ValidationError::VOTE_CHECKPOINT);
    vote.target_epoch = 11;
    BOOST_CHECK(pos::CheckCheckpointVote(vote, state, 2, 10, 1000) ==
                pos::ValidationError::VOTE_CHECKPOINT);
    vote.target_epoch = 4;
    vote.snapshot_epoch = 2;
    BOOST_CHECK(pos::CheckCheckpointVote(vote, state, 2, 10, 1000) ==
                pos::ValidationError::VOTE_SNAPSHOT);
}

BOOST_AUTO_TEST_CASE(checkpoint_link_does_not_require_orphan_headers)
{
    Consensus::Params params = Params().GetConsensus();
    params.nPoSActivationHeight = 1000;
    params.nPoSBondRulesHeight = 1;
    pos::State state;
    pos::StateUndo undo;
    unsigned char secret[32]{};
    secret[31] = 3;
    pos::BondData bond;
    bond.version = pos::HYBRID_POS_OBJECT_VERSION;
    BOOST_REQUIRE(pos::GetSchnorrPublicKey(secret, bond.signing_public_key));
    pos::experimental::MLDSA44Key pq_key;
    BOOST_REQUIRE(pq_key.MakeNewKey());
    std::vector<unsigned char> public_key;
    BOOST_REQUIRE(pq_key.GetPublicKey(public_key));
    bond.pq_signing_key_id = pos::experimental::GetMLDSA44KeyId(public_key);
    bond.pq_reward_key_id = uint256S("01");
    bond.pq_withdrawal_key_id = uint256S("02");
    CMutableTransaction create;
    create.vin.emplace_back(COutPoint(uint256S("09"), 0));
    create.vout.emplace_back(params.nPoSMinStake, pos::GetBondScript(bond));
    CBlock creation;
    creation.vtx.push_back(MakeTransactionRef(create));
    BOOST_REQUIRE(state.ApplyBlock(creation, 1, false, 0, 0, params, undo));
    CBlock snapshot;
    BOOST_REQUIRE(state.ApplyBlock(snapshot, 760, false, 0, 0, params, undo));
    BOOST_REQUIRE(state.SetEpochSeed(0, uint256S("01"), undo));
    CBlock checkpoint;
    checkpoint.nVersion = pos::BLOCK_VERSION_POS | 2;
    checkpoint.hashPrevBlock = uint256S("02");
    checkpoint.nTime = 3000;
    checkpoint.posExtension.stake_proof.slot = 100;
    BOOST_REQUIRE(state.ApplyBlock(checkpoint, 1000, true, 0, 0, params, undo));

    pos::CheckpointVote vote;
    vote.bond_outpoint = COutPoint(create.GetHash(), 0);
    vote.snapshot_epoch = pos::INITIAL_SNAPSHOT_EPOCH;
    vote.source_epoch = pos::FINAL_POW_CHECKPOINT_EPOCH;
    vote.source_checkpoint_root = checkpoint.hashPrevBlock;
    vote.target_epoch = 0;
    vote.target_checkpoint_root = checkpoint.GetHash();
    vote.head_slot = 101;
    vote.head_block_root = uint256S("03");
    SignVote(secret, pq_key, params.nPoSNetworkId, vote);
    CBlock containing;
    containing.posExtension.votes.push_back(vote);
    BOOST_CHECK(pos::CheckVotesAndEvidence(containing, state, 2,
                    params.nPoSNetworkId, 0, 102, 1001) ==
                pos::ValidationError::NONE);
    containing.posExtension.votes[0].head_block_root = uint256S("ff");
    BOOST_CHECK(pos::CheckVotesAndEvidence(containing, state, 2,
                    params.nPoSNetworkId, 0, 102, 1001) ==
                pos::ValidationError::VOTE_SIGNATURE);
    BOOST_CHECK(pos::CheckVoteHead(vote, state, 102) ==
                pos::ValidationError::NONE);
    vote.head_slot = 103;
    BOOST_CHECK(pos::CheckVoteHead(vote, state, 102) ==
                pos::ValidationError::VOTE_HEAD);
    vote.head_slot = 99;
    BOOST_CHECK(pos::CheckVoteHead(vote, state, 102) ==
                pos::ValidationError::VOTE_HEAD);
    vote.head_slot = 100;
    BOOST_CHECK(pos::CheckVoteHead(vote, state, 102) ==
                pos::ValidationError::VOTE_HEAD);
    vote.head_block_root = checkpoint.GetHash();
    BOOST_CHECK(pos::CheckVoteHead(vote, state, 102) ==
                pos::ValidationError::NONE);
    const uint256 checkpoint_hash = checkpoint.GetHash();
    CBlockIndex known(checkpoint);
    known.phashBlock = &checkpoint_hash;
    known.nHeight = params.nPoSActivationHeight;
    known.nStatus = BLOCK_VALID_SCRIPTS | BLOCK_VALID_POS;
    BOOST_CHECK(pos::CheckKnownVoteHead(vote, state, &known, 102, params) ==
                pos::ValidationError::NONE);
    BOOST_CHECK(pos::CheckKnownVoteHead(vote, state, nullptr, 102, params) ==
                pos::ValidationError::VOTE_HEAD);
    vote.head_slot = 101;
    BOOST_CHECK(pos::CheckVoteHead(vote, state, 102) ==
                pos::ValidationError::VOTE_HEAD);
    BOOST_CHECK(pos::CheckKnownVoteHead(vote, state, &known, 102, params) ==
                pos::ValidationError::VOTE_HEAD);
    // Known side-branch heads are allowed; they need not be on the active chain.
    CBlockIndex orphan;
    const uint256 orphan_hash = uint256S("03");
    orphan.phashBlock = &orphan_hash;
    orphan.nHeight = known.nHeight + 1;
    orphan.pprev = &known;
    orphan.nVersion = pos::BLOCK_VERSION_POS | 2;
    orphan.nTime = 3030;
    orphan.nStatus = BLOCK_VALID_SCRIPTS | BLOCK_VALID_POS;
    vote.head_block_root = orphan_hash;
    BOOST_CHECK(pos::CheckKnownVoteHead(vote, state, &orphan, 102, params) ==
                pos::ValidationError::NONE);
    BOOST_CHECK(pos::CheckKnownVoteHead(vote, state, &orphan, 100, params) ==
                pos::ValidationError::VOTE_HEAD);
    const uint256 unrelated = uint256S("9a");
    known.phashBlock = &unrelated;
    BOOST_CHECK(pos::CheckKnownVoteHead(vote, state, &orphan, 102, params) ==
                pos::ValidationError::VOTE_HEAD);
    known.phashBlock = &checkpoint_hash;
    vote.head_slot = 102;
    BOOST_CHECK(pos::CheckKnownVoteHead(vote, state, &orphan, 102, params) ==
                pos::ValidationError::VOTE_HEAD);
    vote.head_slot = 101;
    orphan.nStatus &= ~BLOCK_VALID_POS;
    BOOST_CHECK(pos::CheckKnownVoteHead(vote, state, &orphan, 102, params) ==
                pos::ValidationError::VOTE_HEAD);
    vote.target_checkpoint_root = uint256S("04");
    BOOST_CHECK(pos::CheckVoteHead(vote, state, 102) ==
                pos::ValidationError::VOTE_CHECKPOINT);
}

BOOST_AUTO_TEST_CASE(fork_weight_uses_only_branch_local_head_and_signed_slot)
{
    Consensus::Params params = Params().GetConsensus();
    params.nPoSActivationHeight = 1;
    std::vector<CBlockIndex> chain(5);
    std::vector<uint256> hashes(5);
    for (size_t i = 0; i < chain.size(); ++i) {
        hashes[i] = ArithToUint256(arith_uint256(i + 1));
        chain[i].phashBlock = &hashes[i];
        chain[i].nHeight = static_cast<int>(i);
        chain[i].nVersion = i == 0 ? 4 : pos::BLOCK_VERSION_POS | 2;
        chain[i].nTime = static_cast<uint32_t>((100 + i * 2) * 30);
        chain[i].pprev = i == 0 ? nullptr : &chain[i - 1];
        chain[i].BuildSkip();
    }
    pos::CheckpointVote vote;
    vote.head_block_root = hashes[2];
    vote.head_slot = 104;
    BOOST_CHECK(pos::FindVoteHead(vote, &chain.back(), params) == &chain[2]);
    BOOST_CHECK(pos::FindVoteHead(vote, &chain[1], params) == nullptr);
    vote.head_slot = 105;
    BOOST_CHECK(pos::FindVoteHead(vote, &chain.back(), params) == nullptr);
    vote.head_slot = 104;
    CBlockIndex orphan(chain[2]);
    const uint256 orphan_hash = uint256S("ff");
    orphan.phashBlock = &orphan_hash;
    vote.head_block_root = orphan_hash;
    BOOST_CHECK(pos::FindVoteHead(vote, &orphan, params) == &orphan);
    BOOST_CHECK(pos::FindVoteHead(vote, &chain.back(), params) == nullptr);
    vote.head_slot = std::numeric_limits<uint64_t>::max();
    BOOST_CHECK(pos::FindVoteHead(vote, &chain.back(), params) == nullptr);
    params.nPoSSlotSeconds = 0;
    BOOST_CHECK(pos::FindVoteHead(vote, &chain.back(), params) == nullptr);
}

BOOST_AUTO_TEST_SUITE_END()
