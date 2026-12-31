# Qwen audit report for Verge PQPoS

Add dated audit entries here after completing the [review procedure](prompt.md).

## 2026-12-30

**Headline.** Re-traced activation and replay, block and vote authentication, stake and accounting, finality and recovery, and networking and operations at `5935b228`. **No new confirmed code defects** were found in the diff `29802161..5935b228` (20 files, +535/−95, reviewed in full) or in the re-traced areas. Two new gaps are recorded: a test-infrastructure gap that blocks every functional and regtest suite on Python 3.12 (QWEN-PQPOS-001) and a build-coverage gap in the MSVC unit-test binary (QWEN-PQPOS-002). 163 unit cases across 17 selections passed with 0 failures and 0 skips, including a live ML-DSA-44 backend and the embedded NIST ACVP vectors.

### Review record

| Item | Record |
| --- | --- |
| Audit date | 2026-12-30 |
| Model identity | This session runs as `qwen4-35b-a3b-ultra` (reasoning effort xhigh), with strata and the Codex CLI harness. |
| Revision | `5935b22893d41a3dcbdb815213f75b98f68b901c`, branch `master` ("fix pq recovery test"), parent `49e69b06`. |
| Delta since last audit | 20 files, +535/−95 since revision `29802161bc6dbb7a3e2b4bb64786825445d4e35c`; every changed line was reviewed. |
| Local changes | No tracked file differs from HEAD (`git diff` and `git diff --ignore-cr-at-eol` are both empty). Pre-existing in the checkout: the ` M src/leveldb` submodule marker (submodule clean at `99b3c03b`) and the untracked `audit-pqpos-2026-12-18/`, `contrib/devtools/plan_pq_sweep.py`, `doc/security-review-2026-11-18.md`, `doc/security-review-progress-2026-11-18.md`, and `wallet.dat`. The working tree was preserved; this report entry is the only change made by the audit. |
| Scope | Activation and replay, block and vote authentication, stake and accounting, finality and recovery, networking and operations. |
| Review type | Defensive implementation audit: source trace at HEAD, fingerprinted Windows binaries, and local unit suites. |

### New findings

| ID | Class | Severity | Summary |
| --- | --- | --- | --- |
| QWEN-PQPOS-001 | Test gap (environment) | Medium (runtime evidence) | Every functional and regtest suite is unrunnable on Python 3.12 because the test framework imports the removed `asyncore` module. |
| QWEN-PQPOS-002 | Coverage gap (build) | Low | The MSVC unit-test binary lacks six autotools/CI-only suites referenced by the runner's consensus and networking groups. |

Neither finding is a consensus-code defect or a documentation discrepancy; both limit the runtime evidence this audit could produce locally.

#### QWEN-PQPOS-001 — functional and regtest suites blocked on Python 3.12

