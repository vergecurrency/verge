// Copyright (c) 2009-2017 The Bitcoin Core developers
// Copyright (c) 2018-2025 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <consensus/tx_verify.h>
#include <script/pq.h>
#include <consensus/params.h>
#include <pos/stake.h>
#include <pos/state.h>

#include <consensus/consensus.h>
#include <primitives/transaction.h>
#include <script/interpreter.h>
#include <consensus/validation.h>

// TODO remove the following dependencies
#include <chain.h>
#include <coins.h>
#include <util/moneystr.h>

bool IsFinalTx(const CTransaction &tx, int nBlockHeight, int64_t nBlockTime)
{
    if (tx.nLockTime == 0)
        return true;
    if ((int64_t)tx.nLockTime < ((int64_t)tx.nLockTime < LOCKTIME_THRESHOLD ? (int64_t)nBlockHeight : nBlockTime))
        return true;
    for (const auto& txin : tx.vin) {
        if (!(txin.nSequence == CTxIn::SEQUENCE_FINAL))
            return false;
    }
    return true;
}

std::pair<int, int64_t> CalculateSequenceLocks(const CTransaction &tx, int flags, std::vector<int>* prevHeights, const CBlockIndex& block)
{
    assert(prevHeights->size() == tx.vin.size());

    // Will be set to the equivalent height- and time-based nLockTime
    // values that would be necessary to satisfy all relative lock-
    // time constraints given our view of block chain history.
    // The semantics of nLockTime are the last invalid height/time, so
    // use -1 to have the effect of any height or time being valid.
    int nMinHeight = -1;
    int64_t nMinTime = -1;

    // tx.nVersion is signed integer so requires cast to unsigned otherwise
    // we would be doing a signed comparison and half the range of nVersion
    // wouldn't support BIP 68.
    bool fEnforceBIP68 = static_cast<uint32_t>(tx.nVersion) >= 3
                      && flags & LOCKTIME_VERIFY_SEQUENCE;

    // Do not enforce sequence numbers as a relative lock time
    // unless we have been instructed to
    if (!fEnforceBIP68) {
        return std::make_pair(nMinHeight, nMinTime);
    }

    for (size_t txinIndex = 0; txinIndex < tx.vin.size(); txinIndex++) {
        const CTxIn& txin = tx.vin[txinIndex];

        // Sequence numbers with the most significant bit set are not
        // treated as relative lock-times, nor are they given any
        // consensus-enforced meaning at this point.
        if (txin.nSequence & CTxIn::SEQUENCE_LOCKTIME_DISABLE_FLAG) {
            // The height of this input is not relevant for sequence locks
            (*prevHeights)[txinIndex] = 0;
            continue;
        }

        int nCoinHeight = (*prevHeights)[txinIndex];

        if (txin.nSequence & CTxIn::SEQUENCE_LOCKTIME_TYPE_FLAG) {
            int64_t nCoinTime = block.GetAncestor(std::max(nCoinHeight-1, 0))->GetMedianTimePast();
            // NOTE: Subtract 1 to maintain nLockTime semantics
            // BIP 68 relative lock times have the semantics of calculating
            // the first block or time at which the transaction would be
            // valid. When calculating the effective block time or height
            // for the entire transaction, we switch to using the
            // semantics of nLockTime which is the last invalid block
            // time or height.  Thus we subtract 1 from the calculated
            // time or height.

            // Time-based relative lock-times are measured from the
            // smallest allowed timestamp of the block containing the
            // txout being spent, which is the median time past of the
            // block prior.
            nMinTime = std::max(nMinTime, nCoinTime + (int64_t)((txin.nSequence & CTxIn::SEQUENCE_LOCKTIME_MASK) << CTxIn::SEQUENCE_LOCKTIME_GRANULARITY) - 1);
        } else {
            nMinHeight = std::max(nMinHeight, nCoinHeight + (int)(txin.nSequence & CTxIn::SEQUENCE_LOCKTIME_MASK) - 1);
        }
    }

    return std::make_pair(nMinHeight, nMinTime);
}

bool EvaluateSequenceLocks(const CBlockIndex& block, std::pair<int, int64_t> lockPair)
{
    assert(block.pprev);
    int64_t nBlockTime = block.pprev->GetMedianTimePast();
    if (lockPair.first >= block.nHeight || lockPair.second >= nBlockTime)
        return false;

    return true;
}

