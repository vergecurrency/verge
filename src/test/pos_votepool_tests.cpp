// Copyright (c) 2026 Verge
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <pos/votepool.h>
#include <pos/block.h>

#include <boost/test/unit_test.hpp>

namespace {

uint256 Number(uint32_t value)
{
    uint256 result;
    result.begin()[0] = static_cast<unsigned char>(value);
    result.begin()[1] = static_cast<unsigned char>(value >> 8);
    result.begin()[2] = static_cast<unsigned char>(value >> 16);
    result.begin()[3] = static_cast<unsigned char>(value >> 24);
    return result;
}

pos::CheckpointVote MakeVote(uint32_t bond, uint64_t target, uint64_t slot)
{
    pos::CheckpointVote vote;
    vote.bond_outpoint = COutPoint(Number(bond), 0);
    vote.snapshot_epoch = 0;
    vote.source_epoch = target == 0 ? 0 : target - 1;
    vote.source_checkpoint_root = Number(static_cast<uint32_t>(target + 1));
    vote.target_epoch = target;
    vote.target_checkpoint_root = Number(static_cast<uint32_t>(target + 2));
    vote.head_slot = slot;
    vote.head_block_root = Number(static_cast<uint32_t>(slot + 3));
    vote.signature[0] = 1;
    return vote;
}

pos::BlockAuthorization MakeAuthorization(uint32_t bond, uint64_t slot,
                                          uint32_t candidate)
{
    pos::BlockAuthorization authorization;
    authorization.network_id = 2;
    authorization.bond_outpoint = COutPoint(Number(bond), 0);
    authorization.slot = slot;
    authorization.parent_block_root = Number(candidate + 10);
    authorization.candidate_header_hash = Number(candidate);
    authorization.stake_proof_hash = Number(20);
    authorization.fee_reward_transaction_hash = Number(21);
    authorization.parent_randomness = Number(22);
    authorization.signature[0] = 1;
    return authorization;
}

} // namespace

BOOST_AUTO_TEST_SUITE(pos_votepool_tests)

BOOST_AUTO_TEST_CASE(admission_and_replacement)
{
    pos::VotePool pool;
    const pos::CheckpointVote first = MakeVote(1, 4, 100);
    BOOST_CHECK_EQUAL(GetSerializeSize(first, SER_NETWORK, 0),
                      pos::SERIALIZED_CHECKPOINT_VOTE_SIZE);
    BOOST_CHECK(pool.Add(first) == pos::VotePoolResult::ADDED);
    BOOST_CHECK_EQUAL(pool.GetStats().entries, 1);
    BOOST_CHECK_EQUAL(pool.GetStats().serialized_bytes, GetSerializeSize(first, SER_NETWORK, 0));
    BOOST_CHECK(pool.Add(first) == pos::VotePoolResult::DUPLICATE);

    pos::CheckpointVote stale = MakeVote(1, 3, 110);
    BOOST_CHECK(pool.Add(stale) == pos::VotePoolResult::STALE);

    pos::CheckpointVote same_slot = first;
    same_slot.head_block_root = Number(254);
    same_slot.signature[1] = 1;
    BOOST_CHECK(pool.Add(same_slot) == pos::VotePoolResult::STALE);

    pos::CheckpointVote conflict = MakeVote(1, 4, 101);
    conflict.target_checkpoint_root = Number(255);
    pos::VoteEquivocationEvidence detected;
    BOOST_CHECK(pool.Add(conflict, &detected) ==
                pos::VotePoolResult::CONFLICT);
    BOOST_CHECK(pos::CheckStructure(detected) == pos::StructureError::NONE);

    const pos::CheckpointVote replacement = MakeVote(1, 5, 120);
    BOOST_CHECK(pool.Add(replacement) == pos::VotePoolResult::REPLACED);
    BOOST_CHECK_EQUAL(pool.Size(), 1U);
    BOOST_CHECK(!pool.Exists(pos::GetVoteSigningHash(first)));
    BOOST_CHECK(pool.Exists(pos::GetVoteSigningHash(replacement)));
}

