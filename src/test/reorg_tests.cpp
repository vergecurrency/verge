// Copyright (c) 2026 Verge
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <chain.h>
#include <chainparams.h>
#include <test/setup_common.h>
#include <validation.h>

#include <boost/test/unit_test.hpp>

#include <vector>

namespace {
std::vector<CBlockIndex> MakeBranch(CBlockIndex* parent, size_t length)
{
    std::vector<CBlockIndex> blocks(length);
    for (size_t i = 0; i < length; ++i) {
        blocks[i].pprev = i ? &blocks[i - 1] : parent;
        blocks[i].nHeight = blocks[i].pprev ? blocks[i].pprev->nHeight + 1 : 0;
        blocks[i].BuildSkip();
    }
    return blocks;
}
}

BOOST_FIXTURE_TEST_SUITE(reorg_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(automatic_reorg_depth_boundary)
{
    auto chain = MakeBranch(nullptr, 302);
    const CBlockIndex* tip = &chain[300];
    BOOST_CHECK_EQUAL(MAX_AUTOMATIC_REORG_DEPTH, 6);
    auto within_limit = MakeBranch(&chain[300 - MAX_AUTOMATIC_REORG_DEPTH], 120);
    auto beyond_limit = MakeBranch(&chain[299 - MAX_AUTOMATIC_REORG_DEPTH], 10000);
    BOOST_CHECK(IsAutomaticReorgAllowed(tip, tip));
    BOOST_CHECK(IsAutomaticReorgAllowed(tip, &chain[301]));
    BOOST_CHECK(IsAutomaticReorgAllowed(tip, &within_limit.back()));
    BOOST_CHECK(!IsAutomaticReorgAllowed(tip, &beyond_limit.back()));
    BOOST_CHECK(!IsAutomaticReorgAllowed(&chain[301], &within_limit.back()));
    BOOST_CHECK(!IsAutomaticReorgAllowed(tip, nullptr));

    // A large advertised height or work score cannot override the local anchor.
    beyond_limit.back().nChainWork = arith_uint256(1) << 200;
    BOOST_CHECK(!IsAutomaticReorgAllowed(tip, &beyond_limit.back()));
}

BOOST_AUTO_TEST_CASE(bootstrap_extensions_and_short_chains)
{
    auto chain = MakeBranch(nullptr, 1001);
    auto fork = MakeBranch(&chain[0], 200);
    BOOST_CHECK(IsAutomaticReorgAllowed(nullptr, &chain.back()));
    BOOST_CHECK(IsAutomaticReorgAllowed(&chain[0], &chain.back()));
    BOOST_CHECK(IsAutomaticReorgAllowed(&chain[MAX_AUTOMATIC_REORG_DEPTH], &fork.back()));
    BOOST_CHECK(!IsAutomaticReorgAllowed(&chain[MAX_AUTOMATIC_REORG_DEPTH + 1], &fork.back()));
    BOOST_CHECK(IsAutomaticReorgAllowed(&chain[300], &chain.back()));
}

// Transition regression based on the report by Joyren Terken (https://github.com/DevCrazyCube).
BOOST_AUTO_TEST_CASE(pos_transition_respects_local_pow_protection)
{
    const int activation = 40;
    UpdatePoSActivationHeight(activation);
    auto chain = MakeBranch(nullptr, activation + 1);
    const CBlockIndex* early_tip = &chain[activation - 2];
    const CBlockIndex* last_pow = &chain[activation - 1];
    const int protected_height = early_tip->nHeight - MAX_AUTOMATIC_REORG_DEPTH;
    auto within_limit = MakeBranch(&chain[protected_height], MAX_AUTOMATIC_REORG_DEPTH + 2);
    auto beyond_limit = MakeBranch(&chain[protected_height - 1], MAX_AUTOMATIC_REORG_DEPTH + 3);
    chain[activation - 2].nChainWork = arith_uint256(100);
    chain[activation - 1].nChainWork = chain.back().nChainWork = arith_uint256(101);
    within_limit.back().nChainWork = early_tip->nChainWork;
    beyond_limit.back().nChainWork = arith_uint256(110);

    BOOST_CHECK(IsTransitionCandidateAllowed(nullptr, chain.back()));
    BOOST_CHECK(IsTransitionCandidateAllowed(early_tip, chain.back()));
    BOOST_CHECK(IsTransitionCandidateAllowed(early_tip, within_limit.back()));
    BOOST_CHECK(!IsTransitionCandidateAllowed(early_tip, beyond_limit.back()));
    BOOST_CHECK(IsTransitionCandidateAllowed(last_pow, beyond_limit.back()));

    within_limit.back().nChainWork = arith_uint256(99);
    BOOST_CHECK(!IsTransitionCandidateAllowed(early_tip, within_limit.back()));
    BOOST_CHECK(IsTransitionCandidateAllowed(last_pow, within_limit.back()));
}

BOOST_AUTO_TEST_CASE(pos_and_transition_candidates_use_finality)
{
    const int activation = Params().GetConsensus().nPoSActivationHeight;
    BOOST_REQUIRE(activation > 0);
    CBlockIndex last_pow;
    last_pow.nHeight = activation - 1;
    CBlockIndex first_pos;
    first_pos.nHeight = activation;
    CBlockIndex alternative_pos;
    alternative_pos.nHeight = activation;
    // No common ancestor: the PoW helper must defer these decisions to PoS validation.
    BOOST_CHECK(IsAutomaticReorgAllowed(&last_pow, &first_pos));
    BOOST_CHECK(IsAutomaticReorgAllowed(&first_pos, &alternative_pos));
    BOOST_CHECK(IsAutomaticReorgAllowed(&first_pos, &last_pow));
    BOOST_CHECK(!IsAutomaticReorgAllowed(&first_pos, nullptr));
}

BOOST_AUTO_TEST_SUITE_END()