bool SequenceLocks(const CTransaction &tx, int flags, std::vector<int>* prevHeights, const CBlockIndex& block)
{
    return EvaluateSequenceLocks(block, CalculateSequenceLocks(tx, flags, prevHeights, block));
}

unsigned int GetLegacySigOpCount(const CTransaction& tx)
{
    unsigned int nSigOps = 0;
    for (const auto& txin : tx.vin)
    {
        nSigOps += txin.scriptSig.GetSigOpCount(false);
    }
    for (const auto& txout : tx.vout)
    {
        nSigOps += txout.scriptPubKey.GetSigOpCount(false);
    }
    return nSigOps;
}

unsigned int GetP2SHSigOpCount(const CTransaction& tx, const CCoinsViewCache& inputs)
{
    if (tx.IsCoinBase())
        return 0;

    unsigned int nSigOps = 0;
    for (unsigned int i = 0; i < tx.vin.size(); i++)
    {
        const Coin& coin = inputs.AccessCoin(tx.vin[i].prevout);
        assert(!coin.IsSpent());
        const CTxOut &prevout = coin.out;
        if (prevout.scriptPubKey.IsPayToScriptHash())
            nSigOps += prevout.scriptPubKey.GetSigOpCount(tx.vin[i].scriptSig);
    }
    return nSigOps;
}

int64_t GetTransactionSigOpCost(const CTransaction& tx, const CCoinsViewCache& inputs, int flags)
{
    int64_t nSigOps = GetLegacySigOpCount(tx) * WITNESS_SCALE_FACTOR;

    if (tx.IsCoinBase())
        return nSigOps;

    if (flags & SCRIPT_VERIFY_P2SH) {
        nSigOps += GetP2SHSigOpCount(tx, inputs) * WITNESS_SCALE_FACTOR;
    }

    for (unsigned int i = 0; i < tx.vin.size(); i++)
    {
        const Coin& coin = inputs.AccessCoin(tx.vin[i].prevout);
        assert(!coin.IsSpent());
        const CTxOut &prevout = coin.out;
        nSigOps += CountWitnessSigOps(tx.vin[i].scriptSig, prevout.scriptPubKey, &tx.vin[i].scriptWitness, flags);
        uint256 pq_id;
        if ((flags & SCRIPT_VERIFY_PQ) && ExtractPQKeyId(prevout.scriptPubKey, pq_id)) nSigOps += PQ_SIGOP_COST;
        if ((flags & SCRIPT_VERIFY_PQ) && ExtractPQMultisigId(prevout.scriptPubKey, pq_id)) nSigOps += PQ_SIGOP_COST * PQ_MULTISIG_MAX_KEYS;
    }
    return nSigOps;
}

bool CheckTransaction(const CTransaction& tx, CValidationState &state, bool fCheckDuplicateInputs)
{
    // Basic checks that don't depend on any context
    if (tx.vin.empty())
        return state.DoS(10, false, REJECT_INVALID, "bad-txns-vin-empty");
    if (tx.vout.empty())
        return state.DoS(10, false, REJECT_INVALID, "bad-txns-vout-empty");
    // Verge has never activated witness. Keep old witness-capable peers compatible,
    // but reject any transaction that actually carries witness data.
    if (tx.HasWitness())
        return state.DoS(0, false, REJECT_INVALID, "bad-txns-witness");
    // Size limits (this doesn't take the witness into account, as that hasn't been checked for malleability)
    if (::GetSerializeSize(tx, SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS) * WITNESS_SCALE_FACTOR > MAX_BLOCK_WEIGHT)
        return state.DoS(100, false, REJECT_INVALID, "bad-txns-oversize");

    // Check for negative or overflow output values
    CAmount nValueOut = 0;
    for (const auto& txout : tx.vout)
    {
        if (txout.nValue < 0)
            return state.DoS(100, false, REJECT_INVALID, "bad-txns-vout-negative");
        if (txout.nValue > MAX_MONEY)
            return state.DoS(100, false, REJECT_INVALID, "bad-txns-vout-toolarge");
        nValueOut += txout.nValue;
        if (!MoneyRange(nValueOut))
            return state.DoS(100, false, REJECT_INVALID, "bad-txns-txouttotal-toolarge");
    }

    // Check for duplicate inputs - note that this check is slow so we skip it in CheckBlock
    if (fCheckDuplicateInputs) {
        std::set<COutPoint> vInOutPoints;
        for (const auto& txin : tx.vin)
        {
            if (!vInOutPoints.insert(txin.prevout).second)
                return state.DoS(100, false, REJECT_INVALID, "bad-txns-inputs-duplicate");
        }
    }

    if (tx.IsCoinBase())
    {
        if (tx.vin[0].scriptSig.size() < 2 || tx.vin[0].scriptSig.size() > 100)
            return state.DoS(100, false, REJECT_INVALID, "bad-cb-length");
    }
    else
    {
        for (const auto& txin : tx.vin)
            if (txin.prevout.IsNull())
                return state.DoS(10, false, REJECT_INVALID, "bad-txns-prevout-null");
    }

    return true;
}