BOOST_AUTO_TEST_CASE(ordering_removal_and_pruning)
{
    pos::VotePool pool;
    const pos::CheckpointVote second = MakeVote(2, 7, 200);
    const pos::CheckpointVote first = MakeVote(1, 2, 100);
    BOOST_CHECK(pool.Add(second) == pos::VotePoolResult::ADDED);
    BOOST_CHECK(pool.Add(first) == pos::VotePoolResult::ADDED);

    const std::vector<pos::CheckpointVote> votes = pool.GetVotes(10);
    BOOST_REQUIRE_EQUAL(votes.size(), 2U);
    BOOST_CHECK(votes[0].bond_outpoint < votes[1].bond_outpoint);
    BOOST_CHECK(pool.DynamicMemoryUsage() > 0U);

    pool.Prune(6);
    BOOST_CHECK_EQUAL(pool.Size(), 1U);
    BOOST_CHECK(pool.Exists(pos::GetVoteSigningHash(second)));
    pool.Remove(pos::GetVoteSigningHash(second));
    BOOST_CHECK_EQUAL(pool.Size(), 0U);
    BOOST_CHECK_EQUAL(pool.DynamicMemoryUsage(), 0U);
}

BOOST_AUTO_TEST_CASE(selection_filters_before_applying_the_inclusion_limit)
{
    pos::VotePool pool;
    for (uint32_t i = 1; i <= 300; ++i) {
        BOOST_REQUIRE(pool.Add(MakeVote(i, 4, 100)) == pos::VotePoolResult::ADDED);
    }
    const auto ordered = pool.GetVotes(300);
    std::set<COutPoint> blocked;
    for (const auto& vote : pool.GetVotes(192)) blocked.insert(vote.bond_outpoint);
    std::set<COutPoint> usable;
    for (const auto& vote : ordered) {
        if (blocked.count(vote.bond_outpoint) == 0) usable.insert(vote.bond_outpoint);
    }
    const auto selected = pool.GetVotes(108, [&](const pos::CheckpointVote& vote) {
        // The predicate runs outside the pool lock and may inspect the pool.
        BOOST_CHECK_EQUAL(pool.Size(), 300U);
        return usable.count(vote.bond_outpoint) != 0;
    });
    BOOST_REQUIRE_EQUAL(selected.size(), 108U);
    for (const auto& vote : selected) BOOST_CHECK(usable.count(vote.bond_outpoint) != 0);
    BOOST_CHECK(pool.GetVotes(0).empty());
    BOOST_CHECK(pool.GetVotes(10, [](const pos::CheckpointVote&) { return false; }).empty());
}

BOOST_AUTO_TEST_CASE(hybrid_evidence_retains_its_authentication_version)
{
    auto vote = MakeVote(1, 4, 100);
    vote.version = pos::HYBRID_POS_OBJECT_VERSION;
    vote.pq_public_key.assign(pos::MLDSA44_PUBLIC_KEY_SIZE, 1);
    vote.pq_signature.assign(pos::MLDSA44_SIGNATURE_SIZE, 2);
    pos::VotePool votes;
    BOOST_REQUIRE(votes.Add(vote) == pos::VotePoolResult::ADDED);
    auto conflicting = vote;
    conflicting.target_checkpoint_root = Number(999);
    pos::VoteEquivocationEvidence vote_evidence;
    BOOST_REQUIRE(votes.Add(conflicting, &vote_evidence) == pos::VotePoolResult::CONFLICT);
    BOOST_CHECK_EQUAL(vote_evidence.version, pos::HYBRID_POS_OBJECT_VERSION);
    BOOST_CHECK(pos::CheckStructure(vote_evidence) == pos::StructureError::NONE);
    BOOST_CHECK_EQUAL(votes.DynamicMemoryUsage(), GetSerializeSize(vote, SER_NETWORK, 0));
    auto authorization = MakeAuthorization(1, 100, 10);
    authorization.version = pos::HYBRID_POS_OBJECT_VERSION;
    authorization.pq_public_key = vote.pq_public_key;
    authorization.pq_signature = vote.pq_signature;
    pos::BlockAuthorizationPool blocks;
    BOOST_REQUIRE(blocks.Add(authorization) == pos::VotePoolResult::ADDED);
    auto second = authorization;
    second.candidate_header_hash = Number(999);
    pos::BlockEquivocationEvidence block_evidence;
    BOOST_REQUIRE(blocks.Add(second, &block_evidence) == pos::VotePoolResult::CONFLICT);
    BOOST_CHECK_EQUAL(block_evidence.version, pos::HYBRID_POS_OBJECT_VERSION);
    BOOST_CHECK(pos::CheckStructure(block_evidence) == pos::StructureError::NONE);
}

