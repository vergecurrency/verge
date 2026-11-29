// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <index/posutxo.h>

#include <coins.h>
#include <consensus/params.h>
#include <core_io.h>
#include <dbwrapper.h>
#include <hash.h>
#include <memusage.h>
#include <pos/stake.h>
#include <script/pq.h>
#include <shutdown.h>
#include <univalue.h>
#include <util/system.h>

#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

std::unique_ptr<PoSUTXOIndex> g_posutxoindex;

namespace {
constexpr int INDEX_FORMAT = 1;
constexpr size_t INDEX_CACHE_BYTES = 2 * 1024 * 1024;
constexpr char HEADER_KEY = 'S';
constexpr char UNLOCK_KEY = 'U';

struct Balance {
    uint64_t count{0};
    CAmount amount{0};
    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    void SerializationOp(Stream& s, Operation ser_action) { READWRITE(count, amount); }

    bool Valid() const { return MoneyRange(amount) && (count != 0 || amount == 0); }
    void Adjust(CAmount value, bool add)
    {
        if (!MoneyRange(value) || (add && (count == UINT64_MAX || value > MAX_MONEY - amount)) ||
            (!add && (count == 0 || value > amount))) {
            throw std::runtime_error("invalid aggregate balance");
        }
        if (add) { ++count; amount += value; }
        else { --count; amount -= value; }
    }
    void Combine(const Balance& other)
    {
        if (!other.Valid() || other.count > UINT64_MAX - count || other.amount > MAX_MONEY - amount) {
            throw std::runtime_error("invalid aggregate sum");
        }
        count += other.count;
        amount += other.amount;
    }
    UniValue JSON() const
    {
        UniValue result(UniValue::VOBJ);
        result.pushKV("count", count);
        result.pushKV("amount", ValueFromAmount(amount));
        return result;
    }
};

struct Totals {
    Balance legacy_other, pq_payments, bonds, unbonds;
    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    void SerializationOp(Stream& s, Operation ser_action)
    {
        READWRITE(legacy_other, pq_payments, bonds, unbonds);
    }
    Balance Sum() const
    {
        Balance result;
        for (const auto* value : {&legacy_other, &pq_payments, &bonds, &unbonds}) result.Combine(*value);
        return result;
    }
};

struct Header {
    int format{INDEX_FORMAT};
    uint256 rules, block;
    Totals totals;
    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    void SerializationOp(Stream& s, Operation ser_action) { READWRITE(format, rules, block, totals); }
};
} // namespace

struct PoSUTXOIndex::Impl {
    fs::path path;
    Consensus::Params params;
    size_t limit;
    std::unique_ptr<CDBWrapper> db;
    Header header;
    uint256 persisted;
    std::map<uint64_t, Balance> unlocks;
    std::set<uint64_t> dirty;
    bool ready{false}, loaded_checkpoint{false};
    std::string error;
    uint256 cached_tip;
    int cached_height{-1};
    UniValue cached;

    Impl(const fs::path& path_in, const Consensus::Params& params_in, size_t limit_in)
        : path(path_in), params(params_in), limit(limit_in)
    {
        CHashWriter rules(SER_GETHASH, 0);
        rules << INDEX_FORMAT << params.hashGenesisBlock << params.nPoSNetworkId
              << params.nPoSBondRulesHeight << params.fPoSPostQuantum << params.nPoSUnbondingBlocks;
        header.rules = rules.GetHash();
    }

    void Fail(const char* reason)
    {
        ready = false;
        error = reason;
        unlocks.clear();
        dirty.clear();
        cached = UniValue();
        LogPrintf("PoS UTXO index unavailable: %s; consensus and wallet operation are unchanged\n", reason);
    }

