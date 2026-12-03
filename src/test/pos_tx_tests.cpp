// Copyright (c) 2026 Verge
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <chainparams.h>
#include <coins.h>
#include <consensus/tx_verify.h>
#include <consensus/validation.h>
#include <pos/crypto.h>
#include <pos/stake.h>
#include <pos/state.h>
#include <test/setup_common.h>

#include <boost/test/unit_test.hpp>

#include <cstring>

namespace {

struct PoSTxTestingSetup : BasicTestingSetup {
    PoSTxTestingSetup() : BasicTestingSetup(CBaseChainParams::REGTEST) {}
};

pos::BondData MakeBond()
{
    pos::BondData bond;
    unsigned char secret[32]{};
    secret[31] = 1;
    BOOST_REQUIRE(pos::GetSchnorrPublicKey(secret,
                                           bond.signing_public_key));
    bond.version = pos::HYBRID_POS_OBJECT_VERSION;
    bond.pq_signing_key_id = uint256S("03");
    bond.pq_reward_key_id = uint256S("01");
    bond.pq_withdrawal_key_id = uint256S("02");
    return bond;
}

COutPoint AddTestCoin(CCoinsViewCache& view, const CTxOut& output, int height,
                      bool coinbase = false, uint32_t discriminator = 1)
{
    CMutableTransaction source;
    source.nTime = discriminator;
    source.vout.push_back(output);
    const COutPoint outpoint(source.GetHash(), 0);
    view.AddCoin(outpoint, Coin(output, height, coinbase, source.nTime), false);
    return outpoint;
}

bool Check(const CMutableTransaction& tx, CValidationState& state,
           const CCoinsViewCache& view, int spend_height,
           const pos::State* pos_state = nullptr)
{
    CAmount fee = 0;
    return Consensus::CheckTxInputs(CTransaction(tx), state, view, spend_height,
                                    fee, Params().GetConsensus(), pos_state);
}

CTransactionRef MakeCoinbase()
{
    CMutableTransaction tx;
    tx.vin.resize(1);
    tx.vin[0].prevout.SetNull();
    tx.vout.emplace_back(0, CScript() << OP_TRUE);
    return MakeTransactionRef(tx);
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(pos_tx_tests, PoSTxTestingSetup)

BOOST_AUTO_TEST_CASE(enforce_bond_minimum_and_coinbase_maturity)
{
    const Consensus::Params& params = Params().GetConsensus();
    CCoinsView base;
    CCoinsViewCache view(&base);
    const CScript ordinary = CScript() << OP_TRUE;

    CMutableTransaction tx;
    tx.vin.resize(1);
    tx.vin[0].prevout = AddTestCoin(
        view, CTxOut(params.nPoSMinStake, ordinary), 100, false);
    tx.vout.emplace_back(params.nPoSMinStake - 1, pos::GetBondScript(MakeBond()));

    CValidationState state;
    BOOST_CHECK(!Check(tx, state, view, 1000));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-pos-bond-value");

    CCoinsView coinbase_base;
    CCoinsViewCache coinbase_view(&coinbase_base);
    tx.vin[0].prevout = AddTestCoin(
        coinbase_view, CTxOut(params.nPoSMinStake, ordinary), 800, true, 2);
    tx.vout[0].nValue = params.nPoSMinStake;

    CValidationState immature_state;
    BOOST_CHECK(!Check(tx, immature_state, coinbase_view, 1000));
    BOOST_CHECK_EQUAL(immature_state.GetRejectReason(),
                      "bad-pos-premature-coinbase-bond");

    CValidationState mature_state;
    BOOST_CHECK(Check(tx, mature_state, coinbase_view,
                      800 + params.nPoSStakeMaturity));
}

BOOST_AUTO_TEST_CASE(enforce_bond_outputs_without_spendable_inputs)
{
    Consensus::Params params = Params().GetConsensus();
    params.nPoSBondRulesHeight = 10;
    CMutableTransaction coinbase;
    coinbase.vin.resize(1);
    coinbase.vin[0].prevout.SetNull();
    coinbase.vout.emplace_back(params.nPoSMinStake - 1,
                               pos::GetBondScript(MakeBond()));

    CValidationState before_activation;
    BOOST_CHECK(Consensus::CheckPoSOutputs(
        CTransaction(coinbase), before_activation, 9, params));

    CValidationState active;
    BOOST_CHECK(!Consensus::CheckPoSOutputs(
        CTransaction(coinbase), active, 10, params));
    BOOST_CHECK_EQUAL(active.GetRejectReason(), "bad-pos-bond-value");

    coinbase.vout[0].scriptPubKey =
        CScript() << std::vector<unsigned char>{'V', 'P', 'B', 1, 2, 3}
                  << OP_DROP;
    CValidationState malformed;
    BOOST_CHECK(!Consensus::CheckPoSOutputs(
        CTransaction(coinbase), malformed, 10, params));
    BOOST_CHECK_EQUAL(malformed.GetRejectReason(),
                      "bad-pos-bond-encoding");
}

BOOST_AUTO_TEST_CASE(limit_bond_outputs_per_transaction)
{
    Consensus::Params params = Params().GetConsensus();
    params.nPoSBondRulesHeight = 1;
    CMutableTransaction tx;
    tx.vin.resize(1);
    tx.vin[0].prevout.SetNull();
    for (size_t i = 0; i < pos::MAX_BOND_OUTPUTS_PER_TRANSACTION + 1; ++i) {
        tx.vout.emplace_back(params.nPoSMinStake,
                             pos::GetBondScript(MakeBond()));
    }

    CValidationState state;
    BOOST_CHECK(!Consensus::CheckPoSOutputs(CTransaction(tx), state, 1,
                                            params));
    BOOST_CHECK_EQUAL(state.GetRejectReason(),
                      "bad-pos-too-many-bond-outputs");
}

BOOST_AUTO_TEST_CASE(require_canonical_unbond_transition)
{
    const Consensus::Params& params = Params().GetConsensus();
    const int spend_height = 50000;
    const CAmount principal = params.nPoSMinStake;
    const pos::BondData bond = MakeBond();

    CCoinsView base;
    CCoinsViewCache view(&base);
    CMutableTransaction tx;
    tx.vin.resize(1);
    tx.vin[0].prevout =
        AddTestCoin(view, CTxOut(principal, pos::GetBondScript(bond)), 1000);

    pos::UnbondData unbond;
    unbond.version = pos::HYBRID_POS_OBJECT_VERSION;
    unbond.unlock_height = spend_height + params.nPoSUnbondingBlocks;
    unbond.pq_withdrawal_key_id = bond.pq_withdrawal_key_id;
    tx.vout.emplace_back(principal, pos::GetUnbondScript(unbond));

    CValidationState valid_state;
    BOOST_CHECK(Check(tx, valid_state, view, spend_height));
    CValidationState delayed_state;
    BOOST_CHECK(Check(tx, delayed_state, view, spend_height + 400));

    tx.vout[0].nValue -= 1;
    CValidationState principal_state;
    BOOST_CHECK(!Check(tx, principal_state, view, spend_height));
    BOOST_CHECK_EQUAL(principal_state.GetRejectReason(),
                      "bad-pos-unbond-principal");

    tx.vout[0].nValue = principal;
    unbond.unlock_height += 1;
    tx.vout[0].scriptPubKey = pos::GetUnbondScript(unbond);
    CValidationState height_state;
    BOOST_CHECK(!Check(tx, height_state, view, spend_height));
    BOOST_CHECK_EQUAL(height_state.GetRejectReason(), "bad-pos-unbond-height");
}

BOOST_AUTO_TEST_CASE(delayed_unbond_keeps_full_confirmation_lock)
{
    const Consensus::Params& params = Params().GetConsensus();
    const int requested_height = 50000;
    const int confirmed_height = requested_height + 400;
    pos::UnbondData unbond;
    unbond.version = pos::HYBRID_POS_OBJECT_VERSION;
    unbond.unlock_height = requested_height + params.nPoSUnbondingBlocks;
    unbond.pq_withdrawal_key_id = MakeBond().pq_withdrawal_key_id;
    CCoinsView base;
    CCoinsViewCache view(&base);
    CMutableTransaction spend;
    spend.vin.emplace_back(AddTestCoin(view,
        CTxOut(params.nPoSMinStake, pos::GetUnbondScript(unbond)),
        confirmed_height));
    spend.vout.emplace_back(params.nPoSMinStake, CScript() << OP_TRUE);

    CValidationState encoded_height_state;
    BOOST_CHECK(!Check(spend, encoded_height_state, view, unbond.unlock_height));
    BOOST_CHECK_EQUAL(encoded_height_state.GetRejectReason(),
                      "bad-pos-premature-unbond-spend");
    const int unlock_height = confirmed_height + params.nPoSUnbondingBlocks;
    CValidationState premature_state;
    BOOST_CHECK(!Check(spend, premature_state, view, unlock_height - 1));
    CValidationState unlocked_state;
    BOOST_CHECK(Check(spend, unlocked_state, view, unlock_height));

    // A deliberately old encoded height cannot pre-age the lock either.
    unbond.unlock_height = params.nPoSUnbondingBlocks + 1;
    CCoinsView old_base;
    CCoinsViewCache old_view(&old_base);
    spend.vin[0].prevout = AddTestCoin(old_view,
        CTxOut(params.nPoSMinStake, pos::GetUnbondScript(unbond)),
        confirmed_height);
    CValidationState preaged_state;
    BOOST_CHECK(!Check(spend, preaged_state, old_view, confirmed_height + 1));
}

BOOST_AUTO_TEST_CASE(reject_unbacked_and_premature_unbond)
{
    const Consensus::Params& params = Params().GetConsensus();
    const int spend_height = 70000;
    const CScript ordinary = CScript() << OP_TRUE;

    pos::UnbondData unbond;
    unbond.version = pos::HYBRID_POS_OBJECT_VERSION;
    unbond.unlock_height = spend_height + params.nPoSUnbondingBlocks;
    unbond.pq_withdrawal_key_id = uint256S("02");

    CCoinsView ordinary_base;
    CCoinsViewCache ordinary_view(&ordinary_base);
    CMutableTransaction create;
    create.vin.resize(1);
    create.vin[0].prevout =
        AddTestCoin(ordinary_view, CTxOut(params.nPoSMinStake, ordinary), 1000);
    create.vout.emplace_back(params.nPoSMinStake, pos::GetUnbondScript(unbond));

    CValidationState unbacked_state;
    BOOST_CHECK(!Check(create, unbacked_state, ordinary_view, spend_height));
    BOOST_CHECK_EQUAL(unbacked_state.GetRejectReason(),
                      "bad-pos-unbond-without-bond");

    CCoinsView unbond_base;
    CCoinsViewCache unbond_view(&unbond_base);
    CMutableTransaction spend;
    spend.vin.resize(1);
    spend.vin[0].prevout = AddTestCoin(
        unbond_view, CTxOut(params.nPoSMinStake, pos::GetUnbondScript(unbond)),
        spend_height);
    spend.vout.emplace_back(params.nPoSMinStake, ordinary);

    CValidationState premature_state;
    BOOST_CHECK(!Check(spend, premature_state, unbond_view,
                       unbond.unlock_height - 1));
    BOOST_CHECK_EQUAL(premature_state.GetRejectReason(),
                      "bad-pos-premature-unbond-spend");

    CValidationState unlocked_state;
    BOOST_CHECK(Check(spend, unlocked_state, unbond_view,
                      unbond.unlock_height));
}

BOOST_AUTO_TEST_CASE(reject_evidence_locked_bond_withdrawal)
{
    Consensus::Params params = Params().GetConsensus();
    params.nPoSActivationHeight = 1000;
    const pos::BondData bond = MakeBond();

    CMutableTransaction create;
    create.vin.resize(1);
    create.vin[0].prevout = COutPoint(uint256S("30"), 0);
    create.vout.emplace_back(params.nPoSMinStake,
                             pos::GetBondScript(bond));
    const COutPoint bond_outpoint(create.GetHash(), 0);

    pos::State state;
    CBlock creation_block;
    creation_block.nVersion = 4;
    creation_block.vtx = {MakeCoinbase(), MakeTransactionRef(create)};
    pos::StateUndo creation_undo;
    BOOST_REQUIRE(state.ApplyBlock(creation_block, 1, false, 0, 0,
                                   params, creation_undo));

    pos::BlockEquivocationEvidence evidence;
    evidence.first.bond_outpoint = bond_outpoint;
    evidence.second.bond_outpoint = bond_outpoint;
    evidence.first.candidate_header_hash = uint256S("01");
    evidence.second.candidate_header_hash = uint256S("02");
    pos::StateUndo seed_undo;
    BOOST_REQUIRE(state.SetEpochSeed(0, uint256S("04"), seed_undo));
    CBlock offense;
    offense.nVersion = 4;
    offense.hashPrevBlock = uint256S("aa");
    offense.vtx = {MakeCoinbase()};
    offense.posExtension.block_evidence.push_back(evidence);
    pos::StateUndo offense_undo;
    BOOST_REQUIRE(state.ApplyBlock(offense, 1000, true, 0, 0,
                                   params, offense_undo));

    CCoinsView base;
    CCoinsViewCache view(&base);
    view.AddCoin(bond_outpoint,
                 Coin(create.vout[0], 1, false, create.nTime), false);
    CMutableTransaction withdraw;
    withdraw.vin.resize(1);
    withdraw.vin[0].prevout = bond_outpoint;
    withdraw.vout.emplace_back(params.nPoSMinStake,
                               CScript() << OP_TRUE);

    CValidationState validation_state;
    BOOST_CHECK(!Check(withdraw, validation_state, view, 1000, &state));
    BOOST_CHECK_EQUAL(validation_state.GetRejectReason(),
                      "bad-pos-locked-bond-withdrawal");
}

BOOST_AUTO_TEST_SUITE_END()
