// Copyright (c) 2009-2017 The Bitcoin Core developers
// Copyright (c) 2018-2025 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef VERGE_RPC_BLOCKCHAIN_H
#define VERGE_RPC_BLOCKCHAIN_H

#include <amount.h>

/** Monitoring only: flag projected stake at PoS activation below this amount. Zero disables it. */
extern CAmount g_pos_low_stake_warning;

class CBlock;
class CBlockIndex;
class UniValue;

// static const CBlockIndex* GetLastBlockIndex4Algo(const CBlockIndex* pindex, int algo);

/**
 * Get the difficulty of the net wrt to the given block index, or the chain tip if
 * not provided.
 *
 * @return A floating point number that is a multiple of the main net minimum
 * difficulty (4295032833 hashes).
 */
double GetDifficulty(const CBlockIndex* blockindex);
double GetDifficulty(int algo);
/** Callback for when block tip changed. */
void RPCNotifyBlockChange(bool ibd, const CBlockIndex *);

/** Block description to JSON */
UniValue blockToJSON(const CBlock& block, const CBlockIndex* tip, const CBlockIndex* blockindex, bool txDetails = false);

/** Mempool information to JSON */
UniValue mempoolInfoToJSON();

/** Mempool to JSON */
UniValue mempoolToJSON(bool fVerbose = false);

/** Block header to JSON */
UniValue blockheaderToJSON(const CBlockIndex* tip, const CBlockIndex* blockindex);


CBlockIndex* GetLastBlockIndex4Algo(CBlockIndex* pindex, int algo);


#endif