    void Adjust(const Coin& coin, bool add, bool mark_dirty)
    {
        if (coin.IsSpent()) return;
        pos::BondData bond;
        pos::UnbondData unbond;
        const bool bond_rules = params.ArePoSBondRulesActive(coin.nHeight);
        if (bond_rules && pos::ParseBondScript(coin.out.scriptPubKey, bond)) {
            header.totals.bonds.Adjust(coin.out.nValue, add);
        } else if (bond_rules && pos::ParseUnbondScript(coin.out.scriptPubKey, unbond)) {
            const uint64_t height = pos::GetUnbondUnlockHeight(unbond, coin.nHeight, params.nPoSUnbondingBlocks);
            auto it = unlocks.find(height);
            if (it == unlocks.end()) {
                if (!add || unlocks.size() >= limit) throw std::runtime_error("unlock bucket limit exceeded");
                it = unlocks.emplace(height, Balance()).first;
            }
            it->second.Adjust(coin.out.nValue, add);
            if (it->second.count == 0) unlocks.erase(it);
            header.totals.unbonds.Adjust(coin.out.nValue, add);
            if (mark_dirty) {
                if (dirty.size() >= limit * 2 && dirty.count(height) == 0) {
                    throw std::runtime_error("dirty bucket limit exceeded");
                }
                dirty.insert(height);
            }
        } else if (params.ArePQRulesActive(coin.nHeight) && coin.out.scriptPubKey.size() == 35 &&
                   IsPQOutputScript(coin.out.scriptPubKey)) {
            header.totals.pq_payments.Adjust(coin.out.nValue, add);
        } else {
            header.totals.legacy_other.Adjust(coin.out.nValue, add);
        }
    }

    bool Load(const uint256& block)
    {
        Header stored;
        if (!db->Read(HEADER_KEY, stored) || stored.format != INDEX_FORMAT ||
            stored.rules != header.rules || stored.block != block) return false;
        stored.totals.Sum();
        std::unique_ptr<CDBIterator> it(db->NewIterator());
        Balance sum;
        for (it->Seek(UNLOCK_KEY); it->Valid(); it->Next()) {
            std::pair<char, uint64_t> key;
            Balance balance;
            if (!it->GetKey(key)) return false;
            if (key.first != UNLOCK_KEY) break;
            if (key.second == 0 || !it->GetValue(balance) || balance.count == 0 || balance.amount <= 0 || !balance.Valid() ||
                unlocks.size() >= limit || !unlocks.emplace(key.second, balance).second) return false;
            sum.Combine(balance);
        }
        if (sum.count != stored.totals.unbonds.count || sum.amount != stored.totals.unbonds.amount) return false;
        header = stored;
        persisted = block;
        loaded_checkpoint = true;
        return true;
    }

    void Save()
    {
        CDBBatch batch(*db);
        for (uint64_t height : dirty) {
            const auto it = unlocks.find(height);
            const auto key = std::make_pair(UNLOCK_KEY, height);
            if (it == unlocks.end()) batch.Erase(key);
            else batch.Write(key, it->second);
        }
        batch.Write(HEADER_KEY, header);
        if (!db->WriteBatch(batch, true)) throw std::runtime_error("checkpoint write failed");
        dirty.clear();
        persisted = header.block;
    }
};

PoSUTXOIndex::PoSUTXOIndex(const fs::path& path, const Consensus::Params& params, size_t max_buckets)
    : m_impl(new Impl(path, params, max_buckets)) {}
PoSUTXOIndex::~PoSUTXOIndex() = default;

bool PoSUTXOIndex::Initialize(const CCoinsView& coins)
{
    auto& impl = *m_impl;
    try {
        impl.db.reset(new CDBWrapper(impl.path, INDEX_CACHE_BYTES));
        try {
            if (impl.Load(coins.GetBestBlock())) {
                impl.ready = true;
                LogPrintf("PoS UTXO index loaded matching aggregate checkpoint\n");
                return true;
            }
        } catch (const std::exception&) {
            // An invalid or incompatible derived checkpoint is rebuilt, never trusted.
        }
        impl.header.totals = Totals();
        impl.unlocks.clear();
        LogPrintf("PoS UTXO index rebuilding aggregates from current chainstate\n");
        if (!coins.ForEachCoin([&](const COutPoint&, const Coin& coin) {
                if (ShutdownRequested()) return false;
                impl.Adjust(coin, true, false);
                return true;
            })) throw std::runtime_error("chainstate scan interrupted");
        impl.header.totals.Sum();
        impl.header.block = coins.GetBestBlock();
        // Only this optional index is replaced. No block, chainstate or wallet file is changed.
        impl.db.reset();
        impl.db.reset(new CDBWrapper(impl.path, INDEX_CACHE_BYTES, false, true));
        for (const auto& bucket : impl.unlocks) impl.dirty.insert(bucket.first);
        impl.Save();
        impl.ready = true;
        return true;
    } catch (const std::exception& exception) {
        impl.Fail(exception.what());
        return false;
    }
}

