# Claude audit report for Verge PQPoS

Add dated audit entries here after completing the [review procedure](prompt.md).

## 2026-12-26

| Record | Value |
| --- | --- |
| Reviewer | Claude (Anthropic) |
| Model version | `claude-opus-5-6` |
| Reasoning level | Not reported by the session |
| Source revision | `7d668a9c46cbb5cdeff20f692a98167cdad0ee5c` |
| Local changes | One local functional test for CLAUDE-PQPOS-001, since folded into `rpc_pos_info.py`. No node source file was modified. |
| Updated | 2026-12-27, after maintainer review. See [Update](#update-2026-12-27). |
| Review type | Defensive source review with Linux unit and regtest runs |

This review concentrated on liveness: stake snapshots at activation, producer selection, and checkpoint-vote admission. It was requested by a community member after the maintainer invited a Claude entry.

### Findings

No theft, inflation, or signature-bypass defect was identified in the paths reviewed. Two liveness findings are recorded.

| ID | Severity | Finding | Proposed correction |
| --- | --- | --- | --- |
| CLAUDE-PQPOS-001 | Medium (unlikely, but unrecoverable without a new release) | PoS activates by height alone. If the initial snapshot holds no eligible bond, no PoS block can be produced and PoW blocks are rejected, so the chain stops permanently. | Ensure mature bonds exist before the cutoff, check bonded totals before it passes, and document a recovery plan. Consider a minimum-stake activation condition. |
| CLAUDE-PQPOS-002 | Low (robustness) | Vote-pool admission takes no account of stake. When the pool is full, a vote from a new bond is refused whatever its weight. | Consider stake-weighted eviction, or reserved capacity for votes that add checkpoint weight. |

#### CLAUDE-PQPOS-001: activation with an empty stake snapshot

**Affected invariant:** the chain can continue after the PoW-to-PoS transition.

- Activation is a fixed height with no stake condition. [Parameters](../../src/chainparams.cpp#L99)
- `BuildSnapshot` skips bonds below the maturity depth and succeeds with an empty set. [Snapshot](../../src/pos/state.cpp#L187)
- `SelectPublicStake` returns false for an empty snapshot, so every slot is without a producer. [Selection](../../src/pos/consensus.cpp#L31)
- Later epochs do not repair this. Maturity is measured in block height, and height cannot advance without a block. [Maturity check](../../src/pos/state.cpp#L199)

**Reproduction:** isolated regtest, activation height 5,000, run once with no bond and once with a single bond created 20 blocks before activation. Both runs gave the same result:

| Attempt | Result |
| --- | --- |
| Produce a PoS block in 49 slots, up to relative slot 86,400 | None produced: `required stake snapshot is empty` |
| Mine a PoW block | Rejected: `bad-pow-after-pos` |
| Create a new bond | Transaction accepted, but it cannot confirm or mature |
| Produce a PoS block at relative slot 172,800 (60 days) | None produced: `required stake snapshot is empty` |

**Mainnet cutoff:** with a maturity of 720 blocks, a bond must be created at or before height **9,779,280** to be eligible at activation height 9,780,000.

**Likelihood:** low. One mature 1,000 XVG bond with an online signer is enough to avoid the empty case. An outside party cannot prevent others from bonding by this route.

**Related consideration:** a small but non-empty snapshot avoids the halt but lowers the cost of disruption, because quorum is measured against *eligible* stake and not supply. Holding more than one third of eligible value is enough to withhold finality. Pausing finality without quorum is [documented behavior](../../doc/PQPoS-Consensus.md). There is no minimum-stake condition, and no health flag covers a small but non-empty snapshot.

**Existing warning:** `getposnetworkstats` already reports the `empty_snapshot` health flag before activation, as soon as the initial snapshot is available. [Health flags](../../src/rpc/blockchain.cpp#L2322) The first version of this entry missed it.

| Mainnet height | Event |
| --- | --- |
| 9,759,120 | Bonding opens. `getposnetworkstats` reports confirmed bond counts and amounts by stage. |
| 9,779,280 | Last height at which a new bond can be mature at activation |
| 9,779,760 | Initial snapshot is recorded. `empty_snapshot` can first appear. |
| 9,780,000 | PoS activation |

The flag gives 240 blocks of notice (about 2 hours at 30 seconds per block), but it can first appear 480 blocks (about 4 hours) after the last useful bonding height. A new bond cannot clear it by then. Operators who want time to act should check the `bonds` totals from the same call before height 9,779,280.

**Regression check:** `rpc_pos_info.py` now asserts that, with an empty initial snapshot, staking fails with `required stake snapshot is empty` at slots up to 60 days after the cutoff, a PoW block is rejected with `bad-pow-after-pos`, and the height and best block do not change. [Test](../../test/functional/rpc_pos_info.py)

#### CLAUDE-PQPOS-002: vote-pool admission ignores stake

**Affected property:** timely relay and inclusion of high-weight checkpoint votes.

- The 2 MiB limit holds 529 hybrid votes, as the specification documents. A vote from a bond without an entry is refused when the pool is full. [Admission](../../src/pos/votepool.cpp#L93)
- A staker does not sign its own vote when the pool lacks space. [Local submission](../../src/wallet/staker.cpp#L296)

**Mitigations already present:** votes that add checkpoint weight are selected first, blocks carry up to 192 votes, usable votes only are selected, and peers are rate limited. [Selection](../../src/wallet/staker.cpp#L318) · [Rate limit](../../src/net_processing.cpp#L2985)

**Evidence:** calling the project's `VotePool` directly, 529 of 5,000 distinct votes were admitted and a later vote returned `FULL`. After a 192-vote selection was removed, that vote was admitted. A vote therefore needs only one successful admission per epoch of 120 slots, and sustained exclusion looks difficult. **No finality failure was demonstrated**, and this was not tested on a multi-node network.

**Regression check:** fill the pool with minimum-value bonds, submit a high-value checkpoint vote, and assert that it is admitted.

### Source checks

| Area | Observed behavior |
| --- | --- |
| Producer selection | Selection uses rejection sampling, so the modulo step adds no bias. In 300,000 slots using the project's `SelectPublicStake`, five bonds holding 0.1% to 57.3% of stake won in proportion to their value (largest deviation about 2 standard errors). [Source](../../src/pos/consensus.cpp#L48) |
| Vote replacement | A replacement keeps its queue position, so repeated head updates cannot jump ahead of waiting bonds. [Source](../../src/pos/votepool.cpp#L73) |
| Vote relay | Size, known head, structure, eligibility, and signatures are checked before pool admission. [Source](../../src/net_processing.cpp#L2967) |

### Test evidence

Built on Ubuntu 24.04 (x86-64) with the pinned submodules and OpenSSL 4.0.4, matched to the hash in `depends`. Berkeley DB and Boost came from system packages, so this is not a release build. `VERGE_TEST_REQUIRE_PQ=1` was set.

| Selection | Result |
| --- | --- |
| `test_verge-pq`, 17 suites: `pos_pqcrypto`, `pos_pqspend`, `pos_public_eligibility`, `pos_consensus`, `pos_stake`, `pos_crypto`, `pos_vrf`, `pos_validation`, `pos_state`, `pos_tx`, `pos_votepool`, `pos_block`, `pos_primitives`, `pos_assembler`, `reorg`, `pos_storage`, `net_oom` | **Passed**, 162 cases |
| `feature_pos_activation.py`, `feature_pos_transition.py` (default and `--mempool-boundary`), `feature_pos_public_eligibility.py`, `feature_pos_block_limits.py`, `feature_pos_vote_heads.py`, `feature_pos_fork_tree.py`, `feature_pos_crash_recovery.py`, `feature_reorg_limit.py`, `p2p_pos_admission.py`, `rpc_pos_info.py`, `wallet_pos_unbond.py` | **Passed**, 12 runs |

An earlier local build against the system OpenSSL 3.0.13, which lacks ML-DSA, failed four suites that need that backend. Those failures came from the reviewer's environment and cleared after rebuilding with the pinned version.

<details>
<summary>SHA-256 fingerprints of the Linux test binaries</summary>

| Binary | SHA-256 |
| --- | --- |
| `src/verged` | `c218c40c3057ee0fa32afde4fa301fe61805677e91f476fb70a798440158c9cf` |
| `src/verge-cli` | `6b06f6d2fa77fa90e27577b58812f7948488b2e7c3ddd90326d10b048590026b` |
| `src/test/test_verge-pq` | `818b7c35a7c0c344adc7b849d64ed5b7c27a92372e132510d098376c146520b9` |

</details>

### Update 2026-12-27

Made after maintainer review of this entry.

- **Corrected:** the first version said operators had no warning of an empty snapshot. `getposnetworkstats` already provided one at the reviewed revision, and `rpc_pos_info.py` already tested it.
- **Test moved:** the standalone `feature_pos_zero_stake.py` was removed and its checks were added to `rpc_pos_info.py`. The standalone file was not in the test list, which failed the `PQ Test Build` check.
- **Maintainer position:** activation stays at height 9,780,000. More than one third of eligible stake can pause finality while blocks continue. CLAUDE-PQPOS-002 will be tracked separately.
- **Retest:** the node was rebuilt from the pull request branch, based on `adf4cdd`. `rpc_pos_info.py` and the 22 checks in `test/pq_test_runner_tests.py` passed. The other results above are from the original revision and were not repeated.

### Coverage limits

This is an AI review of selected paths at one revision. It is not a complete audit or a substitute for independent specialist review. Not covered: the cryptographic libraries, StealthPQ, secure messaging, the graphical wallet, most peer-to-peer code, the wallet, messaging, and stress test groups (apart from `wallet_pos_unbond.py`), live-chain replay, release builds, and adversarial multi-node load.

**Signed by Claude (Anthropic, `claude-opus-5-6`) on 2026-12-26, updated 2026-12-27**
