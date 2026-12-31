# GPT audit report for Verge PQPoS

## 27.2.1 remediation status

The December 30 changes for 27.2.1 are in commit `49e69b06`. The maintainer closed the audit's high-priority finding, GPT-PQPOS-002, by accepting the launch assumption described below. [Remediation commit](https://github.com/vergecurrency/verge/commit/49e69b06a852a5d65cc50f9c3050a8224a9c4705)

| Finding | Status | Disposition |
| --- | --- | --- |
| GPT-PQPOS-001 · Hybrid verifier namespace | Open, informational | The production verifier still uses `pos::experimental`. [Declaration](../../src/pos/pqcrypto.h#L18) |
| GPT-PQPOS-002 · Stake at activation | Closed as a launch assumption | Mainnet activates at a fixed height and the launch plan assumes eligible bonds at that height. Operators must verify live readiness. Regtest confirms that an empty snapshot prevents the first PoS block. [Activation checks](../../doc/PQPoS-Consensus.md#L63) · [Empty-snapshot regression](../../test/functional/rpc_pos_info.py#L57) |
| GPT-PQPOS-003 · Evidence after unbond confirmation | Documented, protocol follow-up open | The specification now describes the existing withdrawal schedule for a confirmed unbond. Extending an evidence lock to the successor output would require a consensus change. [Withdrawal rule](../../doc/PQPoS-Consensus.md#L1272) |
| GPT-PQPOS-004 · Persisted finality | Fixed, full replay required for active v2 nodes | Database version 3 preserves pre-activation bonds and snapshots in place. Nodes with active version-2 PoS state require a one-time full `-reindex` to rebuild finality, the block index and undo data. [Upgrade regression](../../test/functional/feature_pos_transition.py#L196) |
| GPT-PQPOS-005 · Fork before the initial snapshot | Fixed | Candidate validation reconstructs the stake view from the common ancestor's UTXOs when pre-snapshot undo is absent. [Transition fork regression](../../test/functional/feature_pos_transition.py#L165) |
| GPT-PQPOS-006 · Wallet checkpoint scans | Fixed | The staking wallet finds the latest justified and target checkpoints in constant time and reuses both across the vote loop. [Checkpoint lookup](../../src/pos/state.cpp#L107) · [Wallet vote loop](../../src/wallet/staker.cpp#L242) |
| GPT-PQPOS-007 · Full vote pool | Addressed in admission policy | At capacity, a verified vote can displace an entry that contributes strictly less new checkpoint weight, subject to byte and entry limits. [Saturated-pool regression](../../src/test/pos_votepool_tests.cpp#L197) |
| GPT-PQPOS-008 · Trusted checkpoint distribution | Operational follow-up | The operator guide assigns publication and refresh to release maintainers. The first publication depends on a finalized mainnet PoS block. [Publication procedure](../../doc/PQPoS-Consensus.md#L1257) |
| GPT-PQPOS-009 · Empty epoch zero | Documentation corrected, regression added | If the first PoS block arrives after epoch zero, its checkpoint can be justified without finalizing the bootstrap source on that link. [Bootstrap rule](../../doc/PQPoS-Consensus.md#L1200) · [Delayed-bootstrap regression](../../src/test/pos_state_tests.cpp#L697) |

The 27.2.1 changes preserve the existing block and transaction validity rules. Operators can find the startup command for each database state in the [release notes](../../doc/release-notes/release-notes-27.2.1.md).

### Recorded 27.2.1 verification

- The Windows daemon and RPC client reported 27.2.1. The selected storage, state, vote-pool, consensus and validation suites passed 68 cases and 17,816 assertions. The test runner's own 22 cases passed.
- A two-node regtest used databases created by the previous v2 daemon. An ordinary pre-activation restart preserved a captured snapshot with a 2,000 XVG bond. After activation and a skipped epoch, the other node required a full replay. A chainstate-only attempt exited before wiping LevelDB. The replay and a subsequent ordinary restart matched the reference node's tip, initial snapshot, latest justified checkpoint and finalized checkpoint. [Upgrade regression](../../test/functional/feature_pos_transition.py)
- Independent regtest runs passed for a fork before the snapshot, finality convergence after an empty-epoch partition, transaction handling at the activation boundary, and peer synchronization across the transition followed by reindex and restart. These results cover local Windows nodes with full block data. Live public-network and pruned-node upgrades were outside these runs. [Transition tests](../../test/functional/feature_pos_transition.py) · [Partition test](../../test/functional/feature_pos_finality_split.py)

## 2026-12-29 original review

**Release assessment.** The review identified two release decisions concerning evidence penalties during withdrawal and consistent finality after a database upgrade. The 27.2.1 remediation above records the outcome of each. [Unbond validation](../../src/consensus/tx_verify.cpp#L310) · [Finality rule](../../src/pos/state.cpp#L749)

| Review record | Evidence |
| --- | --- |
| Revision | `29802161bc6dbb7a3e2b4bb64786825445d4e35c`, branch `master`. The reviewed consensus and wallet sources matched this commit. A pre-existing dirty LevelDB submodule and unrelated untracked files were present in the local checkout. |
| Scope | PoW handoff and replay protection, block and vote authorization, stake selection and accounting, unbonding and evidence, finality and fork choice, persisted state and recovery, peer admission, validator wallet, operator RPCs and relevant tests. |
| Chain observation | The public explorer returned mainnet block **9,711,272**, timestamp **2026-12-30 00:27:17 UTC** (December 29 in New York), below the bonding window. This establishes timing only. The initial bonded value, operator independence and online participation remain unverified. [Observed block](https://mempool.vergecurrency.com/api/block/ec7a990dc3c34d90198a196f84329c8c2009e0f714381b03aa31c54f0a427fb6) |
| Priority | **High** calls for a decision or evidence before the irreversible launch deadline. **Medium** identifies a concrete correctness or availability issue with a narrower precondition. **Low** covers bounded policy, operational or documentation work. Priority measures release urgency. |

### Findings at the reviewed revision

| ID | Priority | Finding | Consequence |
| --- | --- | --- | --- |
| GPT-PQPOS-003 | **Medium** | Evidence locks the original bond after unbonding has started | An evidence penalty can outlast the ordinary unbond delay without extending the actual withdrawal. |
| GPT-PQPOS-004 | **Medium** | Finality-rule upgrade reuses persisted decisions from the previous rule | An upgraded node on an already active PoS chain can enforce a different reorganization barrier from a fresh node at the same tip. |
| GPT-PQPOS-005 | **Medium** | Competing PoS branch validation expects undo records omitted before the snapshot | Before finality, a node can fail to evaluate an otherwise eligible transition branch with a sufficiently early common ancestor. |
| GPT-PQPOS-006 | **Medium** | The staking wallet repeatedly scans checkpoint history under the main chain lock | As the chain and validator set grow, a staking attempt can delay block processing and signing. |
| GPT-PQPOS-007 | **Low** | A full vote pool admits a new bond only when capacity becomes available | A vote that would materially advance a checkpoint can be delayed locally. |
| GPT-PQPOS-008 | **Low** | Long-offline bootstrap depends on distributing a recent trusted checkpoint | The default configuration eventually warns about an aging trust anchor. |
| GPT-PQPOS-009 | **Low** | The specification assumes the first PoS block arrives in epoch zero | Implementers and monitors can expect a bootstrap finalization that the node will not report. |

#### GPT-PQPOS-003 · An evidence penalty does not follow a confirmed unbond

The specification says evidence can lock withdrawal during unbonding. Evidence validation looks up the historical bond and the state records the lock against that bond's outpoint. An unbond creates a different outpoint. Spending it checks its confirmation-based and encoded unlock heights. The generic lock lookup uses the outpoint being spent, and the state records no link from that successor to the penalized original. An evidence lock extending past the ordinary unlock height therefore does not extend the successor's withdrawal. The base 20,160-block wait, withdrawal credential and principal checks still hold. [Specified behavior](../../doc/PQPoS-Consensus.md#L1250) · [Historical evidence lookup](../../src/pos/validation.cpp#L277) · [Penalty and outpoint handling](../../src/pos/state.cpp#L482) · [Unbond spending and conservation](../../src/consensus/tx_verify.cpp#L310) · [Base delay](../../src/pos/stake.cpp#L85)

**Release decision.** If the penalty is intended to cover principal in flight, persist the originating bond for each unbond output and consult it in block validation, mempool admission and eviction. Verify the penalty end height across confirmation, disconnection, restart and replay. If consensus intentionally stops the penalty at unbond initiation, narrow the specification and operator guidance before release.

#### GPT-PQPOS-004 · Upgraded nodes can retain old-rule finality

The December 28 change replaced “next occupied checkpoint” with “next consecutive epoch” for finalizing a source. State format 2 still serializes the finalized checkpoint directly. A matching stored tip passes startup without replaying the rule change. On a chain where the old rule advanced finality across an empty epoch, an upgraded node can retain a stricter barrier than a clean replay until later valid finality supersedes it. Finalization also permits pruning older undo, so editing the stored checkpoint alone would be unsafe. This concerns previously active PoS data, including qualifying testnet histories. A mainnet node upgraded before its first PoS block has no old PoS finality to inherit. The existence of an affected live testnet database was not established. [Rule change](https://github.com/vergecurrency/verge/commit/2acd3d65c8ca0e31dad808fe3efc36cbd6e71499) · [Stored finality and migration](../../src/pos/storage.cpp#L90) · [Startup](../../src/validation.cpp#L5216) · [Barrier](../../src/validation.cpp#L3044) · [Undo pruning](../../src/validation.cpp#L2930)

**Release decision.** Define the supported upgrade path for active PoS networks. Version the rule and trigger a verified rebuild where needed, or specify an activation point that preserves historical decisions. Compare an upgraded database and a clean replay of the same history on best block, justified and finalized roots, and allowed reorganization boundary. Confirm mainnet validator releases include the December 28 rule before the handoff. The current partition regression starts both nodes on clean data. [Consecutive-epoch unit test](../../src/test/pos_state_tests.cpp#L647) · [Partition regression](../../test/functional/feature_pos_finality_split.py#L25)

#### GPT-PQPOS-005 · A transition fork can require undo that was never stored

Normal block connection stores PoS undo starting at the initial snapshot. Normal disconnection can reconstruct pre-snapshot PoS state from the rolled-back UTXO view. Competing PoS branch validation instead requires an undo record for every active-chain block it disconnects in its temporary view. If evaluation crosses a pre-snapshot block, it can return a local state error before replaying the candidate. At the final PoW height the old automatic reorganization-depth guard lifts, so the missing history can still lie inside the allowed comparison range. This is a deep, pre-finality transition case. A separate reorganization to the competing PoW anchor can change which history the node needs. A permanent split was not established. [Undo retention](../../src/validation.cpp#L2948) · [Conditional database write](../../src/txdb.cpp#L286) · [Active-chain reconstruction](../../src/validation.cpp#L2743) · [Transition guard](../../src/validation.cpp#L3009) · [Candidate reconstruction](../../src/validation.cpp#L3097)

**Correction.** Give branch reconstruction the same pre-snapshot UTXO recovery semantics as ordinary disconnection. Preserve the existing error for unexpectedly missing post-snapshot undo. Verify equivalent results for a clean sync and a node comparing transition histories on either side of the undo boundary.

#### GPT-PQPOS-006 · Stake voting repeatedly scans historical checkpoints

The wallet holds both `cs_main` and its wallet lock while scanning snapshot entries. For each visited entry it calls `LatestJustified()` and `LatestCheckpoint()` before checking key ownership. Each accessor walks its entire ordered map. With a checkpoint vote pending and few locally owned bonds, the number of visited map entries can grow as **bonds scanned × historical checkpoints** per attempt. The signing budget limits signatures, leaving those scans uncapped. This can consume part of the 30-second slot and delay other work that needs `cs_main`. Production lock times and missed slots were not measured. [Lock scope](../../src/wallet/staker.cpp#L138) · [Vote loop](../../src/wallet/staker.cpp#L261) · [Checkpoint accessors](../../src/pos/state.cpp#L107) · [Existing stress profiles](../../test/pq_test_runner.py#L70)

**Correction.** Resolve both checkpoint pointers once per prepared state, including the vote-building path, and use the ordered maps to find the latest ordinary checkpoint without walking history. Benchmark main-lock hold time with long checkpoint history, a large snapshot and a wallet owning few entries. Include a pending checkpoint vote in that benchmark.

#### GPT-PQPOS-007 · Vote admission can delay checkpoint progress

A new bond's vote returns `FULL` at the pool count or byte limit, independent of the checkpoint weight it adds. Selection prioritizes useful votes already admitted and preserves queue position on replacement. Those controls cannot prioritize a vote waiting outside the pool. The expected effect is local inclusion delay under contention. Network-wide finality loss was not demonstrated. Track with CLAUDE-PQPOS-002 and measure time to inclusion for fresh checkpoint votes during sustained normal load. Use those measurements to decide whether reserved admission capacity is warranted. [Admission](../../src/pos/votepool.cpp#L90) · [Selection](../../src/pos/votepool.cpp#L141) · [Earlier finding](../claude/report.md#claude-pqpos-002-vote-pool-admission-ignores-stake)

#### GPT-PQPOS-008 · Trusted checkpoint distribution needs an owner

Mainnet ships with the PoS trusted checkpoint unset. That is expected before the first finalization. With no configured checkpoint, the refresh warning begins at **9,800,160**, one 20,160-block unbonding window after activation. A configured checkpoint is enforced against header ancestry and stored chain state. Fresh or long-offline nodes depend on operators receiving a recent authenticated hash. Assign responsibility for publishing, independently confirming and refreshing finalized height/hash pairs before that window expires. Verify the published pair on a fresh node and in the operator RPC. [Defaults](../../src/chainparams.cpp#L105) · [Age rule](../../src/pos/consensus.cpp#L15) · [Header enforcement](../../src/validation.cpp#L4280) · [Startup warning](../../src/validation.cpp#L5290)

#### GPT-PQPOS-009 · Bootstrap documentation assumes an occupied epoch zero

The specification says the first PoS block creates the epoch-zero checkpoint. The implementation derives the epoch from the block's slot and creates the first checkpoint in that actual epoch. If the entire first epoch is empty, the first observed checkpoint has a positive epoch number. A quorum link from the final-PoW source to that later checkpoint can justify it without finalizing the source on that link. Update the bootstrap example and check the observed roots in a delayed-first-block regression. [Specification](../../doc/PQPoS-Consensus.md#L1185) · [Slot mapping](../../src/pos/consensus.cpp#L102) · [Checkpoint creation](../../src/pos/state.cpp#L449) · [Finality condition](../../src/pos/state.cpp#L758)

### Main strengths

- **Activation and transaction replay rules are explicit.** Header and full-block checks enforce the PoW/PoS boundary. The mempool evaluates the next block's rules and clears pre-activation transactions at the handoff. Signing context incorporates network and activation parameters. [Validation flags](../../src/validation.cpp#L585) · [Mempool](../../src/validation.cpp#L742) · [Full-block gate](../../src/validation.cpp#L2109) · [Boundary clearing](../../src/validation.cpp#L2991)
- **Block and vote authorization requires both signatures.** The verifier binds the registered keys, network and signing purpose. Startup checks the required ML-DSA-44 backend. The test matrix includes the backend requirement and conformance tests. [Consensus verifier](../../src/pos/validation.cpp#L24) · [Hybrid verification](../../src/pos/pqcrypto.cpp#L263) · [Startup requirement](../../src/init.cpp#L1368) · [Crypto tests](../../src/test/pos_pqcrypto_tests.cpp)
- **Validators cannot freely choose their payout.** The reward must use the bond's destination, stay within actual fees and carry exactly one matching commitment. Unbonding preserves the withdrawal credential and the full principal, and the confirmation height sets a floor under the wait. [Reward validation](../../src/pos/validation.cpp#L365) · [Principal checks](../../src/consensus/tx_verify.cpp#L365) · [Unlock height](../../src/pos/stake.cpp#L85)
- **Fork choice and local signing have independent safeguards.** A competing branch undergoes branch-local block and UTXO validation. Finality tallies use a specific source, target and snapshot. The wallet synchronously commits a per-bond signing journal before releasing a signature and disables further signing after an ambiguous write. [Branch replay](../../src/validation.cpp#L3121) · [Quorum tally](../../src/pos/state.cpp#L738) · [Journal](../../src/wallet/wallet.cpp#L855) · [Vote signing order](../../src/wallet/staker.cpp#L94)
- **Network and disk work have explicit limits and recovery checks.** A hybrid block can carry up to 192 votes and 16 combined evidence objects. Prefetch is capped at eight blocks and 2 MiB. After the snapshot the node commits state and undo together, and flushes chainstate before pruning finalized undo. [Serialization](../../src/pos/block.h#L21) · [Prefetch](../../src/net_processing.cpp#L81) · [State batch](../../src/txdb.cpp#L286) · [Flush ordering](../../src/validation.cpp#L2954)

### Verification and limits

| Evidence | Result and interpretation |
| --- | --- |
| Exact-revision GitHub Actions | **12 of 12 jobs succeeded** on Ubuntu 24.04, comprising the PQ build and 11 test groups for crypto, eligibility, consensus, recovery, network, wallet, Qt wallet, payments, multisig, messaging and stress. This included the activation, mempool-boundary, partition, crash-recovery and fork-choice regressions. [Run](https://github.com/vergecurrency/verge/actions/runs/52630884494) · [Workflow](../../.github/workflows/pq-tests.yml) · [Test selections](../../test/pq_test_runner.py#L17) |
| Local Windows native tests | The existing `build-msvc/pos-split-tests.exe` passed **73 selected cases and 4,400 assertions** across `pos_state_tests`, `pos_consensus_tests`, `pos_stake_tests`, `pos_storage_tests`, `pos_tx_tests` and `pos_validation_tests`. The other 97 cases in this executable were outside the selection. SHA-256 `bc6b44c4373e2bede5c18173b543a04db71bd24c6ce1b9059674bfa9f3e203d4`. This December 28 binary predates the audited commit. |
| Local Windows regtest | **2 of 2 passed** using disposable wallets. `wallet_pos_unbond.py` checked ordinary unbonding, reconfirmation and wallet reload. `feature_pos_finality_split.py` checked a two-node partition with empty epochs and convergence after reconnection. The first did not cover evidence after unbond confirmation, and the second used fresh data on both nodes. Existing daemon SHA-256 `ed9341936c8ca5bb32f98238abb86b000343008ac275ec1ba8594f38a6a15dfd`. [Unbond regression](../../test/functional/wallet_pos_unbond.py) · [Finality regression](../../test/functional/feature_pos_finality_split.py) |
| Local test orchestration | `python -B -m unittest discover -s test -p pq_test_runner_tests.py` passed all **22** cases. These exercise the runner and its failure handling. |

The source review and existing tests provide evidence about implementation and interoperability. Live validator ownership, online stake, production-scale lock times, release binaries on every platform and old-database-versus-fresh replay remain outside the verified results. The hybrid review covered integration with the established primitives. No live exploit, unauthorized issuance or theft was established by this review.

Signed by OpenAI Codex (GPT-6), 2026-12-29.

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