BOOST_AUTO_TEST_CASE(hybrid_selection_is_fifo_and_prioritizes_new_checkpoint_weight)
{
    pos::VotePool pool;
    for (uint32_t i = 1; i <= 529; ++i) {
        auto vote = MakeVote(i, 4, 100);
        vote.version = pos::HYBRID_POS_OBJECT_VERSION;
        vote.pq_public_key.resize(pos::MLDSA44_PUBLIC_KEY_SIZE, 1);
        vote.pq_signature.resize(pos::MLDSA44_SIGNATURE_SIZE, 2);
        BOOST_REQUIRE_EQUAL(GetSerializeSize(vote, SER_NETWORK, 0), pos::SERIALIZED_HYBRID_CHECKPOINT_VOTE_SIZE);
        BOOST_REQUIRE(pool.HasCapacity(pos::SERIALIZED_HYBRID_CHECKPOINT_VOTE_SIZE));
        BOOST_REQUIRE(pool.Add(vote) == pos::VotePoolResult::ADDED);
    }
    BOOST_CHECK(!pool.HasCapacity(pos::SERIALIZED_HYBRID_CHECKPOINT_VOTE_SIZE));
    const COutPoint first_bond(Number(1), 0);
    pos::CheckpointVote first;
    BOOST_REQUIRE(pool.GetForBond(first_bond, first));
    ++first.head_slot;
    first.head_block_root = Number(500);
    BOOST_REQUIRE(pool.Add(first) == pos::VotePoolResult::REPLACED);
    BOOST_CHECK(pool.GetVotes(1).front().bond_outpoint == first_bond);
    const COutPoint priority_bond(Number(529), 0);
    const auto selected = pool.GetVotes(1, {}, [&](const pos::CheckpointVote& vote) {
        BOOST_CHECK_EQUAL(pool.Size(), 529U); // Callback must run outside the lock.
        return vote.bond_outpoint == priority_bond;
    });
    BOOST_REQUIRE_EQUAL(selected.size(), 1U);
    BOOST_CHECK(selected.front().bond_outpoint == priority_bond);
    pool.Remove(pos::GetVoteSigningHash(first));
    BOOST_CHECK(!pool.GetForBond(first_bond, first));
    BOOST_CHECK(pool.HasCapacity(pos::SERIALIZED_HYBRID_CHECKPOINT_VOTE_SIZE));
    BOOST_CHECK(pool.GetStats().serialized_bytes <= pos::MAX_VOTE_POOL_BYTES);
}