bool Consensus::CheckPoSOutputs(const CTransaction& tx, CValidationState& state,
                                int nHeight, const Consensus::Params& params)
{
    if (!params.ArePQRulesActive(nHeight)) {
        for (const CTxOut& output : tx.vout) {
            if (IsPQOutputScript(output.scriptPubKey)) {
                return state.DoS(100, false, REJECT_INVALID, "bad-txns-premature-pq-output");
            }
        }
    }
    if (!params.ArePoSBondRulesActive(nHeight)) return true;

    size_t bond_outputs = 0;
    for (const CTxOut& output : tx.vout) {
        pos::BondData bond;
        if (pos::HasBondMarker(output.scriptPubKey)) {
            if (!pos::ParseBondScript(output.scriptPubKey, bond)) {
                return state.DoS(100, false, REJECT_INVALID,
                                 "bad-pos-bond-encoding");
            }
            if (bond.version != pos::HYBRID_POS_OBJECT_VERSION) {
                return state.DoS(100, false, REJECT_INVALID, "bad-pos-bond-version");
            }
            if (output.nValue < params.nPoSMinStake) {
                return state.DoS(100, false, REJECT_INVALID,
                                 "bad-pos-bond-value", false,
                                 "bond value below minimum stake");
            }
            if (++bond_outputs > pos::MAX_BOND_OUTPUTS_PER_TRANSACTION) {
                return state.DoS(100, false, REJECT_INVALID,
                                 "bad-pos-too-many-bond-outputs");
            }
        }

        pos::UnbondData unbond;
        if (pos::HasUnbondMarker(output.scriptPubKey) &&
            !pos::ParseUnbondScript(output.scriptPubKey, unbond)) {
            return state.DoS(100, false, REJECT_INVALID,
                             "bad-pos-unbond-encoding");
        }
    }
    return true;
}

