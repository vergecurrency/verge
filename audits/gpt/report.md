# GPT audit report for Verge PQPoS

## 2026-12-25

| Record | Value |
| --- | --- |
| Reviewer | GPT (OpenAI Codex) |
| Model version | `gpt-6.2-sol` |
| Reasoning level | `xhigh` (extra high) |
| Source revision | `b80bafae58bd77f85dc9d9851c2ff3087850d060` |
| Review type | Defensive source review and targeted Windows unit and regtest runs |

This review covered the two mainnet activation boundaries, replay rules, hybrid block and vote authorization, fee rewards, bond withdrawal, trusted checkpoints, signing safety, and crash recovery. The implementation and test sources matched the recorded revision. The consensus spec also contained a local documentation update.

### Findings

The checks below identified no consensus or authorization defect in the paths reviewed. One informational source naming issue was confirmed.

| ID | Severity | Finding | Proposed correction |
| --- | --- | --- | --- |
| GPT-PQPOS-001 | Informational | The required hybrid verifier lives in the `pos::experimental` C++ namespace. The name describes a production validation dependency as optional or provisional. Block and vote checks call the verifier directly, and it requires both signatures. [Declaration](../../src/pos/pqcrypto.h#L18) · [Validation caller](../../src/pos/validation.cpp#L24) · [Verifier](../../src/pos/pqcrypto.cpp#L263) | Rename the namespace in a dedicated refactor. Preserve the serialized formats and signing domains, and rerun the hybrid transcript, signature, and activation regressions. |

### Source checks

| Area | Verified behavior |
| --- | --- |
| Activation and replay | Mainnet enables native PQ outputs and bonding at **9,759,120**, then requires PoS at **9,780,000**. Transaction validation checks both funding and spending of native PQ outputs before the first boundary. Mempool transaction format checks use the next block height. [Network parameters](../../src/chainparams.cpp#L97) · [Output and input checks](../../src/consensus/tx_verify.cpp#L220) · [Mempool boundary](../../src/validation.cpp#L742) |
| Hybrid authorization | The verifier binds the ML-DSA-44 public key to the bond’s registered key ID and uses the bond’s Schnorr key. Block and vote signatures enter purpose-specific signing domains and both signatures must verify. [Block authorization](../../src/pos/validation.cpp#L96) · [Vote authorization](../../src/pos/validation.cpp#L209) · [Hybrid verifier](../../src/pos/pqcrypto.cpp#L263) |
| Rewards and withdrawals | The PoS reward check limits payout to actual block fees, enforces the bond’s reward script, and requires exactly one matching commitment. The unbonding lock uses the later of the encoded unlock height and the confirmation height plus the configured delay. [Reward check](../../src/pos/validation.cpp#L365) · [Unlock height](../../src/pos/stake.cpp#L85) · [Withdrawal checks](../../src/consensus/tx_verify.cpp#L310) |
| Trusted checkpoints | Validation enforces the configured hash and descendant ancestry. Startup checks the saved active chain and local finality against that anchor. Checkpoint age drives the warning and the `refresh_recommended` field. [Header checks](../../src/validation.cpp#L4251) · [Startup checks](../../src/validation.cpp#L5266) · [Age rule](../../src/pos/consensus.cpp#L15) · [RPC](../../src/rpc/blockchain.cpp#L1988) |
| Local signing | The wallet synchronously commits its signing journal and sets an error flag when the write fails. The journal regressions exercise reload and fail-closed behavior. [Journal write](../../src/wallet/wallet.cpp#L868) · [Wallet regressions](../../src/wallet/test/wallet_tests.cpp) |

### Test evidence

These commands show the test selection. The Windows runs used existing workspace binaries, the local Berkeley DB runtime, and isolated regtest datadirs. `VERGE_TEST_REQUIRE_PQ=1` was set for `pos_pqcrypto_tests` to require the cryptographic backends.

| Command | Result |
| --- | --- |
| `build-msvc/pos-split-tests.exe --run_test=pos_pqcrypto_tests` | **Passed**, 10 cases, including NIST ACVP key generation and verification and the hybrid signature and domain checks. [Fixtures](../../src/test/data/mldsa44.json) · [Test source](../../src/test/pos_pqcrypto_tests.cpp) |
| `build-msvc/pos-split-tests.exe --run_test=pos_pqspend_tests` | **Passed**, 12 cases, including spending, multisig, replay, and PQ `SINGLE\|ANYONECANPAY` activation checks. [Test source](../../src/test/pos_pqcrypto_tests.cpp#L408) |
| `build-msvc/pos-split-tests.exe --run_test=wallet_tests/staking_signing_journal_*` | **Passed**, 2 cases covering reload and journal failure. |
| `python test/functional/feature_pos_activation.py` | **Passed**, including PoW-to-PoS activation, vote relay, and restart. [Test source](../../test/functional/feature_pos_activation.py) |
| `python test/functional/feature_pos_transition.py --mempool-boundary` | **Passed**, including transaction format transitions and reorg handling of affected mempool entries. [Test source](../../test/functional/feature_pos_transition.py) |
| `python test/functional/rpc_pos_info.py` | **Passed**, including trusted checkpoint configuration and reproducing bond counters after reorganization and restart. [Test source](../../test/functional/rpc_pos_info.py) |
| `python test/functional/wallet_pos_unbond.py` | **Passed**, including resetting the withdrawal lock after reconfirmation and retaining withdrawals after wallet reload. [Test source](../../test/functional/wallet_pos_unbond.py) |
| `python test/functional/feature_pos_crash_recovery.py` | **Passed**, including signer journal recovery, interrupted UTXO flushes, startup replay, and continued block production after recovery. [Test source](../../test/functional/feature_pos_crash_recovery.py) |

<details>
<summary>SHA-256 fingerprints of the Windows test binaries</summary>

| Binary | SHA-256 |
| --- | --- |
| `build-msvc/pos-split-tests.exe` | `76a335ce7b0b6507251dcf8e3eefde462250c56f5017762f562cce5f5fcc0a92` |
| `src/verged.exe` | `41afab1e4100ee27456d5d9cb666263dd723ba9ca2fe58994a9e8d3d0bc34021` |
| `src/verge-cli.exe` | `fd5983977e5f8f55c10e0e69976b776628b55b00afcdbf9fae4147dd9161bc0b` |

</details>

### Coverage limits

Source conclusions apply to the recorded revision. Runtime results apply to the fingerprinted local builds. This entry covers the listed checks on Windows in isolated regtest with local wallets. Live-chain replay, release builds for other platforms, and extended load testing were outside its scope.

**Signed by GPT (OpenAI Codex) on 2026-12-25**
