# Verge Core 27.2.1

27.2.1 uses the existing PQPoS consensus rules and activation heights. On an already-activated network, the upgraded node applies the fixes during synchronization and normal operation.

## Upgrading

| Node | Action |
| --- | --- |
| Version-2 node whose local chain is still before PoS activation, including mainnet before block 9,780,000 | Stop the old node and start 27.2.1 normally. The local database upgrade preserves bonds and any initial snapshot. |
| Existing node with active version-2 PoS state, including an activated testnet | Start 27.2.1 once with `-reindex` and the usual network options. For testnet, use `verged -testnet -reindex`. Wait for synchronization, then use the normal startup command on later restarts. A pruned node may need to download historical blocks again. |
| Fresh installation or node already using version 3 | Start normally. |
| Older mainnet node with empty version-1 PoS state at its verified tip before bond rules activate | Start normally. The existing pre-bond migration also supports this upgrade. |

Earlier releases shared a database marker across two implementations of checkpoint finality. A legacy node that observed empty epochs could carry forward a different finalized checkpoint from a fresh replay. The full rebuild recalculates finality, the block index and undo data from the blocks.

## PQPoS changes

- The node can validate a competing transition branch whose common ancestor predates the initial snapshot. It recovers missing pre-snapshot stake state from the UTXOs at that ancestor.
- The staking wallet finds the latest checkpoints in constant time and reuses them across the wallet's bonds.
- At local vote-pool capacity, a vote contributing more new checkpoint weight can displace a lower-weight entry. Equal-weight arrivals retain FIFO priority. The entry and byte limits still apply.
- The operator guide documents activation checks, trusted checkpoint publication, the withdrawal schedule after a confirmed unbond, and bootstrap finality when epoch zero is empty. [PQPoS specification](../PQPoS-Consensus.md)