BOOST_AUTO_TEST_CASE(saturated_pool_prefers_added_weight_and_preserves_equal_weight_fifo)
{
    pos::VotePool pool;
    const auto hybrid = [](uint32_t bond) {
        auto vote = MakeVote(bond, 4, 100);
        vote.version = pos::HYBRID_POS_OBJECT_VERSION;
        vote.pq_public_key.resize(pos::MLDSA44_PUBLIC_KEY_SIZE, 1);
        vote.pq_signature.resize(pos::MLDSA44_SIGNATURE_SIZE, 2);
        return vote;
    };
    const size_t size = pos::SERIALIZED_HYBRID_CHECKPOINT_VOTE_SIZE;
    const uint32_t count = pos::MAX_VOTE_POOL_BYTES / size;
    for (uint32_t i = 1; i <= count; ++i) {
        BOOST_REQUIRE(pool.Add(hybrid(i), nullptr, i == 1 ? 0 : 10) == pos::VotePoolResult::ADDED);
    }
    const auto incoming = hybrid(count + 1);
    BOOST_CHECK(!pool.HasCapacity(size, 0));
    BOOST_CHECK(pool.Add(incoming, nullptr, 0) == pos::VotePoolResult::FULL);
    BOOST_CHECK(pool.HasCapacity(size, 10));
    BOOST_REQUIRE(pool.Add(incoming, nullptr, 10) == pos::VotePoolResult::ADDED);
    pos::CheckpointVote found;
    BOOST_CHECK(!pool.GetForBond(hybrid(1).bond_outpoint, found));
    const auto heavier = hybrid(count + 2);
    BOOST_CHECK(!pool.HasCapacity(size, 10));
    BOOST_CHECK(pool.Add(heavier, nullptr, 9) == pos::VotePoolResult::FULL);
    BOOST_CHECK(pool.Add(heavier, nullptr, 10) == pos::VotePoolResult::FULL);
    BOOST_REQUIRE(pool.HasCapacity(size, 11));
    BOOST_REQUIRE(pool.Add(heavier, nullptr, 11) == pos::VotePoolResult::ADDED);
    BOOST_CHECK(!pool.GetForBond(incoming.bond_outpoint, found));
    BOOST_CHECK(!pool.Exists(pos::GetVoteSigningHash(incoming)));
    BOOST_CHECK(pool.GetForBond(heavier.bond_outpoint, found));
    BOOST_CHECK(pool.GetForBond(hybrid(2).bond_outpoint, found));
    BOOST_CHECK_EQUAL(pool.GetStats().entries, count);
    BOOST_CHECK_EQUAL(pool.GetStats().serialized_bytes, count * size);
}

BOOST_AUTO_TEST_CASE(rotating_hybrid_admission_covers_more_bonds_than_pool_capacity)
{
    for (const uint32_t bonds : {1000U, 5000U}) {
        pos::VotePool pool;
        std::set<COutPoint> included;
        uint32_t cursor = 0;
        for (uint64_t round = 0; round < bonds / pos::MAX_HYBRID_VOTES_PER_BLOCK + 4; ++round) {
            size_t submitted = 0;
            const uint32_t start = cursor;
            for (uint32_t scanned = 0; scanned < bonds && submitted < pos::MAX_HYBRID_VOTES_PER_BLOCK; ++scanned) {
                const uint32_t index = (start + scanned) % bonds;
                auto vote = MakeVote(index + 1, 4, round + 100);
                vote.bond_outpoint = COutPoint(Number(1), index);
                vote.version = pos::HYBRID_POS_OBJECT_VERSION;
                vote.pq_public_key.resize(pos::MLDSA44_PUBLIC_KEY_SIZE, 1);
                vote.pq_signature.resize(pos::MLDSA44_SIGNATURE_SIZE, 2);
                pos::CheckpointVote pending;
                if (included.count(vote.bond_outpoint) || pool.GetForBond(vote.bond_outpoint, pending)) continue;
                if (!pool.HasCapacity(pos::SERIALIZED_HYBRID_CHECKPOINT_VOTE_SIZE)) break;
                BOOST_REQUIRE(pool.Add(vote) == pos::VotePoolResult::ADDED);
                cursor = index + 1;
                ++submitted;
            }
            for (const auto& vote : pool.GetVotes(pos::MAX_HYBRID_VOTES_PER_BLOCK)) {
                included.insert(vote.bond_outpoint);
                pool.Remove(pos::GetVoteSigningHash(vote));
            }
            BOOST_CHECK(pool.GetStats().serialized_bytes <= pos::MAX_VOTE_POOL_BYTES);
        }
        BOOST_CHECK_EQUAL(included.size(), bonds);
    }
}