void PoSUTXOIndex::Apply(const CCoinsViewCache& next, const CCoinsView& parent)
{
    auto& impl = *m_impl;
    if (!impl.ready) return;
    try {
        if (parent.GetBestBlock() != impl.header.block) throw std::runtime_error("parent checkpoint mismatch");
        // Remove all old values before adding replacements, avoiding temporary
        // over-counting of balances moved between buckets in the same block.
        for (const auto& item : next.GetCacheMap()) {
            if (!(item.second.flags & CCoinsCacheEntry::DIRTY) || (item.second.flags & CCoinsCacheEntry::FRESH)) continue;
            Coin previous;
            if (parent.GetCoin(item.first, previous)) impl.Adjust(previous, false, true);
        }
        for (const auto& item : next.GetCacheMap()) {
            if (item.second.flags & CCoinsCacheEntry::DIRTY) impl.Adjust(item.second.coin, true, true);
        }
        impl.header.totals.Sum();
        impl.header.block = next.GetBestBlock();
        impl.cached = UniValue();
    } catch (const std::exception& exception) {
        impl.Fail(exception.what());
    }
}

void PoSUTXOIndex::Commit(const uint256& durable_block)
{
    auto& impl = *m_impl;
    if (!impl.ready || impl.header.block != durable_block) return;
    try { impl.Save(); }
    catch (const std::exception& exception) { impl.Fail(exception.what()); }
}

UniValue PoSUTXOIndex::GetInfo(int height, const uint256& tip)
{
    auto& impl = *m_impl;
    UniValue result(UniValue::VOBJ);
    const bool synced = impl.ready && impl.header.block == tip;
    result.pushKV("enabled", true);
    result.pushKV("available", synced);
    result.pushKV("bestblockhash", impl.header.block.GetHex());
    result.pushKV("persisted_block_hash", impl.persisted.GetHex());
    result.pushKV("loaded_checkpoint", impl.loaded_checkpoint);
    result.pushKV("unlock_buckets", static_cast<uint64_t>(impl.unlocks.size()));
    result.pushKV("max_unlock_buckets", static_cast<uint64_t>(impl.limit));
    result.pushKV("db_cache_limit_bytes", static_cast<uint64_t>(INDEX_CACHE_BYTES));
    result.pushKV("aggregate_heap_bytes", static_cast<uint64_t>(
        memusage::DynamicUsage(impl.unlocks) + memusage::DynamicUsage(impl.dirty)));
    if (!synced) {
        result.pushKV("status", impl.error.empty() ? "catching_up" : "unavailable");
        if (!impl.error.empty()) result.pushKV("error", impl.error);
        return result;
    }
    if (impl.cached.isNull() || impl.cached_tip != tip || impl.cached_height != height) {
        UniValue balances(UniValue::VOBJ);
        balances.pushKV("total", impl.header.totals.Sum().JSON());
        balances.pushKV("legacy_other", impl.header.totals.legacy_other.JSON());
        balances.pushKV("pq_payments", impl.header.totals.pq_payments.JSON());
        balances.pushKV("bonds", impl.header.totals.bonds.JSON());
        Balance locked, unlocked;
        for (const auto& bucket : impl.unlocks) {
            (bucket.first > static_cast<uint64_t>(height) ? locked : unlocked).Combine(bucket.second);
        }
        balances.pushKV("unbonding_locked", locked.JSON());
        balances.pushKV("unbonding_unlocked", unlocked.JSON());
        impl.cached = balances;
        impl.cached_tip = tip;
        impl.cached_height = height;
    }
    result.pushKV("status", "ready");
    result.pushKV("height", height);
    result.pushKV("balances", impl.cached);
    return result;
}
