// Copyright (c) 2026 Verge
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef VERGE_POS_VOTEPOOL_H
#define VERGE_POS_VOTEPOOL_H

#include <pos/primitives.h>
#include <amount.h>
#include <sync.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <vector>

namespace pos {

class State;

// Local relay policy. A head refresh contributes zero additional checkpoint weight.
CAmount NewCheckpointWeight(const State& state, const CheckpointVote& vote);

static constexpr size_t MAX_VOTE_POOL_ENTRIES = 4096;
static constexpr size_t MAX_VOTE_POOL_BYTES = 2 * 1024 * 1024;
static constexpr uint64_t VOTE_POOL_EPOCH_TTL = 3;
static constexpr size_t SERIALIZED_CHECKPOINT_VOTE_SIZE = 229;
static constexpr size_t SERIALIZED_VOTE_EVIDENCE_SIZE = 459;
static constexpr size_t SERIALIZED_BLOCK_EVIDENCE_SIZE = 547;
static constexpr size_t SERIALIZED_HYBRID_CHECKPOINT_VOTE_SIZE = 3961;
static constexpr size_t SERIALIZED_HYBRID_VOTE_EVIDENCE_SIZE = 7923;
static constexpr size_t SERIALIZED_HYBRID_BLOCK_EVIDENCE_SIZE = 8011;
static constexpr size_t MAX_VOTE_EVIDENCE_POOL_ENTRIES = 256;
static constexpr size_t MAX_VOTE_EVIDENCE_POOL_BYTES = 256 * 1024;
static constexpr size_t MAX_BLOCK_AUTHORIZATION_POOL_ENTRIES = 4096;
static constexpr size_t MAX_BLOCK_EVIDENCE_POOL_ENTRIES = 256;
static constexpr size_t MAX_BLOCK_EVIDENCE_POOL_BYTES = 256 * 1024;

enum class VotePoolResult {
    ADDED,
    REPLACED,
    DUPLICATE,
    STALE,
    CONFLICT,
    FULL,
};

struct PoolStats {
    size_t entries{0};
    size_t serialized_bytes{0};
};

class VotePool {
public:
    VotePoolResult Add(const CheckpointVote& vote,
                       VoteEquivocationEvidence* detected = nullptr,
                       CAmount new_checkpoint_weight = 0);
    bool Get(const uint256& hash, CheckpointVote& vote) const;
    bool GetForBond(const COutPoint& bond, CheckpointVote& vote) const;
    bool HasCapacity(size_t serialized_size, CAmount new_checkpoint_weight = 0) const;
    bool Exists(const uint256& hash) const;
    std::vector<CheckpointVote> GetVotes(size_t maximum,
        const std::function<bool(const CheckpointVote&)>& usable = {},
        const std::function<bool(const CheckpointVote&)>& priority = {}) const;
    void Remove(const uint256& hash);
    void RemoveObsolete(const State& state);
    void Prune(uint64_t current_epoch);
    void Clear();
    size_t Size() const;
    size_t DynamicMemoryUsage() const;
    PoolStats GetStats() const;

private:
    struct Entry {
        CheckpointVote vote;
        size_t serialized_size{0};
        uint64_t sequence{0};
        CAmount new_checkpoint_weight{0};
    };

    using Votes = std::map<uint256, Entry>;
    bool Fits(size_t size) const EXCLUSIVE_LOCKS_REQUIRED(m_mutex);
    Votes::const_iterator FindEviction(size_t size, CAmount weight) const EXCLUSIVE_LOCKS_REQUIRED(m_mutex);
    mutable CCriticalSection m_mutex;
    Votes m_votes GUARDED_BY(m_mutex);
    std::map<COutPoint, uint256> m_by_bond GUARDED_BY(m_mutex);
    size_t m_bytes GUARDED_BY(m_mutex){0};
    uint64_t m_next_sequence GUARDED_BY(m_mutex){0};
};

VotePool& GetVotePool();

class VoteEvidencePool {
public:
    VotePoolResult Add(const VoteEquivocationEvidence& evidence);
    bool Get(const uint256& hash, VoteEquivocationEvidence& evidence) const;
    bool Exists(const uint256& hash) const;
    std::vector<VoteEquivocationEvidence> GetEvidence(size_t maximum) const;
    void Remove(const uint256& hash);
    void Clear();
    size_t Size() const;
    PoolStats GetStats() const;

private:
    struct Entry {
        VoteEquivocationEvidence evidence;
        size_t serialized_size{0};
    };

    mutable CCriticalSection m_mutex;
    std::map<uint256, Entry> m_evidence GUARDED_BY(m_mutex);
    size_t m_bytes GUARDED_BY(m_mutex){0};
};

VoteEvidencePool& GetVoteEvidencePool();

class BlockAuthorizationPool {
public:
    VotePoolResult Add(const BlockAuthorization& authorization,
                       BlockEquivocationEvidence* detected = nullptr);
    bool IsConflicted(const COutPoint& outpoint, uint64_t slot) const;
    void Prune(uint64_t minimum_slot);
    void Clear();
    size_t Size() const;

private:
    using Key = std::pair<COutPoint, uint64_t>;
    mutable CCriticalSection m_mutex;
    std::map<Key, BlockAuthorization> m_authorizations GUARDED_BY(m_mutex);
    std::set<Key> m_conflicted GUARDED_BY(m_mutex);
};

BlockAuthorizationPool& GetBlockAuthorizationPool();

class BlockEvidencePool {
public:
    VotePoolResult Add(const BlockEquivocationEvidence& evidence);
    bool Get(const uint256& hash, BlockEquivocationEvidence& evidence) const;
    bool Exists(const uint256& hash) const;
    std::vector<BlockEquivocationEvidence> GetEvidence(size_t maximum) const;
    void Remove(const uint256& hash);
    void Clear();
    size_t Size() const;
    PoolStats GetStats() const;

private:
    struct Entry {
        BlockEquivocationEvidence evidence;
        size_t serialized_size{0};
    };
    mutable CCriticalSection m_mutex;
    std::map<uint256, Entry> m_evidence GUARDED_BY(m_mutex);
    size_t m_bytes GUARDED_BY(m_mutex){0};
};

BlockEvidencePool& GetBlockEvidencePool();

} // namespace pos

#endif // VERGE_POS_VOTEPOOL_H
