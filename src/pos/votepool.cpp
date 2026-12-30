// Copyright (c) 2026 Verge
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <pos/votepool.h>

#include <pos/state.h>
#include <serialize.h>

#include <algorithm>

namespace pos {

VotePool& GetVotePool()
{
    static VotePool pool;
    return pool;
}

VoteEvidencePool& GetVoteEvidencePool()
{
    static VoteEvidencePool pool;
    return pool;
}

BlockAuthorizationPool& GetBlockAuthorizationPool()
{
    static BlockAuthorizationPool pool;
    return pool;
}

BlockEvidencePool& GetBlockEvidencePool()
{
    static BlockEvidencePool pool;
    return pool;
}

CAmount NewCheckpointWeight(const State& state, const CheckpointVote& vote)
{
    const auto& latest = state.LatestVotes();
    const auto previous = latest.find(vote.bond_outpoint);
    if (previous != latest.end() &&
        previous->second.source_epoch == vote.source_epoch &&
        previous->second.source_checkpoint_root == vote.source_checkpoint_root &&
        previous->second.target_epoch == vote.target_epoch &&
        previous->second.target_checkpoint_root == vote.target_checkpoint_root) return 0;
    if (state.FindJustified(vote.target_epoch)) return 0;
    const Checkpoint* source = state.FindJustified(vote.source_epoch);
    const Checkpoint* target = state.FindCheckpoint(vote.target_epoch);
    if (!source || source->root != vote.source_checkpoint_root ||
        !target || target->root != vote.target_checkpoint_root) return 0;
    return state.GetVoteWeight(vote);
}

bool VotePool::Fits(size_t size) const
{
    return m_votes.size() < MAX_VOTE_POOL_ENTRIES && size <= MAX_VOTE_POOL_BYTES - m_bytes;
}

VotePool::Votes::const_iterator VotePool::FindEviction(size_t size, CAmount weight) const
{
    auto victim = m_votes.end();
    if (weight <= 0 || size > MAX_VOTE_POOL_BYTES) return victim;
    for (auto it = m_votes.begin(); it != m_votes.end(); ++it) {
        const Entry& entry = it->second;
        if (entry.new_checkpoint_weight >= weight ||
            size > MAX_VOTE_POOL_BYTES - m_bytes + entry.serialized_size) continue;
        if (victim == m_votes.end() ||
            entry.new_checkpoint_weight < victim->second.new_checkpoint_weight ||
            (entry.new_checkpoint_weight == victim->second.new_checkpoint_weight &&
             entry.sequence > victim->second.sequence)) victim = it;
    }
    return victim;
}

VotePoolResult VotePool::Add(const CheckpointVote& vote,
                             VoteEquivocationEvidence* detected, CAmount new_checkpoint_weight)
{
    const uint256 hash = GetVoteSigningHash(vote);
    const size_t serialized_size = GetSerializeSize(vote, SER_NETWORK, 0);
    LOCK(m_mutex);
    if (m_votes.count(hash) != 0) return VotePoolResult::DUPLICATE;

    const auto by_bond = m_by_bond.find(vote.bond_outpoint);
    if (by_bond != m_by_bond.end()) {
        const auto current = m_votes.find(by_bond->second);
        if (current != m_votes.end()) {
            const CheckpointVote& previous = current->second.vote;
            VoteEquivocationEvidence evidence;
            evidence.version = vote.version;
            evidence.first = previous;
            evidence.second = vote;
            if (GetVoteSigningHash(evidence.second) <
                GetVoteSigningHash(evidence.first)) {
                std::swap(evidence.first, evidence.second);
            }
            if (CheckStructure(evidence) == StructureError::NONE) {
                if (detected != nullptr) *detected = evidence;
                return VotePoolResult::CONFLICT;
            }
            if (vote.target_epoch < previous.target_epoch ||
                (vote.target_epoch == previous.target_epoch &&
                 vote.head_slot <= previous.head_slot)) {
                return VotePoolResult::STALE;
            }
            if (vote.target_epoch == previous.target_epoch &&
                (vote.target_checkpoint_root != previous.target_checkpoint_root ||
                 vote.source_checkpoint_root != previous.source_checkpoint_root)) {
                return VotePoolResult::CONFLICT;
            }
            const size_t remaining = m_bytes - current->second.serialized_size;
            if (serialized_size > MAX_VOTE_POOL_BYTES - remaining) {
                return VotePoolResult::FULL;
            }
            // Allocate before removing the old vote, preserving it on failure.
            m_votes.emplace(hash, Entry{vote, serialized_size, current->second.sequence, new_checkpoint_weight});
            by_bond->second = hash;
            m_bytes = remaining + serialized_size;
            m_votes.erase(current);
            return VotePoolResult::REPLACED;
        }
        if (m_bytes + serialized_size > MAX_VOTE_POOL_BYTES) {
            return VotePoolResult::FULL;
        }
        m_votes.emplace(hash, Entry{vote, serialized_size, m_next_sequence++, new_checkpoint_weight});
        by_bond->second = hash;
        m_bytes += serialized_size;
        return VotePoolResult::REPLACED;
    }

    auto victim = m_votes.cend();
    if (!Fits(serialized_size)) {
        victim = FindEviction(serialized_size, new_checkpoint_weight);
        if (victim == m_votes.end()) return VotePoolResult::FULL;
    }
    const auto inserted = m_votes.emplace(hash, Entry{vote, serialized_size, m_next_sequence++, new_checkpoint_weight});
    try {
        m_by_bond.emplace(vote.bond_outpoint, hash);
    } catch (...) {
        m_votes.erase(inserted.first);
        throw;
    }
    if (victim != m_votes.end()) {
        m_bytes -= victim->second.serialized_size;
        m_by_bond.erase(victim->second.vote.bond_outpoint);
        m_votes.erase(victim);
    }
    m_bytes += serialized_size;
    return VotePoolResult::ADDED;
}

bool VotePool::Get(const uint256& hash, CheckpointVote& vote) const
{
    LOCK(m_mutex);
    const auto it = m_votes.find(hash);
    if (it == m_votes.end()) return false;
    vote = it->second.vote;
    return true;
}

bool VotePool::Exists(const uint256& hash) const
{
    LOCK(m_mutex);
    return m_votes.count(hash) != 0;
}

bool VotePool::GetForBond(const COutPoint& bond, CheckpointVote& vote) const
{
    LOCK(m_mutex);
    const auto by_bond = m_by_bond.find(bond);
    if (by_bond == m_by_bond.end()) return false;
    const auto found = m_votes.find(by_bond->second);
    if (found == m_votes.end()) return false;
    vote = found->second.vote;
    return true;
}

bool VotePool::HasCapacity(size_t serialized_size, CAmount new_checkpoint_weight) const
{
    LOCK(m_mutex);
    return Fits(serialized_size) || FindEviction(serialized_size, new_checkpoint_weight) != m_votes.end();
}

std::vector<CheckpointVote> VotePool::GetVotes(size_t maximum,
    const std::function<bool(const CheckpointVote&)>& usable,
    const std::function<bool(const CheckpointVote&)>& priority) const
{
    if (maximum == 0) return {};
    std::vector<Entry> candidates;
    {
        LOCK(m_mutex);
        candidates.reserve(m_votes.size());
        for (const auto& item : m_votes) candidates.push_back(item.second);
    }
    // Replacements retain their position. Repeated head updates cannot jump
    // ahead of another bond that is still waiting for its first inclusion.
    std::sort(candidates.begin(), candidates.end(), [](const Entry& a, const Entry& b) {
        return a.sequence < b.sequence;
    });
    if (priority) {
        std::stable_partition(candidates.begin(), candidates.end(),
            [&](const Entry& entry) { return priority(entry.vote); });
    }
    std::vector<CheckpointVote> result;
    result.reserve(std::min(maximum, candidates.size()));
    for (const auto& entry : candidates) {
        if (result.size() == maximum) break;
        const auto& vote = entry.vote;
        if (!usable || usable(vote)) result.push_back(vote);
    }
    std::sort(result.begin(), result.end(), [](const CheckpointVote& a,
                                               const CheckpointVote& b) {
        if (a.bond_outpoint != b.bond_outpoint) {
            return a.bond_outpoint < b.bond_outpoint;
        }
        return GetVoteSigningHash(a) < GetVoteSigningHash(b);
    });
    return result;
}

void VotePool::Remove(const uint256& hash)
{
    LOCK(m_mutex);
    const auto it = m_votes.find(hash);
    if (it == m_votes.end()) return;
    m_by_bond.erase(it->second.vote.bond_outpoint);
    m_bytes -= it->second.serialized_size;
    m_votes.erase(it);
}

void VotePool::RemoveObsolete(const State& state)
{
    LOCK(m_mutex);
    for (auto it = m_votes.begin(); it != m_votes.end();) {
        if (state.CanApplyVote(it->second.vote)) {
            it->second.new_checkpoint_weight = NewCheckpointWeight(state, it->second.vote);
            ++it;
            continue;
        }
        m_by_bond.erase(it->second.vote.bond_outpoint);
        m_bytes -= it->second.serialized_size;
        it = m_votes.erase(it);
    }
}

void VotePool::Prune(uint64_t current_epoch)
{
    LOCK(m_mutex);
    for (auto it = m_votes.begin(); it != m_votes.end();) {
        const uint64_t target = it->second.vote.target_epoch;
        if (target <= current_epoch && current_epoch - target > VOTE_POOL_EPOCH_TTL) {
            m_by_bond.erase(it->second.vote.bond_outpoint);
            m_bytes -= it->second.serialized_size;
            it = m_votes.erase(it);
        } else {
            ++it;
        }
    }
}

void VotePool::Clear()
{
    LOCK(m_mutex);
    m_votes.clear();
    m_by_bond.clear();
    m_bytes = 0;
    m_next_sequence = 0;
}

size_t VotePool::Size() const
{
    LOCK(m_mutex);
    return m_votes.size();
}

size_t VotePool::DynamicMemoryUsage() const
{
    LOCK(m_mutex);
    return m_bytes;
}

PoolStats VotePool::GetStats() const
{
    LOCK(m_mutex);
    return {m_votes.size(), m_bytes};
}

VotePoolResult VoteEvidencePool::Add(
    const VoteEquivocationEvidence& evidence)
{
    const uint256 hash = GetVoteEvidenceId(evidence);
    const size_t serialized_size = GetSerializeSize(evidence, SER_NETWORK, 0);
    LOCK(m_mutex);
    if (m_evidence.count(hash) != 0) return VotePoolResult::DUPLICATE;
    if (m_evidence.size() >= MAX_VOTE_EVIDENCE_POOL_ENTRIES ||
        m_bytes + serialized_size > MAX_VOTE_EVIDENCE_POOL_BYTES) {
        return VotePoolResult::FULL;
    }
    m_evidence.emplace(hash, Entry{evidence, serialized_size});
    m_bytes += serialized_size;
    return VotePoolResult::ADDED;
}

bool VoteEvidencePool::Get(const uint256& hash,
                           VoteEquivocationEvidence& evidence) const
{
    LOCK(m_mutex);
    const auto it = m_evidence.find(hash);
    if (it == m_evidence.end()) return false;
    evidence = it->second.evidence;
    return true;
}

bool VoteEvidencePool::Exists(const uint256& hash) const
{
    LOCK(m_mutex);
    return m_evidence.count(hash) != 0;
}

std::vector<VoteEquivocationEvidence> VoteEvidencePool::GetEvidence(
    size_t maximum) const
{
    LOCK(m_mutex);
    std::vector<VoteEquivocationEvidence> result;
    result.reserve(std::min(maximum, m_evidence.size()));
    for (const auto& item : m_evidence) {
        if (result.size() == maximum) break;
        result.push_back(item.second.evidence);
    }
    return result;
}

void VoteEvidencePool::Remove(const uint256& hash)
{
    LOCK(m_mutex);
    const auto it = m_evidence.find(hash);
    if (it == m_evidence.end()) return;
    m_bytes -= it->second.serialized_size;
    m_evidence.erase(it);
}

void VoteEvidencePool::Clear()
{
    LOCK(m_mutex);
    m_evidence.clear();
    m_bytes = 0;
}

size_t VoteEvidencePool::Size() const
{
    LOCK(m_mutex);
    return m_evidence.size();
}

PoolStats VoteEvidencePool::GetStats() const
{
    LOCK(m_mutex);
    return {m_evidence.size(), m_bytes};
}

VotePoolResult BlockAuthorizationPool::Add(
    const BlockAuthorization& authorization,
    BlockEquivocationEvidence* detected)
{
    if (CheckStructure(authorization) != StructureError::NONE) {
        return VotePoolResult::STALE;
    }
    const Key key{authorization.bond_outpoint, authorization.slot};
    LOCK(m_mutex);
    const auto current = m_authorizations.find(key);
    if (current == m_authorizations.end()) {
        if (m_authorizations.size() >= MAX_BLOCK_AUTHORIZATION_POOL_ENTRIES) {
            return VotePoolResult::FULL;
        }
        m_authorizations.emplace(key, authorization);
        return VotePoolResult::ADDED;
    }
    if (GetBlockSigningHash(current->second) ==
        GetBlockSigningHash(authorization)) {
        return VotePoolResult::DUPLICATE;
    }

    BlockEquivocationEvidence evidence;
    evidence.version = authorization.version;
    evidence.first = current->second;
    evidence.second = authorization;
    if (GetBlockSigningHash(evidence.second) <
        GetBlockSigningHash(evidence.first)) {
        std::swap(evidence.first, evidence.second);
    }
    if (CheckStructure(evidence) != StructureError::NONE) {
        return VotePoolResult::STALE;
    }
    m_conflicted.insert(key);
    if (detected != nullptr) *detected = evidence;
    return VotePoolResult::CONFLICT;
}

bool BlockAuthorizationPool::IsConflicted(const COutPoint& outpoint,
                                          uint64_t slot) const
{
    LOCK(m_mutex);
    return m_conflicted.count(Key{outpoint, slot}) != 0;
}

void BlockAuthorizationPool::Prune(uint64_t minimum_slot)
{
    LOCK(m_mutex);
    for (auto it = m_authorizations.begin(); it != m_authorizations.end();) {
        if (it->first.second < minimum_slot) {
            m_conflicted.erase(it->first);
            it = m_authorizations.erase(it);
        } else {
            ++it;
        }
    }
}

void BlockAuthorizationPool::Clear()
{
    LOCK(m_mutex);
    m_authorizations.clear();
    m_conflicted.clear();
}

size_t BlockAuthorizationPool::Size() const
{
    LOCK(m_mutex);
    return m_authorizations.size();
}

VotePoolResult BlockEvidencePool::Add(
    const BlockEquivocationEvidence& evidence)
{
    if (CheckStructure(evidence) != StructureError::NONE) {
        return VotePoolResult::STALE;
    }
    const uint256 hash = GetBlockEvidenceId(evidence);
    const size_t serialized_size = GetSerializeSize(evidence, SER_NETWORK, 0);
    LOCK(m_mutex);
    if (m_evidence.count(hash) != 0) return VotePoolResult::DUPLICATE;
    if (m_evidence.size() >= MAX_BLOCK_EVIDENCE_POOL_ENTRIES ||
        m_bytes + serialized_size > MAX_BLOCK_EVIDENCE_POOL_BYTES) {
        return VotePoolResult::FULL;
    }
    m_evidence.emplace(hash, Entry{evidence, serialized_size});
    m_bytes += serialized_size;
    return VotePoolResult::ADDED;
}

bool BlockEvidencePool::Get(
    const uint256& hash, BlockEquivocationEvidence& evidence) const
{
    LOCK(m_mutex);
    const auto it = m_evidence.find(hash);
    if (it == m_evidence.end()) return false;
    evidence = it->second.evidence;
    return true;
}

bool BlockEvidencePool::Exists(const uint256& hash) const
{
    LOCK(m_mutex);
    return m_evidence.count(hash) != 0;
}

std::vector<BlockEquivocationEvidence> BlockEvidencePool::GetEvidence(
    size_t maximum) const
{
    LOCK(m_mutex);
    std::vector<BlockEquivocationEvidence> result;
    result.reserve(std::min(maximum, m_evidence.size()));
    for (const auto& item : m_evidence) {
        if (result.size() == maximum) break;
        result.push_back(item.second.evidence);
    }
    return result;
}

void BlockEvidencePool::Remove(const uint256& hash)
{
    LOCK(m_mutex);
    const auto it = m_evidence.find(hash);
    if (it == m_evidence.end()) return;
    m_bytes -= it->second.serialized_size;
    m_evidence.erase(it);
}

void BlockEvidencePool::Clear()
{
    LOCK(m_mutex);
    m_evidence.clear();
    m_bytes = 0;
}

size_t BlockEvidencePool::Size() const
{
    LOCK(m_mutex);
    return m_evidence.size();
}

PoolStats BlockEvidencePool::GetStats() const
{
    LOCK(m_mutex);
    return {m_evidence.size(), m_bytes};
}

} // namespace pos