bool Consensus::CheckTxInputs(const CTransaction& tx, CValidationState& state, const CCoinsViewCache& inputs, int nSpendHeight, CAmount& txfee, const Consensus::Params& params, const pos::State* pos_state)
{
    // are the actual inputs available?
    if (!inputs.HaveInputs(tx)) {
        return state.DoS(100, false, REJECT_INVALID, "bad-txns-inputs-missingorspent", false,
                         strprintf("%s: inputs missing/spent", __func__));
    }

    const bool bond_rules = params.ArePoSBondRulesActive(nSpendHeight);
    const bool pq_active = params.ArePQRulesActive(nSpendHeight);
    if (!CheckPoSOutputs(tx, state, nSpendHeight, params)) return false;

    size_t bond_output_count = 0;
    size_t unbond_output_count = 0;
    size_t unbond_output_index = 0;
    for (size_t i = 0; i < tx.vout.size(); ++i) {
        pos::BondData bond;
        if (bond_rules && pos::ParseBondScript(tx.vout[i].scriptPubKey, bond)) {
            ++bond_output_count;
            if (tx.vout[i].nValue < params.nPoSMinStake) {
                return state.DoS(100, false, REJECT_INVALID, "bad-pos-bond-value",
                                 false, "bond value below minimum stake");
            }
        }

        pos::UnbondData unbond;
        if (bond_rules && pos::ParseUnbondScript(tx.vout[i].scriptPubKey, unbond)) {
            ++unbond_output_count;
            unbond_output_index = i;
        }
    }

    size_t bond_input_count = 0;
    CAmount bonded_principal = 0;
    pos::BondData spent_bond;
    CAmount nValueIn = 0;
    for (unsigned int i = 0; i < tx.vin.size(); ++i) {
        const COutPoint &prevout = tx.vin[i].prevout;
        const Coin& coin = inputs.AccessCoin(prevout);
        assert(!coin.IsSpent());

        // Legacy script evaluation does not enforce authorization for native PQ outputs.
        if (!pq_active && IsPQOutputScript(coin.out.scriptPubKey)) {
            return state.DoS(100, false, REJECT_INVALID, "bad-txns-premature-pq-spend");
        }

        pos::BondData input_bond;
        if (bond_rules && pos::ParseBondScript(coin.out.scriptPubKey, input_bond)) {
            if (pos_state != nullptr &&
                pos_state->IsWithdrawalLocked(prevout, nSpendHeight)) {
                return state.Invalid(false, REJECT_INVALID,
                                     "bad-pos-locked-bond-withdrawal");
            }
            ++bond_input_count;
            bonded_principal = coin.out.nValue;
            spent_bond = input_bond;
        }

        pos::UnbondData input_unbond;
        if (bond_rules && pos::ParseUnbondScript(coin.out.scriptPubKey, input_unbond)) {
            const uint64_t unlock_height = pos::GetUnbondUnlockHeight(
                input_unbond, coin.nHeight, params.nPoSUnbondingBlocks);
            if (static_cast<uint64_t>(nSpendHeight) < unlock_height) {
                return state.Invalid(false, REJECT_INVALID, "bad-pos-premature-unbond-spend",
                                     strprintf("unbond output locked until height %u",
                                               unlock_height));
            }
        }

        if (bond_output_count != 0 && coin.IsCoinBase() &&
            nSpendHeight - coin.nHeight < static_cast<int>(params.nPoSStakeMaturity)) {
            return state.Invalid(false, REJECT_INVALID, "bad-pos-premature-coinbase-bond",
                                 strprintf("coinbase funding bond has depth %d",
                                           nSpendHeight - coin.nHeight));
        }
        // If prev is coinbase, check that it's matured
        if (coin.IsCoinBase() && nSpendHeight - coin.nHeight < COINBASE_MATURITY) {
            return state.Invalid(false,
                REJECT_INVALID, "bad-txns-premature-spend-of-coinbase",
                strprintf("tried to spend coinbase at depth %d", nSpendHeight - coin.nHeight));
        }

        // check that previous inputs aren't newer than the tx itself
        if (coin.nOriginTransactionTime > tx.nTime)
        {
            return state.DoS(100, false, REJECT_INVALID, "bad-txs-and-input-times", false,
                strprintf("input-time (%s) > tx-time (%s)", coin.nOriginTransactionTime, tx.nTime));
        }

        // Check for negative or overflow input values
        nValueIn += coin.out.nValue;
        if (!MoneyRange(coin.out.nValue) || !MoneyRange(nValueIn)) {
            return state.DoS(100, false, REJECT_INVALID, "bad-txns-inputvalues-outofrange");
        }
    }

    if (bond_input_count == 0 && unbond_output_count != 0) {
        return state.DoS(100, false, REJECT_INVALID, "bad-pos-unbond-without-bond");
    }
    if (bond_input_count != 0) {
        if (bond_input_count != 1 || unbond_output_count != 1) {
            return state.DoS(100, false, REJECT_INVALID, "bad-pos-unbond-shape");
        }

        pos::UnbondData unbond;
        if (!pos::ParseUnbondScript(tx.vout[unbond_output_index].scriptPubKey, unbond) ||
            unbond.version != spent_bond.version ||
            unbond.pq_withdrawal_key_id != spent_bond.pq_withdrawal_key_id ||
            unbond.withdrawal_key_id != spent_bond.withdrawal_key_id ||
            tx.vout[unbond_output_index].nValue != bonded_principal) {
            return state.DoS(100, false, REJECT_INVALID, "bad-pos-unbond-principal");
        }

        const uint64_t required_unlock =
            static_cast<uint64_t>(nSpendHeight) + params.nPoSUnbondingBlocks;
        if (required_unlock > std::numeric_limits<uint32_t>::max() ||
            unbond.unlock_height <= params.nPoSUnbondingBlocks ||
            unbond.unlock_height > required_unlock) {
            return state.DoS(100, false, REJECT_INVALID, "bad-pos-unbond-height");
        }
    }
    const CAmount value_out = tx.GetValueOut();
    if (nValueIn < value_out) {
        return state.DoS(100, false, REJECT_INVALID, "bad-txns-in-belowout", false,
            strprintf("value in (%s) < value out (%s)", FormatMoney(nValueIn), FormatMoney(value_out)));
    }

    // Tally transaction fees
    const CAmount txfee_aux = nValueIn - value_out;
    if (!MoneyRange(txfee_aux)) {
        return state.DoS(100, false, REJECT_INVALID, "bad-txns-fee-outofrange");
    }

    txfee = txfee_aux;
    return true;
}
