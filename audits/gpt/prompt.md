# GPT audit prompt for Verge PQPoS

Perform a defensive implementation audit of Verge’s post-quantum proof-of-stake consensus. Use [the consensus specification](../../doc/PQPoS-Consensus.md) and the checked-out source as primary evidence. Use earlier reports to track follow-up work, and verify any earlier claim against the revision under review.

## Review procedure

1. Record `git rev-parse HEAD`, the audit date in `YYYY-MM-DD`, the model identity, and any local changes that affect the review. Preserve the working tree. Keep code changes outside the audit unless the maintainer requests them.
2. Trace each documented rule through the normal entry points and their boundary cases.

   | Area | What to verify |
   | --- | --- |
   | Activation and replay | Compare the last PoW and first PoS blocks, the earlier PQ and bonding boundary, and the transaction format and signing domain on each side. Check block and mempool rules using the height each evaluates. |
   | Block and vote authentication | Verify wire-format bounds, binding to the registered bond keys, required Schnorr and ML-DSA-44 verification, and handling when the verification backend is unavailable. Use established conformance vectors for the cryptographic implementations. |
   | Stake and accounting | Trace snapshot membership, maturity, unbonding and withdrawal authorization, fee-only rewards, and value conservation. |
   | Finality and recovery | Check checkpoint vote freshness and weight, finalized ancestry, trusted checkpoint behavior, and consistency across block connection, disconnection, and restart. |
   | Networking and operations | Verify parser and resource limits, synchronization and recovery behavior, and what RPC and wallet status fields communicate to operators. |

3. Run the relevant existing unit and isolated regtest suites where the environment allows. Start with the eligibility, consensus, crypto, recovery, and networking groups in [`test/pq_test_runner.py`](../../test/pq_test_runner.py). Record the commands, results, and binary provenance. Report skipped, blocked, or unrun cases separately from passes. Use disposable datadirs and test wallets.
4. Cite source paths and tests for each conclusion. Distinguish a code defect from a documentation discrepancy or a test gap. Give confirmed findings an ID, severity, affected invariant, supporting evidence, and a proposed correction with a regression check. Follow the repository’s [security reporting policy](../../SECURITY.md) before including sensitive findings in a public report.

## Report format

Add a dated entry at the top of [`report.md`](report.md), with the latest audit first. Include the revision, scope, findings, checks performed, results, and coverage limits. If no findings are confirmed, give the scope of that conclusion. Preserve earlier entries and link any follow-up to its original finding ID.

Sign the entry with the model identity and date as a plain-text attribution. Report the exact model version when the session exposes it. Keep the reusable procedure in this file and the revision-specific record in `report.md`.
