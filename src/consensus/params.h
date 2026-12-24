// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2017 The Bitcoin Core developers
// Copyright (c) 2018-2025 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef VERGE_CONSENSUS_PARAMS_H
#define VERGE_CONSENSUS_PARAMS_H

#include <uint256.h>
#include <limits>
#include <map>
#include <string>

namespace Consensus {

enum DeploymentPos
{
    DEPLOYMENT_TESTDUMMY,
    DEPLOYMENT_CSV, // Deployment of BIP68, BIP112, and BIP113.
    DEPLOYMENT_SEGWIT, // Deployment of BIP141, BIP143, and BIP147.
    // NOTE: Also add new deployments to VersionBitsDeploymentInfo in versionbits.cpp
    MAX_VERSION_BITS_DEPLOYMENTS
};

/**
 * Struct for each individual consensus rule change using BIP9.
 */
struct BIP9Deployment {
    /** Bit position to select the particular bit in nVersion. */
    int bit;
    /** Start MedianTime for version bits miner confirmation. Can be a date in the past */
    int64_t nStartTime;
    /** Timeout/expiry MedianTime for the deployment attempt. */
    int64_t nTimeout;

    /** Constant for nTimeout very far in the future. */
    static constexpr int64_t NO_TIMEOUT = std::numeric_limits<int64_t>::max();

    /** Special value for nStartTime indicating that the deployment is always active.
     *  This is useful for testing, as it means tests don't need to deal with the activation
     *  process (which takes at least 3 BIP9 intervals). Only tests that specifically test the
     *  behaviour during activation cannot use this. */
    static constexpr int64_t ALWAYS_ACTIVE = -1;
};

/**
 * Parameters that influence chain consensus.
 */
struct Params {
    uint256 hashGenesisBlock;
    int nSubsidyHalvingInterval;
    /** Block height and hash at which BIP34 becomes active */
    int BIP34Height;
    /** Block height at which BIP65 becomes active */
    int BIP65Height;
    /** Block height at which BIP66 becomes active */
    int BIP66Height;
    /** Block height at which Multi Algo becomes active */
    int MULTI_ALGO_SWITCH_BLOCK;
    /** Block height at which stealth blocks becomes active */
    int STEALTH_TX_SWITCH_BLOCK;
    /* Block height at which has been manifested to not reuse mining algos more than 5 times in a row */
    int FlexibleMiningAlgorithms;
    /** Block height at which VERGE was forked into VERGE v3 */
    int ForkHeight;
    int CLOCK_DRIFT_FORK;

    /** Proof-of-stake activation and consensus parameters. */
    uint32_t nPoSNetworkId;
    int nPoSBondRulesHeight;
    int nPQSingleAnyoneCanPayHeight{std::numeric_limits<int>::max()};
    int nPoSActivationHeight;
    int64_t nPoSMinStake;
    uint32_t nPoSStakeMaturity;
    uint32_t nPoSSlotSeconds;
    uint32_t nPoSEpochSlots;
    uint32_t nPoSSnapshotDelayEpochs;
    uint32_t nPoSUnbondingBlocks;
    int nPoSTrustedCheckpointHeight;
    uint256 hashPoSTrustedCheckpoint;

    bool IsPoSActive(int height) const { return height >= nPoSActivationHeight; }
    bool ArePoSBondRulesActive(int height) const { return height >= nPoSBondRulesHeight; }
    bool ArePQRulesActive(int height) const { return ArePoSBondRulesActive(height); }
    bool IsPQSingleAnyoneCanPayActive(int height) const { return ArePQRulesActive(height) && height >= nPQSingleAnyoneCanPayHeight; }


    /**
     * Minimum blocks including miner confirmation of the total of 2016 blocks in a retargeting period,
     * (nPowTargetTimespan / nPowTargetSpacing) which is also used for BIP9 deployments.
     * Examples: 1916 for 95%, 1512 for testchains.
     */
    uint32_t nRuleChangeActivationThreshold;
    uint32_t nMinerConfirmationWindow;
    BIP9Deployment vDeployments[MAX_VERSION_BITS_DEPLOYMENTS];
    /** Proof of work parameters */
    uint256 powLimit;
    bool fPowAllowMinDifficultyBlocks;
    bool fPowNoRetargeting;
    int64_t nPowTargetSpacing;
    int64_t nPowTargetTimespan;
    int64_t DifficultyAdjustmentInterval() const { return nPowTargetTimespan / nPowTargetSpacing; }
    uint256 nMinimumChainWork;
    uint256 defaultAssumeValid;

    /** Optional fixed pre-PoS subsidy; zero preserves the historical schedule. */
    int64_t nFixedPoWSubsidy{0};

};
} // namespace Consensus

#endif // VERGE_CONSENSUS_PARAMS_H