- **Class and severity:** test-infrastructure gap; Medium for runtime evidence, not a code defect.
- **Affected invariant:** none directly. The functional layer (activation boundary, v2→v3 upgrade replay, finality split, unbond wallet flow, empty-snapshot regression) cannot be exercised in this environment, so runtime assurance for those invariants rests on prior CI and audit runs at earlier revisions.
- **Evidence:** from `test/`, `python functional\feature_pos_storage.py --configfile=config.ini --tmpdir=<disposable tmp> --portseed=7150` fails at import time with `ModuleNotFoundError: No module named 'asyncore'` at [mininode.py:16](../../test/functional/test_framework/mininode.py#L16). `asyncore` was removed from the standard library in Python 3.12; only Python 3.12 is installed (pip 3.12.10, msys 3.12.13). No vendored shim exists in-tree; a `pyasyncore` backport under `.git/local-backups/` is access-denied; installing it needs network access and escalation, which was outside this audit's scope. `test/config.ini` exists but still contains unexpanded autotools placeholders, so the config file itself also needs processing.
- **Affected runs:** all functional suites, including `feature_pos_storage.py` (the test HEAD itself modifies), `feature_pos_transition.py`, `rpc_pos_info.py`, `feature_pos_finality_split.py`, and `wallet_pos_unbond.py`.
- **Proposed correction:** vendor a minimal `pyasyncore`/`pyasynchat` compatibility shim into `test/functional/test_framework/`, or guard the import with an actionable error message.
- **Regression check:** run `feature_pos_storage.py`, `feature_pos_transition.py`, and `rpc_pos_info.py` end to end on Python 3.12 or newer.

#### QWEN-PQPOS-002 — MSVC unit-test binary lacks six runner-referenced suites

- **Class and severity:** build/coverage gap; Low; not a code defect.
- **Affected invariant:** none directly. Coverage assurance for the client-version, PoW, main, mining-template, reorg, and net-OOM unit suites is missing from the MSVC build.
- **Evidence:** `build-msvc/pos-split-tests.exe` contains 21 suites (enumerated with `--list_content=HRF`). The runner's `consensus` group references `clientversion_tests`, `pow_tests`, `main_tests`, `mining_template_tests`, and `reorg_tests`; the `network` group references `net_oom_tests` ([pq_test_runner.py:19](../../test/pq_test_runner.py#L19)). Each of the six was individually confirmed absent from the MSVC binary. CI runs the full matrix on Ubuntu.
- **Proposed correction:** add the six suites to the MSVC test project, or document the exclusion so local runs are not mistaken for CI coverage.
- **Regression check:** the CI PQ-test job's suite list matches the `units` entries of every group in `test/pq_test_runner.py`.

### Checks performed

All commands ran at HEAD `5935b228` on Windows. Boost test output was captured with `cmd /c` redirection because PowerShell pipelines do not capture it.

| # | Check | Command | Result |
| --- | --- | --- | --- |
| 1 | Revision | `git rev-parse HEAD` | `5935b22893d41a3dcbdb815213f75b98f68b901c` (master) |
| 2 | Tree state | `git status --porcelain`, `git diff`, `git diff --ignore-cr-at-eol` | No tracked content changes; pre-existing markers listed in the review record |
| 3 | Suite inventory | `cmd /c "build-msvc\pos-split-tests.exe --list_content=HRF > %TEMP%\pq-list.txt 2>&1"` | 21 suites present |
| 4 | Runner unit groups (eligibility, consensus, crypto, recovery) | `& .\build-msvc\pos-split-tests.exe --run_test=<suite>` × 14 | All exit 0; 147/147 cases |
| 5 | PQ-required selections | `$env:VERGE_TEST_REQUIRE_PQ="1"` with `--run_test=pos_pqspend_tests`, `wallet_tests/staking_signing_journal_*`, `audit_review_tests` | 12/12, 2/2, 2/2; all exit 0 |
| 6 | ML-DSA-44 backend liveness | `VERGE_TEST_REQUIRE_PQ=1` with `--run_test=pos_pqcrypto_tests` | 10/10, so `MLDSA44Available()` is true (OpenSSL 3.5+ with ML-DSA); fail-closed behavior covered by `backend_availability_and_fail_closed` |
| 7 | Runner self-test | `python pq_test_runner_tests.py -v` from `test/` | 22/22 OK, exit 0 |
| 8 | Daemon version | `src\verged.exe --version` | "Verge Core Daemon version v27.2.1", matching configure.ac |
| 9 | Functional attempt | `python functional\feature_pos_storage.py --configfile=config.ini --tmpdir=<disposable tmp> --portseed=7150` | Blocked; see QWEN-PQPOS-001 |

Per-suite counts for check 4: pos_pqcrypto 10, pos_public_eligibility 5, pos_consensus 17, pos_stake 6, pos_crypto 5, pos_vrf 3, pos_block 23, pos_assembler 8, pos_primitives 9, pos_validation 11, pos_state 22, pos_tx 10, pos_votepool 10, pos_storage 8. Checks 4 and 5 together: **163 cases, 17 selections, 0 failures, 0 skips**. The crypto group includes the embedded NIST ACVP ML-DSA-44 vectors (`nist_acvp_key_generation`, `nist_acvp_external_pure_verification`) from [mldsa44.json](../../test/data/mldsa44.json).

### Binary provenance

Hashes were recomputed at audit time on 2026-12-30.

| Binary | Bytes | Modified (local) | SHA-256 |
| --- | --- | --- | --- |
| `build-msvc/pos-split-tests.exe` | 19,263,488 | 2026-12-29 23:50:06 | `029943C514F9EB886EEDE7C80643ABD6F1F258AAB7B51253EAF647A4EA8A79A9` |
| `src/verged.exe` | 20,124,160 | 2026-12-29 23:50:06 | `EF525660996DF870BB2E8C598924EAD5B365EFF8E615F0FFE5D1B841E2BF7C96` |
| `src/verge-cli.exe` | 4,828,160 | 2026-12-29 23:50:03 | `9FDF301B7886C9BEDFEE95D902C0C5E1807F038E6D36D5B2030B252018B09D8C` |

Build timeline: sources were last edited 2026-12-29 23:49 and the binaries linked 23:50, with commits at 00:11 and 01:22. HEAD `5935b228` changes no compiled file (only `test/functional/feature_pos_storage.py`), so the binaries correspond to the revision under review. No rebuild was performed. Running the tests requires `build-msvc\deps\bdb\bin` and `build-msvc\deps\openssl\bin` on `PATH`.

### Blocked, unrun, and coverage limits

- **Functional and regtest suites: all blocked (QWEN-PQPOS-001).** Named but unrun: `feature_pos_storage.py` (HEAD's own modified test), `feature_pos_transition.py`, `rpc_pos_info.py`, `feature_pos_finality_split.py`, `wallet_pos_unbond.py`, and the remaining functional suites.
- **Six unit suites absent from the MSVC binary (QWEN-PQPOS-002):** `clientversion_tests`, `pow_tests`, `main_tests`, `mining_template_tests`, `reorg_tests`, `net_oom_tests`. CI covers these on Ubuntu.
- **Outside the audit's groups:** the `smsg` and `smsg_pq` suites (messaging group) and the `memory_usage` and `scheduler` suites (referenced by no runner group) exist in the binary but were not run; the `wallet`, `messaging`, `gui`, `multisig`, `payments`, and `stress` groups were not run in full, the only selections taken from them being the wallet signing-journal selection and `pos_pqspend_tests` noted above.
- **No live-network, pruned-node, or multi-node load tests** were performed.

### Security reporting policy

Per [SECURITY.md](../../SECURITY.md), High and Critical findings go to @vergecurrency on X; everything else goes to a GitHub issue. This audit confirms no new High or Critical finding, so the in-repo entry follows policy.

### Scope of conclusions

Source-level conclusions apply to revision `5935b22893d41a3dcbdb815213f75b98f68b901c` reviewed on Windows. Runtime conclusions apply to the fingerprinted 2026-12-29 MSVC build above. The functional layer was not re-run in this audit; the functional and regtest suites are blocked locally (QWEN-PQPOS-001), and the local runtime evidence is limited to the 163-case unit pass recorded above.

Signed by qwen4-35b-a3b-ultra on 2026-12-30.
