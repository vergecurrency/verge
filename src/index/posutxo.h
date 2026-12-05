// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef VERGE_INDEX_POSUTXO_H
#define VERGE_INDEX_POSUTXO_H

#include <fs.h>
#include <uint256.h>

#include <cstddef>
#include <memory>

class CCoinsView;
class CCoinsViewCache;
class UniValue;
namespace Consensus { struct Params; }

// Optional, derived accounting only. All access is serialized by cs_main.
// Incremental checkpoints are committed only when their hash matches durable
// chainstate. Mismatched checkpoints are rebuilt, never used for consensus.
class PoSUTXOIndex {
    struct Impl;
    std::unique_ptr<Impl> m_impl;
public:
    PoSUTXOIndex(const fs::path& path, const Consensus::Params& params,
                 size_t max_buckets = 100000);
    ~PoSUTXOIndex();
    bool Initialize(const CCoinsView& coins);
    void Apply(const CCoinsViewCache& next, const CCoinsView& parent);
    void Commit(const uint256& durable_block);
    UniValue GetInfo(int height, const uint256& tip);
};

extern std::unique_ptr<PoSUTXOIndex> g_posutxoindex;

#endif // VERGE_INDEX_POSUTXO_H