BOOST_AUTO_TEST_CASE(replacement_at_capacity_preserves_pool_accounting)
{
    pos::VotePool pool;
    for (uint32_t i = 1; i <= pos::MAX_VOTE_POOL_ENTRIES; ++i) {
        BOOST_REQUIRE(pool.Add(MakeVote(i, 4, 100)) == pos::VotePoolResult::ADDED);
    }
    const size_t bytes = pool.DynamicMemoryUsage();
    BOOST_CHECK(pool.Add(MakeVote(99999, 4, 100)) == pos::VotePoolResult::FULL);
    BOOST_CHECK_EQUAL(pool.DynamicMemoryUsage(), bytes);
    const auto old = MakeVote(1, 4, 100);
    const auto replacement = MakeVote(1, 5, 120);
    BOOST_CHECK(pool.Add(replacement) == pos::VotePoolResult::REPLACED);
    BOOST_CHECK_EQUAL(pool.Size(), pos::MAX_VOTE_POOL_ENTRIES);
    BOOST_CHECK_EQUAL(pool.DynamicMemoryUsage(), bytes);
    BOOST_CHECK(!pool.Exists(pos::GetVoteSigningHash(old)));
    BOOST_CHECK(pool.Exists(pos::GetVoteSigningHash(replacement)));
    BOOST_CHECK(pool.Add(old) == pos::VotePoolResult::STALE);
    BOOST_CHECK(pool.Exists(pos::GetVoteSigningHash(replacement)));
}

BOOST_AUTO_TEST_CASE(evidence_pool_bounds_and_identity)
{
    pos::VoteEvidencePool pool;
    pos::VoteEquivocationEvidence evidence;
    evidence.first = MakeVote(7, 4, 100);
    evidence.second = MakeVote(7, 4, 101);
    evidence.second.target_checkpoint_root = Number(99);
    const uint256 first_hash = pos::GetVoteSigningHash(evidence.first);
    const uint256 second_hash = pos::GetVoteSigningHash(evidence.second);
    if (second_hash < first_hash) std::swap(evidence.first, evidence.second);

    BOOST_CHECK_EQUAL(GetSerializeSize(evidence, SER_NETWORK, 0),
                      pos::SERIALIZED_VOTE_EVIDENCE_SIZE);
    BOOST_CHECK(pos::CheckStructure(evidence) == pos::StructureError::NONE);
    BOOST_CHECK(pool.Add(evidence) == pos::VotePoolResult::ADDED);
    BOOST_CHECK(pool.Add(evidence) == pos::VotePoolResult::DUPLICATE);
    const uint256 evidence_hash = pos::GetVoteEvidenceId(evidence);
    pos::VoteEquivocationEvidence loaded;
    BOOST_CHECK(pool.Get(evidence_hash, loaded));
    BOOST_CHECK(pool.Exists(evidence_hash));
    BOOST_CHECK_EQUAL(pool.GetEvidence(1).size(), 1U);
    pool.Remove(evidence_hash);
    BOOST_CHECK_EQUAL(pool.Size(), 0U);
}

BOOST_AUTO_TEST_CASE(block_authorization_conflict_and_evidence_pool)
{
    pos::BlockAuthorizationPool authorization_pool;
    const pos::BlockAuthorization first = MakeAuthorization(4, 77, 1);
    const pos::BlockAuthorization conflict = MakeAuthorization(4, 77, 2);
    BOOST_CHECK(authorization_pool.Add(first) == pos::VotePoolResult::ADDED);

    pos::BlockEquivocationEvidence detected;
    BOOST_CHECK(authorization_pool.Add(conflict, &detected) ==
                pos::VotePoolResult::CONFLICT);
    BOOST_CHECK(authorization_pool.IsConflicted(first.bond_outpoint,
                                                first.slot));
    BOOST_CHECK(pos::CheckStructure(detected) == pos::StructureError::NONE);
    BOOST_CHECK(detected.first.parent_block_root !=
                detected.second.parent_block_root);

    pos::BlockEvidencePool evidence_pool;
    BOOST_CHECK(evidence_pool.Add(detected) == pos::VotePoolResult::ADDED);
    BOOST_CHECK(evidence_pool.Add(detected) == pos::VotePoolResult::DUPLICATE);
    BOOST_CHECK_EQUAL(evidence_pool.GetEvidence(1).size(), 1U);
    evidence_pool.Remove(pos::GetBlockEvidenceId(detected));
    BOOST_CHECK_EQUAL(evidence_pool.Size(), 0U);

    authorization_pool.Prune(first.slot + 1);
    BOOST_CHECK(!authorization_pool.IsConflicted(first.bond_outpoint,
                                                 first.slot));
}

BOOST_AUTO_TEST_SUITE_END()
