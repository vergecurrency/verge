<!-- Copyright (c) 2026 The Verge Core developers -->

# Verge PQ PoS Consensus Specification

Mainnet PQ spending and bond rules activate at height 9,759,120, followed by PQ PoS at height 9,780,000. Public testnet uses the same PQ PoS rules at height 5,000. This document specifies the network parameters, consensus rules, formats and operator behavior.

## Scope

Verge remains proof of work before a network-specific activation height. Beginning with the block at `nPoSActivationHeight`, proof-of-work blocks are invalid and every new block must satisfy the proof-of-stake rules below. A single implementation serves mainnet, public testnet and regtest with their network-specific activation parameters.

This transition does not mint new XVG. A valid PoS block may claim at most the transaction fees in that block. An empty block therefore pays zero.

## Confirmed Parameters

| Parameter | Configured value |
| --- | ---: |
| Target slot duration | 30 seconds |
| Minimum staking output | 1,000 XVG |
| Stake maturity | 720 confirmations |
| PoS subsidy | 0 XVG |
| Producer reward | Current block transaction fees only |
| Future-time tolerance | No future canonical slot |
| Staking authorization | Delegated staking keys |
| Principal maturity after staking | Preserved |
| Fee reward staking eligibility | 720 confirmations |
| Eligible producers | Public stake-weighted selection: one winner per slot |
| Bonding | Automatically created after staking opt-in |
| Delegation granularity | Entire bonded UTXO |
| Unbonding lock | 20,160 accepted blocks |
| Initial epoch seed | Tagged hash of network ID, activation height, genesis hash, and post-snapshot PoW entropy |
| Post-activation PoW fallback | None |
| Mainnet activation height | 9,780,000 |
| Mainnet bond-rules height | Derived from activation minus unbonding and stake maturity; 9,759,120 |
| Testnet activation height | 5,000 |
| Testnet pre-activation PoW subsidy | 500,000 test XVG per block |
| Testnet bond-rules height | 1 |
| Regtest activation | Disabled unless -posactivationheight=<height> is set |
| Public eligibility and hybrid PQ authentication | Mandatory for PoS on every network |

All amounts are evaluated in base units. A staking output exactly equal to 1,000 XVG is eligible.

## Activation

Each network has an explicit `nPoSActivationHeight` and an earlier or equal
`nPoSBondRulesHeight`. Reserved bond and unbond scripts are interpreted by
consensus only at and after the bond-rules height, which provides a deliberate
upgrade boundary instead of changing the meaning of scripts for legacy miners
immediately. Public testnet activates bond rules at
height 1 and PoS at height 5,000. Mainnet schedules bond rules at height
9,759,120 and PoS at height 9,780,000. PQ spending and hybrid bond
registration start at the bond-rules height; all PoS blocks require public
eligibility and Schnorr/ML-DSA-44 authentication. There is no selectable
classical-PoS fallback. The mainnet bond-rules height
is derived from the activation height
minus the configured unbonding window and stake maturity, so changing the
activation constant keeps the pre-bonding window aligned.

On mainnet, the initial stake snapshot is recorded at height 9,779,760. A bond
must be created by height 9,779,280 to satisfy stake maturity at activation and
must remain unspent through the snapshot. Block 9,779,999 is the last valid
PoW block; block 9,780,000 must be produced by an eligible PoS bond.

During the bonding window, compare `getposnetworkstats` on independently
synced nodes at the same tip. The `activation_readiness` object reports
`last_bond_height`, `blocks_remaining`, and the count and amount in
`projected_stake`. Check each participating validator's bond confirmation
height and signing readiness before the cutoff. After snapshot capture,
compare the `source_height`, `root`, `bonds`, and `value` in
`getposinfo.initial_snapshot`. Signer availability requires a separate
check with the operators.

On testnet, the initial stake snapshot is recorded at height 4,760. A bond
must be created by height 4,280 to satisfy stake maturity at activation and
must remain unspent through the snapshot. Block 4,999 is the last valid PoW
block; block 5,000 must be produced by an eligible PoS bond. PoW blocks at
heights 1 through 4,999 may claim 500,000 test XVG each, allowing up to
2,499,500,000 test XVG of pre-transition issuance, excluding genesis. PoS
still has no subsidy. Mainnet and regtest subsidy schedules are unchanged.
Testnet uses message-start bytes `b5 7a 5a 6e`. Network magic isolates P2P traffic; it does
not reset stored blockchain or wallet data.

Testnet sets minimum chain work, assume-valid and chain transaction estimates
to zero. Keep mainnet data and wallet backups separate from testnet data.

Regtest activation is disabled by default and requires `-posactivationheight=<height>` (minimum 721). The override is rejected on testnet and mainnet. Automated tests use small explicit heights, while manual regtest networks may choose an upcoming height.

## Deployment Portability

The same PoS implementation serves regtest, public testnet, and mainnet. Network parameters select activation heights, slot duration, maturity, minimum stake and checkpoint intervals. Public eligibility and hybrid authentication are mandatory on every network; consensus behavior follows the configured parameters rather than special-cased network names.

Regtest exposes deterministic test controls and an activation-height override that are unavailable on public networks. Mainnet and public testnet use the same implementation with their configured network parameters.

Mainnet, testnet and regtest share the same database record formats, block
serialization, wallet staking records, RPC schemas and P2P message formats.
Network IDs and activation parameters determine where and when those rules
apply.

Wallet staking is explicitly opt-in and disabled by default. `setstaking true`
persists the preference and automatically bonds all mature spendable funds above
the wallet's saved reserve balance. `setstaking true 10000` keeps 10,000 XVG
liquid; omitting the reserve uses the saved value, which defaults to zero.
Automatic bonding splits fragmented balances into size-limited transactions,
selecting at most 100 inputs per batch and budgeting their maximum signed size.
The saved reserve applies to the total mature unbonded balance across batches.
A pending bond pauses additional batches until it confirms. Newly created bonds
still require stake maturity and the delayed snapshot before production.
The daemon equivalents are `staking=1` and `stakingreservebalance=10000`. Locking an
encrypted wallet pauses bonding and signing without changing the preference.
The Qt wallet exposes the same per-wallet policy under Wallet options as
automatic staking and the amount to keep available.
Automatic bonding creates wallet-encrypted delegated signing credentials and
wallet-controlled reward and withdrawal destinations. These
include independent ML-DSA-44 keys and a secp256k1 signing key; eligibility is
public and does not use a VRF key. The lower-level `createbond` RPC remains
available for explicit delegation. `unbond` preserves the complete principal in the consensus unbond
script and funds its transaction fee from separate wallet inputs.
At activation:

1. The block at height `nPoSActivationHeight - 1` is the final PoW block.
2. The block at `nPoSActivationHeight` must be PoS.
3. Bond and unbond consensus rules activate at `nPoSBondRulesHeight`. Wallets refuse to create either transaction before that height. The interval between bond activation and PoS activation lets operators prepare mature bonds while PoW still secures the chain.
4. A bond must satisfy the 720-confirmation maturity rule and appear in the stake snapshot selected two epochs before its first eligible PoS epoch. Merely bonding immediately before activation does not bypass either delay.
5. The initial epoch seed is a domain-separated SHA-256 commitment to the network identifier, activation height, network genesis hash, and an ordered accumulator of every accepted PoW block hash after the initial stake snapshot through the final PoW block. The validator set is therefore fixed before the seed is known. A final PoW producer can withhold its own candidate block, but cannot select new bond keys or outpoints after learning the completed seed without reorganizing the snapshot.
6. Existing unbonded UTXOs remain spendable but are not eligible stake until explicitly bonded.
7. PoW difficulty and algorithm-frequency rules no longer determine validity after activation.
8. No emergency PoW fallback exists after activation. If no valid PoS producer is available, the chain pauses until an eligible producer returns.
9. Old nodes remain on incompatible PoW consensus. This is intentionally a hard fork.

### Post-Fork Transaction Replay Protection

The transition includes explicit two-way transaction replay protection.
PoS block-version enforcement prevents legacy PoW blocks from
entering the upgraded chain, but it does not by itself prevent an ordinary
transaction spending a shared pre-fork UTXO from being confirmed independently
on both chains.

Beginning with the activation block, every transaction, including the
coinbase-like fee reward, must use PoS transaction format 5, identified by the
reserved `nVersion` value `0x05475658`. Its wire encoding is
`nVersion || nTime || marker || vin || vout || nLockTime`, where the marker is
the uint32 value `0x47565800`. The version serializes as bytes `58 56 47 05`
(`XVG\x05`) and the marker as `00 58 56 47` (`\0XVG`). The marker's first byte
causes a legacy parser to decode an empty input vector and reject the transaction.
Upgraded nodes reject the reserved version before activation,
reject every other transaction version after activation, and reject protected
encodings whose marker is absent or non-canonical. This envelope protects
signatureless and nonstandard scripts as well as ordinary signed spends.

#### Transaction And Signer Integration Specification

"Format 5" names this revision of the protected transaction format; it does
not mean that `nVersion` is the integer 5. Implementations must use the exact
reserved value and field order below. All fixed-width integer fields use
little-endian encoding, and vectors use the existing canonical CompactSize
encoding.

| Field | Encoding |
| --- | --- |
| `nVersion` | signed 32-bit `0x05475658`; bytes `58 56 47 05` |
| `nTime` | unsigned 32-bit little-endian |
| replay marker | unsigned 32-bit `0x47565800`; bytes `00 58 56 47` |
| `vin` | CompactSize count followed by unchanged transaction inputs |
| `vout` | CompactSize count followed by unchanged transaction outputs |
| `nLockTime` | unsigned 32-bit little-endian |

The transaction ID remains the double-SHA-256 hash of this complete canonical
wire serialization, including the replay marker. The envelope preserves
existing input/output structures, legacy addresses and legacy spending paths.
Legacy `CHECKSIG` and `CHECKMULTISIG` spends use strict-DER secp256k1 ECDSA
signatures followed by a one-byte hash type. Native PQ scripts, addresses and
their separate ML-DSA signature domain are specified below; they do not turn
legacy outputs into PQ-protected outputs.

The post-fork hash type must set `SIGHASH_POS_FORKID = 0x40`. Consequently the
standard values are `0x41` for `SIGHASH_ALL`, `0x42` for `SIGHASH_NONE`, and
`0x43` for `SIGHASH_SINGLE`; `SIGHASH_ANYONECANPAY = 0x80` may be ORed with
any of them. The complete hash type, including `0x40` and optionally `0x80`,
is used by the existing signature serializer and is serialized as a signed
32-bit little-endian value at the end of its preimage.

For non-witness (`SigVersion::BASE`) inputs, calculate the digest as follows:

```text
hash_type      = base_hash_type | 0x40 [| 0x80]
legacy_preimage = LegacySignatureSerialize(
    nVersion, nTime, vin, vout, nLockTime,
    scriptCode, input_index, hash_type
) || int32_le(hash_type)
legacy_hash    = SHA256d(legacy_preimage)

domain_preimage =
    ASCII("VergePoS/TxSignature/v1") ||
    uint32_le(network_id) ||
    int32_le(activation_height) ||
    uint256_wire(legacy_hash)

pos_signature_hash = SHA256d(domain_preimage)
```

`LegacySignatureSerialize` is the existing Verge BASE signature algorithm,
including its established `SIGHASH_NONE`, `SIGHASH_SINGLE`,
`SIGHASH_ANYONECANPAY`, script replacement, and sequence handling. It commits
to the protected `nVersion` but does not insert the replay marker between
`nTime` and `vin`. The marker is a fixed invariant implied by the reserved
version and is independently required by transaction deserialization and
consensus. `uint256_wire` means the 32 raw bytes used by Verge serialization,
which are the reverse of the conventional big-endian hash hex displayed by
RPCs. The ASCII domain tag has no terminating NUL byte.

Network identifiers are `1` for mainnet, `2` for testnet, and `3` for regtest.
An external signer must obtain the configured activation height from the
applicable release's chain parameters. Each signature is valid only for the
network and activation height to which it commits.

The fixed transaction signature-hash vector in
`src/test/pos_crypto_tests.cpp` uses these inputs. Its synthetic activation
height of 15,000,000 is fixed independently of the mainnet activation schedule
so that this published cryptographic vector remains stable:

| Parameter | Value |
| --- | --- |
| Network ID | `1` |
| Activation height | `15,000,000` |
| Private key used to derive `scriptCode` | scalar `1`, compressed public key |
| `scriptCode` | `76a914751e76e8199196d454941c45d1b3a323f1433bd688ac` |
| Spent amount | `25,000,000` base units (`25 XVG`) |
| Transaction version | `0x05475658` |
| Transaction time | `1,700,000,000` |
| Input | transaction ID `01`, output `0`, sequence `0xffffffff` |
| Output | `24,990,000` base units to `OP_TRUE` |
| Lock time | `0` |
| Input index | `0` |
| Hash type | `0x41` (`SIGHASH_ALL | SIGHASH_POS_FORKID`) |
| Expected displayed signature hash | `f01c4c99170e98487365ecf490cdc61bd33840bed7ba6f44c2297bad31f4c289` |

The corresponding unsigned transaction and intermediate hash vectors are:

```text
unsigned transaction wire serialization:
5856470500f15365005856470101000000000000000000000000000000000000000000000000000000000000000000000000ffffffff0130517d0100000000015100000000

legacy signature preimage:
5856470500f15365010100000000000000000000000000000000000000000000000000000000000000000000001976a914751e76e8199196d454941c45d1b3a323f1433bd688acffffffff0130517d010000000001510000000041000000

legacy hash (displayed big-endian):
815bf116067f4ae405eb21049e51d4a50f055b838c4dc3101da00c50dca86fe1

domain preimage (contains legacy hash in uint256 wire order):
5665726765506f532f54785369676e61747572652f763101000000c0e1e400e16fa8dc500ca01d10c34d8c835b050fa5d4519e0421eb05e44a7f0616f15b81

final signature hash (displayed big-endian):
f01c4c99170e98487365ecf490cdc61bd33840bed7ba6f44c2297bad31f4c289
```

Use this fixed consensus vector to verify the signature-hash implementation
in hardware wallets, offline signers and exchange signing systems.

Every signature evaluated after activation must additionally set hash-type bit
`0x40` and use the versioned Verge PoS signature-hash domain. The legacy
signature hash is wrapped as
`SHA256d("VergePoS/TxSignature/v1" || network_id || activation_height || legacy_hash)`,
using canonical serialization for the numeric fields. Legacy transaction
signatures are invalid in post-activation blocks, while the format 5 envelope
makes post-activation transactions invalid under legacy PoW validation.
Before PoS activation, the transaction envelope and legacy signature domain
retain their historical form. PQ script rules can activate earlier at the
separate bond-rules height, as specified below. Existing pre-activation UTXOs
remain spendable after activation without first moving balances.

The wallet and signing RPCs select the signature domain for the block height
at which the transaction is being prepared. At activation, nodes revalidate
the mempool and remove transactions valid only under the pre-activation rules.
Submitting one after activation returns `legacy-tx-after-pos-activation`.
Recreate and sign the transaction for the new rules. The same signature-domain
rule applies to hardware wallets, offline signers, multisig, P2SH, bonding,
unbonding and fee funding.

The fixed vectors and replay tests in `src/test/pos_crypto_tests.cpp` cover the
transaction encoding, signature domain and network commitment. The tests check
replay protection in both directions. The functional test
`test/functional/feature_pos_activation.py` checks transaction handling across
the activation boundary.

## Block Representation

The combination of the dedicated PoS version bit and zero `nBits` identifies a PoS header. The bit alone is insufficient: legacy PoW versions may carry that bit, but valid PoW always has nonzero difficulty. A PoS header appends a 32-byte `hashPoSData` commitment to the canonical PoS extension encoding described below; historical PoW headers retain their original 80-byte serialization and Scrypt block-ID hashing, including when that bit is set. The same discriminator is used for wire and disk decoding, hashing, block indexes, relay, and validation on every network. After activation, the five PoW algorithm version encodings are invalid for new blocks.

For `hashPoSData`, serialize the extension in canonical wire order with
authentication signatures normalized, then apply the `POS_DATA` tagged hash.
In version 1, only the producer authorization's 64-byte Schnorr signature is
zeroed; vote and evidence signatures remain committed. In version 2, both
Schnorr and ML-DSA signatures are zeroed throughout the producer authorization,
votes and evidence. The version-2 vote and evidence roots use the same
normalization. Unsigned fields and public keys remain committed.

Full signatures remain mandatory wire data and must verify independently.
Signature-only variants cannot create a different candidate ID within these
normalization rules. A missing or invalid authentication signature is a corrupt
candidate body, not proof that its signature-independent block ID is permanently
invalid. Conflicting unsigned candidate headers remain evidence-eligible.

Historical blocks through activation height minus one retain their original header interpretation and proof-of-work validation. At and after activation, the PoS version bit is mandatory, proof-of-work blocks are invalid, and both nBits and nNonce must be zero. The in-memory null-header sentinel uses nVersion equal to zero so a valid PoS header with zero nBits is not mistaken for an empty object. PoS timestamps must be exact 30-second slot boundaries, must map to a slot strictly later than the parent block's slot, and cannot exceed the canonical slot containing network-adjusted time; skipped slots remain valid.

The first transaction uses the coinbase structure. It creates no subsidy and may pay at most the block's transaction fees to the owner-controlled reward destination committed by the selected bond.

A consensus-defined stake proof references one bond outpoint without itself spending or recreating principal. It commits to the outpoint, slot, stake snapshot, public eligibility output, and delegated staking public key; authorization and checkpoint votes are serialized separately. Unbonding moves principal to a locked withdrawal output while already frozen snapshots can still select its retained credentials.

Serialization and signing domains require fixed cross-platform test vectors. Witness serialization is not used.

### Header Relay Encoding

PoS `headers` messages contain the canonical extended header, an empty
transaction vector, and an empty legacy block-signature vector. They never
contain the PoS extension itself. The 32-byte commitment binds the extension
using the version-specific signature normalization above. Changes to unsigned
stake proofs, authorizations, votes or evidence change the block ID; normalized
signature bytes do not.

A PoS header is only a locator for its full block and cannot become a
fork-choice candidate by itself. Header relay stops after one PoS header. A
node requests and fully validates that block before accepting a PoS descendant
header, preventing unauthenticated header chains from poisoning best-header
state or consuming unbounded index memory.

The same rule applies to compact-block announcements: a PoS compact header is
treated only as a locator and the full block is requested. A peer that announces
but withholds that full block is disconnected after 60 seconds so another peer
can supply it.

An otherwise well-formed announcement for the next canonical slot can arrive
slightly before the receiver's adjusted clock reaches that slot. This is not
peer misconduct. Each peer may have at most one such header deferred for up to
60 seconds; duplicate or replacement announcements do not extend that deadline.
When the slot arrives, normal header checks run again and the full block is
requested once. Announcements farther than one slot ahead are ignored, not
queued. Deferred headers never enter the block index or fork-choice state,
and actual blocks still cannot be accepted ahead of the current canonical
slot. Duplicate announcements for an outstanding block request neither resend
that request nor reset its 60-second withholding timeout.

### PoS Block Extension Limits

PoS uses version bit `1 << 15` together with zero `nBits`, which distinguishes it from valid legacy PoW even when that version bit is set. The conditional PoS block extension follows the existing transaction vector and block-signature field and contains canonical stake-proof, checkpoint-vote, and equivocation-evidence objects.

| Field | Consensus limit |
| --- | ---: |
| PoS serialized block size, including all extensions | 8,000,000 bytes |
| PoS block weight | 32,000,000 weight units |
| PoS signature-operation cost | 640,000 |
| Reserved VRF key/proof fields | 33/81 zero bytes |
| Public selection output | exactly 32 bytes |
| BIP340 block or vote signature | exactly 64 bytes |
| Additional ML-DSA-44 signature | exactly 2,420 bytes |
| Checkpoint votes per block | 192 |
| Equivocation evidence records per block | 16 maximum |

The larger block limits begin exactly at `nPoSActivationHeight`, not at the
earlier bond/PQ rules height. Historical PoW blocks retain their 4,000,000-weight
and 80,000-sigop limits (effectively 1 MB without witness). Individual transaction
limits and standardness policy are unchanged. Slot duration, epoch length and
bond lifecycle windows are unchanged. Default assembly follows the applicable
block-weight limit with a 4,000-weight reserve; `-blockmaxweight` can lower it.

Version 2 requires hybrid authentication as specified below. All extension bytes count toward the block-size and weight limits. Counts are decoded with existing canonical compact-size rules but are rejected against their PoS-specific maxima before allocation. Vote entries and evidence records are sorted canonically and unique.

Full-block transport and disk decoding support 8 MB. Compact-block messages have
a bounded 16-MB framing envelope, while unrelated messages retain the 4-MB
envelope. The 2-MiB PoS prefetch budget is unchanged: a larger block falls back to
normal full-block download. Compact blocks exceeding the transport's 16-bit
transaction-index capacity also fall back to full-block download.

Local assembly installs the selected extension and reserves its serialized
weight, reward transaction and transaction-count overhead before selecting
mempool packages. Vote and block evidence share one combined 16-record budget.
Signing occurs only after roots and reward values are final; attachment bytes
cannot be appended outside the reserved block budget.

The version 1 extension serializes fields in this exact order:

| Field | Encoding |
| --- | --- |
| extension version | fixed 1 byte |
| stake proof | fixed 295 bytes |
| block authorization | fixed 273 bytes |
| checkpoint votes | canonical compact-size count, then 229-byte entries |
| block equivocation evidence | canonical compact-size count, then 547-byte entries |
| vote equivocation evidence | canonical compact-size count, then 459-byte entries |

The minimum extension is 572 bytes, including three zero-valued one-byte collection counts. The decoder rejects a vote count above 1,024 immediately after reading that count. It rejects a block-evidence count above 16 immediately, then limits vote evidence to 16 minus the block-evidence count. No collection is reserved or populated until its count passes the applicable bound. Locally constructed extensions repeat the same non-overflowing limits during structural validation.

The coinbase-like transaction commits to tagged roots for the stake proof, vote vector, evidence vector, stake snapshot, and epoch seed. The header commits to the canonical extension using its version-specific signature normalization. Both commitments must match, and all required signatures must independently verify. Full-block validation also requires the authorization network identifier (mainnet 1, testnet 2, regtest 3), parent root, canonical global slot, candidate signing-header hash, bond outpoint, tagged stake-proof hash, and fee-reward transaction hash to match the block and stake proof exactly.

## Stake Eligibility

An outpoint is eligible for a candidate block when the parent-state view and the required delayed snapshot establish all of the following:

- its authenticated bond credentials remain available in live or retained historical state and it belongs to the required snapshot;
- its value is at least 1,000 XVG;
- its creation height plus 720 is no greater than the candidate height;
- its script type is supported by the staking verifier;
- it is not subject to an active staking lock or reward-maturity rule; and
- its ownership proof is valid for the candidate block and slot.

Selection weight is linear in value. Each eligible base unit has equal probability. Splitting or combining outputs therefore does not change expected aggregate selection weight, apart from integer rounding and the minimum-output rule. Coin age beyond 720 confirmations adds no weight.

Bonding is an explicit on-chain transaction that the wallet creates automatically after staking is enabled. A bonded output delegates its entire value to one staking key; users who want separate delegations may use `createbond` to split funds before bonding. Block production never spends the bonded principal. Beginning unbonding excludes the bond from future snapshots and locks withdrawal for 20,160 blocks. An already frozen snapshot can still select it during the transition, so its historical credentials remain available for validation.
### Bond Output Encoding

A version 1 bond output uses a 117-byte script. It pushes an exact 89-byte metadata payload, drops that payload, and then executes an ordinary key-hash signature check for the withdrawal credential:

~~~text
PUSHDATA(89) || "VPB" || 0x01 ||
xonly_signing_key[32] ||
compressed_vrf_key[33] ||
reward_key_id[20] ||
OP_DROP ||
OP_DUP OP_HASH160 withdrawal_key_id[20] OP_EQUALVERIFY OP_CHECKSIG
~~~

The parser requires the exact field sizes, a fully parseable BIP340 secp256k1 x-only signing public key, a fully parseable compressed P-256 VRF public key, nonzero reward and withdrawal key identifiers, minimal push encoding produced by the script builder, and no trailing opcodes. Once bond rules activate, any output beginning with the reserved bond or unbond magic is rejected if the complete payload is malformed, and every transaction including coinbase-like transactions must satisfy the minimum bond value. The script remains cryptographically spendable by the withdrawal key, but consensus rejects spending a live bond except through the explicit equal-principal unbond transition. Script validity alone never authorizes an ordinary bond spend.

## Slots And Timestamps

Time is divided into 30-second slots. A block commits to one slot derived from its timestamp. Nodes calculate slots using consensus arithmetic, not local scheduling state.

A valid block must:

- use a slot strictly later than its parent slot;
- use the canonical timestamp for that slot;
- not exceed the permitted future-slot tolerance; and
- satisfy transaction timestamp rules.

Empty slots are allowed. The next eligible producer may build on the latest valid block using a later slot; no empty placeholder blocks are inserted. This prevents a single offline winner from halting the chain.

A node accepts no candidate from a canonical slot later than the slot containing
network-adjusted time. A future-slot block is not accepted early or retained as
valid pending work.

## Slot And Epoch Numbering

For the final PoW block, define:

```text
activation_slot = floor(final_pow_block.nTime / 30) + 1
```

A post-activation candidate timestamp must be divisible by 30 and defines:

```text
global_slot   = candidate.nTime / 30
relative_slot = global_slot - activation_slot
epoch         = relative_slot / 120
slot_in_epoch = relative_slot % 120
```

`relative_slot` must be non-negative and strictly greater than the parent PoS block's relative slot. The activation block may use `activation_slot` or any later permissible slot. Empty slots advance time and epoch numbering but do not create blocks.

The initial stake snapshot is taken from chain state at height `nPoSActivationHeight - 240`. A bond in that snapshot is initially eligible only if it also has 720 confirmations at activation. Accepted PoW block hashes from the next height through `nPoSActivationHeight - 1` are accumulated in chain order and committed into the initial epoch seed. Subsequent epoch `e` uses the canonical bonded-stake snapshot from the end of epoch `e - 2`. Epochs 0 and 1 use the initial snapshot. Snapshot membership, values, credentials, and total eligible bonded value are committed by a canonical Merkle root.
## Randomness And Fork Choice

The consensus design uses delayed bonded-stake snapshots and deterministic
epoch randomness with mandatory public eligibility:

1. Public eligibility selects one stake-weighted winner per slot using the
   authenticated snapshot and epoch seed on every network. It has no
   elliptic-curve VRF dependency.
2. Snapshots are fixed two epochs before use and committed by a canonical root,
   preventing stake movement after learning the target epoch's randomness.
3. Each later seed commits to the previous seed, next epoch, delayed snapshot
   root and ordered accumulator of accepted eligibility outputs in the
   completed epoch. Signatures, transaction ordering, reward destinations and
   arbitrary nonces are excluded. A selected producer can influence later
   epoch randomness by withholding its block from the accepted sequence.
4. Temporary fork choice uses deterministic, stake-weighted tree descent from
   the finalized checkpoint. Each branch is replayed against its own UTXO and
   PoS state; incompatible histories never have their vote support summed.

Signatures authorize blocks and votes; they are not lottery randomness.
The single-winner public selector is specified below. Transaction ordering,
reward destinations, signature bytes and arbitrary nonces do not enter the draw.

## Authorization And Key Separation

A block must contain a signature from the delegated block/vote signing key committed by the selected bond. The signed message is domain-separated and commits to:

- network identifier;
- parent block hash;
- candidate header hash;
- slot;
- staking outpoint;
- canonical stake-proof hash;
- fee-reward transaction hash; and
- parent randomness.

Delegated staking credentials authorize block production and checkpoint voting.
The separate withdrawal credential authorizes withdrawal once the unbonding
lock expires.

Delegated staking authorization is mandatory. A version-2 bond commits to a delegated Schnorr signing key, an independent ML-DSA signing-key ID, and separate PQ reward and withdrawal IDs. Its VRF field is zero because eligibility is public.

Each bond also commits to an owner-controlled reward destination. Fee rewards may only be paid to that destination; neither delegated online key can redirect principal or rewards. Direct use of the unrestricted withdrawal key for online staking is not supported.

Changing a delegated credential, owner credential, or reward destination requires completing unbonding and creating a new bond. Each stake snapshot therefore identifies one immutable credential set per bond.

## Post-Quantum Consensus

PQ spending and version-2 bond creation activate at the network's bond-rules
boundary: mainnet height 9,759,120 and testnet/regtest height 1.
At PoS activation, every network requires public eligibility and
hybrid Schnorr/ML-DSA-44 authentication for producers, votes and evidence.

There are no configuration flags for classical PoS.

Unmigrated legacy coin outputs retain classical authorization and remain
quantum-vulnerable. Adding PQ staking authentication does not automatically
protect those coins.

### Cryptographic Backend

- `src/pos/pqcrypto.{h,cpp}` provides FIPS 204 ML-DSA-44 key
  generation, seed import, pure signing and verification through OpenSSL's
  existing EVP implementation. No new cryptographic algorithm is implemented
  locally. Backends older than OpenSSL 3.5 or built without ML-DSA fail closed;
  they cannot substitute a classical signature for a missing PQ signature.
- Private 32-byte seeds use the wallet's cleansing/locked-pool allocator and
  are erased on reset/destruction. Backend-expanded private material is
  transient and owned/freed by OpenSSL, not guaranteed locked by this wrapper.
  PQ seeds must come from independent entropy, not an exposed Schnorr scalar
  or a public VRF credential. Encrypted wallet persistence and full-wallet
  backup support follow the wallet rules below. The unlocked-wallet RPC
  `getpqhdseed` exports the active or specified PQ recovery phrase, not an
  individual staking key or messaging identity.
- The hybrid verifier requires **both** Schnorr and ML-DSA-44.
  Both sign the same key-bound transcript digest. ML-DSA uses its standard
  pure-message encoding and the context
  `Verge/PoS/Hybrid-Schnorr-MLDSA44/v1`.
- The transcript digest is double SHA-256 of the existing `CHashWriter`
  serialization: CompactSize-prefixed ASCII context string, little-endian
  `uint32` network ID, purpose byte (`1` block or `2` vote), raw 32-byte
  Schnorr public key, raw 1,312-byte ML-DSA-44 public key, and raw 32-byte
  message digest. Network ID zero and unknown purposes are rejected. This
  transcript is mandatory for version-2 block/vote authentication.
- Raw ML-DSA helpers require exact 1,312-byte public keys and 2,420-byte
  signatures, at most 255 context bytes and at most 65,536 message bytes.
  Hybrid messages are fixed 32-byte transcript digests. The exact wire bounds
  and versioned consensus objects are specified below.
- Regression fixtures use NIST ACVP FIPS 204 key-generation and external
  pure-verification cases pinned in `src/test/data/mldsa44.json`. Additional tests
  cover both required signatures, key/message/network/purpose binding,
  malformed lengths, context separation, failed-output clearing, concurrent
  signing and unavailable-backend rejection. Supported platforms use the same
  fixed fixtures to check deterministic consensus behavior.

### Public Eligibility

Stake proofs use version 2 and retain the
fixed 295-byte proof layout: the 33-byte VRF key and 81-byte VRF proof are zero;
the 32-byte output field carries the public selection hash. Version-1 proofs
are rejected. Every network requires hybrid authentication alongside public eligibility.

There is one weighted winner per canonical slot. Entries are ordered by their
outpoints, have strictly positive values, and their checked sum must equal the
authenticated delayed snapshot's total, bounded by `MAX_MONEY`. A bond's
interval length equals its atomic-unit value; splitting a balance does not
increase its total probability mass. Offline or penalty-locked winners leave
an empty slot. Unbonding removes a bond from future snapshots, not frozen
snapshots already in use; the withdrawal lock covers this transition. There
is no node-local fallback producer.

The selector takes an already authenticated snapshot; it does not trust a
snapshot or root supplied by a peer. For draw counter `0..31`, compute a
tagged SHA-256 hash using `VergePoS/PublicEligibility/v1` over little-endian
network ID (`uint32`), snapshot source epoch (`uint64`), raw snapshot root
(`uint256`), raw authenticated epoch seed (`uint256`), global slot (`uint64`)
and draw counter (`uint32`). Interpret the result as a little-endian unsigned
256-bit integer `x`. With total atomic value `W`, reject `x < 2^256 mod W`;
otherwise use ticket `x mod W` and select its cumulative-value interval. The
first accepted draw is mandatory. Exhausting all 32 draws fails closed; the
counter is not a producer-selectable nonce. Producers and branch validation
use the same selector and still enforce bond authorization, maturity, locks,
snapshot ancestry and the expected parent-state epoch seed independently.

The fixed selector vector uses network `2`, source epoch `7`, snapshot root
`0xabcd`, seed `0xfeed`, global slot `500` and weights `[1,2,7] * COIN`.
The accepted hash in `uint256::GetHex()` notation is
`bd951cf22db16bf3cdcce77477ced070b548e65bd738459a8492c721fc8e053b`;
ticket `6,132,027` chooses the third bond. This vector fixes byte order and
arithmetic; its root is an authenticated-input fixture, not a real snapshot.

Anyone with the authenticated snapshot and epoch seed can compute the slot
winner in advance. This makes the selected producer identifiable for targeted
denial of service. A slot can remain empty if its selected producer is unable
to publish a block.

### Legacy Coin Ownership

Existing ECDSA-only outputs cannot be made quantum-safe by accepting an
arbitrary new PQ key from the next spender. Holders must authorize a transfer
to a PQ output while their existing keys remain trustworthy. Wallet migration
uses a user-confirmed self-transfer, not arbitrary credential registration.
There is no automatic reassignment, forced freeze, migration deadline or
destruction of unmigrated balances. Legacy outputs retain classical ECDSA
authorization until their holders move them to PQ outputs.

### Hybrid Authentication And Wire Format

Only version-2 extensions, producer
authorizations, votes and evidence are accepted at PoS activation. Startup
fails closed without the required ML-DSA backend. Wallet PQ signing keys are
derived independently of the Schnorr credential, synchronously persisted and covered by encryption,
complete-wallet backups and downgrade refusal.

V2 block authorization and checkpoint votes retain their existing fields,
including the Schnorr signature, and append exactly 1,312 ML-DSA-44 public-key
bytes and 2,420 signature bytes, with no length prefixes. Encoded sizes are
4,005 and 3,961 bytes, respectively. Block/vote evidence contains two matching
version-2 statements and is 8,011 / 7,923 bytes. Unsupported versions, mixed
versions, non-exact key/signature lengths and truncated inputs are rejected.
V1 encoding is unchanged and cannot carry uncommitted PQ fields.

V2 extensions allow at most 192 votes and 16 combined evidence objects. The
count is checked before allocating elements. V2 producer, vote and evidence
signatures are zeroed for candidate identity and vote/evidence commitments;
the actual signatures remain mandatory authentication data. Unsigned fields
and registered public keys remain committed, so fresh signing randomness
cannot produce another candidate ID for the same statements.

V2 bond credentials commit a Schnorr signing key and independent 256-bit PQ
signing, reward and withdrawal key IDs. The key-ID construction is double
SHA-256 of the serialized string `Verge/PQKey/MLDSA44/v1` followed by the
CompactSize-prefixed 1,312-byte public key. Hybrid validation requires the
provided key to match the bond's immutable signing ID before cryptography.
Legacy reward/withdrawal IDs and the unused VRF field must be zero in v2.
Legacy bond record encoding remains 117 bytes. A versioned record begins
with the reserved signed-amount sentinel `-1`, byte version `2`, actual
positive amount, creation height, Schnorr key and the three PQ IDs, totaling
149 bytes. No valid legacy amount collides with that marker. PQ state writes
use local database version 3. Nodes with version-2 state from before PoS
activation can upgrade in place, including after snapshot capture. Nodes
with active version-2 PoS state require a full `-reindex` to recalculate
historical finality and its undo records. Snapshot, undo and
retired-bond records retain the versioned immutable credentials.

### Native PQ Spending and Withdrawals

PQ addresses use Bech32m with lowercase prefixes: `vergeqx1` on mainnet,
`vergeqxtest1` on testnet and `vergeqxreg1` on regtest. The trailing `1`
is the required separator, not part of the human-readable prefix. Encoders
use the network's prefix and checksum; manually replacing a prefix does
not produce a valid address. Existing witness HRPs (`vg`, `vt`, `vgrt`)
and all legacy address versions are unchanged.

Bech32m also accepts an entirely uppercase spelling, but never mixed case.
The prefix and separator are followed by the 32-byte key ID converted from
eight-bit to five-bit groups with zero padding. There is no witness-version
byte. These are not SegWit addresses.

`getnewpqaddress [label]` allocates a derived receiving key and persists its
allocation before returning the address. `getnewaddress` defaults to PQ in PQ-first wallets as described
below; explicit legacy addresses and legacy PoW mining destinations remain
available. With PQ rules active, automatic change uses a new PQ key unless
an explicit coin-control change destination is supplied.

The native script is `OP_3 PUSH32 <PQ key ID> OP_NOP4` (35 bytes). The PQ
consensus flag handles this exact native form, the native multisig form below,
and the exact version-2 bond/unbond wrappers below. Executing `OP_NOP4` through the ordinary interpreter
with that flag fails, including P2SH-wrapped attempts. No witness activation,
stack-element-limit increase, classical fallback or unrestricted PQ opcode is
introduced. Networks without PQ rules retain existing opcode semantics.

The scriptSig has eight canonical pushes: the 2,420-byte ML-DSA signature plus
one sighash byte is split into `[520,520,520,520,341]` bytes, followed by the
1,312-byte public key split into `[520,520,272]`. Total encoded scriptSig size
is 3,757 bytes. Wrong chunk sizes, nonminimal pushes, extra chunks, a nonempty
witness or a key that does not match the funding output are rejected. All bytes
count as base transaction weight; each PQ input additionally costs 200 sigop
units. Standard transaction/block weight and sigop budgets still apply.

`SIGHASH_ALL` remains the default for PQ spends. From block 9,759,120 on
mainnet and block 1 on regtest, ordinary native PQ and PQ multisig inputs also
accept `SIGHASH_SINGLE | SIGHASH_ANYONECANPAY`. Public testnet needs its own
activation height. This mode commits to the signed input and the output at
the same index. An input without that output is invalid in this mode. Bond
and unbond spends continue to require `SIGHASH_ALL` for their PQ signatures.
Both supported modes require the PoS fork-ID bit after PoS activation.
Nodes enforcing the previous PQ rules reject blocks that include the new
signature mode. Coordinate activation with block producers and validating
services before using the mode on a public network.

Compute the existing BASE signature hash with the selected mode and the full
funding script, using the normal PoS replay domain when active. Then
double-SHA256 the serialized CompactSize-prefixed ASCII string
`Verge/Transaction/MLDSA44/v1`, little-endian network ID (`uint32`), activation
height (`int32`, zero before PoS), input amount (`int64`) and raw 32-byte
transaction signature hash. Pure ML-DSA signs that digest as a 32-byte message
using the same ASCII string as its FIPS 204 context. This binds input value
and network even before PoS; it is not the block/vote hybrid transcript.
For network `3`, activation height `1500`, amount `1000000` and inner hash
`0xabcd`, the wrapper digest in `uint256::GetHex()` notation is
`42ac79d4c4bd346d3d341e63e97e9c497c50e852ae5b24b2a6becabcf63ef308`.

Version-2 bonds have a canonical 100-byte pushed payload: `VPB`, byte `2`,
Schnorr signing key (32), PQ signing ID (32), PQ reward ID (32), followed by
`OP_DROP` and the native withdrawal script. The total is 138 bytes. Version-2
unbond outputs push `VPU`, byte `2`, little-endian unlock height (`uint32`),
then `OP_DROP` and that same native withdrawal script (45 bytes total).
Unbonding must preserve principal, credential version and withdrawal ID;
ordinary spendable inputs fund fees. Full confirmation-relative unbonding and
penalty locks remain enforced. The released output is spendable only with its
registered PQ withdrawal key after the lock, not with the online staking key.
Rewards go only to the committed PQ reward destination.

Block/vote signatures still require both Schnorr and ML-DSA. Coin spending and
withdrawals require ML-DSA alone against their PQ owner ID, without exposing a
classical fallback. The wallet's durable anti-equivocation journal precedes
both halves of every hybrid block/vote signature. Signature-only invalid
variants must not permanently poison their signature-independent candidate ID.

For bounded isolated withdrawal testing only, regtest accepts
`-posunbondingblocks=240..20160` (minimum is the snapshot delay in slots).
Shorter delays are refused: historical producer credentials must not expire
while a delayed snapshot can still select them. Mainnet and public testnet
refuse this override and retain 20,160 blocks. All nodes in an isolated regtest
must agree on it.
The C verification library API is version 2 and adds
`vergeconsensus_verify_script_with_context` with amount, network ID and
activation height. Older context-free calls refuse required PQ/replay flags.

### Native PQ Multisig Custody

Native PQ multisig uses ML-DSA-44 without SegWit, P2SH, a script tree or a
classical fallback. A policy requires `1 <= m <= n <= 5` distinct nonzero PQ
key IDs. Its canonical encoding is byte version `1`, byte `m`, byte `n`, then
the `n` raw 32-byte key IDs in strictly increasing serialized-byte order
(`uint256::operator<`, not the order of displayed reversed hexadecimal IDs).
Duplicate keys, unknown versions, invalid thresholds and trailing bytes fail.
The policy ID is double-SHA256 of the CompactSize-prefixed ASCII string
`Verge/PQMultisigPolicy/v1` followed by the CompactSize-prefixed policy bytes.
The exact funding script is `OP_4 PUSH32 <policy ID> OP_NOP4` (35 bytes).

Multisig addresses use the same network-specific PQ Bech32m HRPs as single-key
addresses, with a distinct 33-byte payload: byte `1` followed by the raw policy
ID, converted to five-bit groups with zero padding. Single-key addresses retain
their untagged 32-byte payload. Other lengths/tags are rejected. This tag is
not a witness version. An address commits to the policy, not merely its owner
keys; changing the threshold changes both output and address.

A canonical scriptSig first pushes the complete policy (at most 163 bytes),
then exactly `m` entries in increasing cosigner-index order. Each entry is a
minimal integer opcode for its zero-based index, followed by the same eight
signature/public-key chunk pushes as a single-key spend. Each public key must
hash to the key ID at its policy index, and every signature must verify against
the full funding script, amount, network and transaction under the PQ sighash
above. Duplicate indices, signatures counted twice, reordered entries, extra
data, nonminimal chunks, nonempty witness or wrapped variants are rejected.
The parser is bounded to 20,000 bytes and five signers. A 5-of-5 proof is
18,955 bytes; all count at base weight. Each policy input conservatively costs
1,000 sigop units regardless of threshold. Normal weight, dust, transaction
and block limits continue to apply; wallet fee estimates reserve the exact
maximum proof size for the known threshold and apply the same sigop-based
virtual-size floor as mempool admission.

While the chain still uses PoW, each input's scriptSig retains the legacy
10,000-byte consensus limit, including native PQ proofs. This keeps valid
upgraded-pool blocks within the script-size rules enforced by v26 nodes.
Single-key and one- or two-signature PQ spends fit that limit. Policies needing
three to five signatures may be created and funded during the preparation
window, but their coins cannot be spent until PoS activation. Only then may
native PQ multisig use the larger bounded proof format. Ordinary legacy
scripts retain their 10,000-byte limit after activation as well.
The wallet keeps large-quorum outputs visible and solvable but excludes them
from automatic spendable coin selection until the activation boundary.

`createpqmultisig nrequired ["pqaddress",...]` works without a wallet and
returns the address, canonical policy hex, funding script, threshold and
sorted addresses. Only this network's single-key PQ addresses are accepted.
`addpqmultisigaddress nrequired ["pqaddress",...] [label]` registers the same
policy in a wallet when PQ rules are active. Register it on each cosigner
before receiving; adding it later requires an explicit `rescanblockchain`
to discover historical payments. Policy and downgrade protection are written
synchronously before publishing the wallet policy, and complete-wallet
backups retain it through encryption and restart. Make a new backup after
registration; a key-only export is not a complete multisig backup.

Wallets with a signing quorum classify the output as spendable. Wallets with
fewer keys classify it as watch-only and never claim unilateral control.
`getaddressinfo` reports `ispostquantum`, `ismultisig`, `pq_policy_id`, and,
for a known policy, `sigsrequired`, `addresses` and `policy`. Partial signers
can prepare a raw transaction with `fundrawtransaction` and
`{"includeWatching":true}`, sign with `signrawtransactionwithwallet`, pass
the returned hex to another cosigner, or merge independently signed versions
using `combinerawtransaction`. The first partial signature carries the
policy for subsequent cosigners. Partial proofs are never valid for relay;
broadcast only a fully signed transaction. Offline signing needs trustworthy
prevout script and amount data, just as other raw signing does.

```text
createpqmultisig 2 ["<PQ address A>","<PQ address B>","<PQ address C>"]
addpqmultisigaddress 2 ["<PQ address A>","<PQ address B>","<PQ address C>"] "Custody"
signrawtransactionwithwallet "<unsigned or partially signed transaction hex>"
combinerawtransaction ["<partial A hex>","<partial B hex>"]
sendrawtransaction "<fully signed transaction hex>"
```

This policy is for ordinary coin custody. Bond producer, reward and
withdrawal credentials remain single-key v2 credentials; no multisig staking
credential or automatic conversion is implied. Existing legacy multisig
semantics and the network-specific activation heights are unchanged.

### Wallet And Operator Behavior

Public testnet uses height-5000 PoS activation, height-1 bond/PQ rules,
720-block bond maturity and a 20,160-block unbonding delay. Nodes must agree on
network consensus parameters and database schema. Do not downgrade a wallet
after creating PQ keys.

Check `getposinfo`: `eligibility_scheme` is `public-stake-weighted-v1`,
`authentication_scheme` is `schnorr-mldsa44-v2`, and `pq_spending_active` is
true. `getbondinfo` reports `credential_version: 2`, the committed PQ signing
ID, and the real PQ reward/withdrawal addresses. Normal automatic staking
creates those credentials without a separate registration step.

```text
getnewpqaddress "PQ receive"
sendtoaddress "<returned PQ address>" 2000
setstaking true
listbonds
getbondinfo "<bond transaction ID>" <output index>
setstaking false
unbond "<bond transaction ID>" <output index>
listunbondings
backupwallet "<new complete backup path>"
```

`createbond 2000` remains available for an explicit bond. Supplied reward and
withdrawal addresses must be wallet-controlled PQ addresses on PQ-enabled
networks. Disable automatic staking or increase the reserve before unbonding
if released funds should not be bonded again. A withdrawal is spendable only
when its confirmation-relative lock has expired, not merely when its original
transaction has confirmations.

New wallets store a separate 24-word recovery seed for automatic PQ receive and
internal keys. It is independent of the classical HD seed. The opt-in
`createmnemonic` and `importmnemonic` RPCs also
support deterministic recovery of explicitly selected address ranges:
new phrases have 24 English BIP39 words; restoration accepts 18 or 24 words,
with no additional seed passphrase, matching vergexvr's 18-word wallets. PQ
keys use the network-bound `verge-pq-hd-v1` profile, and legacy keys use BIP44
coin type 77 on mainnet or 1 on test networks. Both key families are imported
into the same wallet without replacing its existing keys or changing normal
generation. A bounded import does not retain its phrase, and only the requested
account/branches/range are recovered. This is wallet functionality, not a new
consensus or transaction format. See [mnemonic recovery](../RPC.md#mnemonic-recovery).
Complete wallet backups remain necessary for other keys and metadata.
Qt's Overview page separates owned **Legacy total** and **PQ total** balances;
these are a breakdown of the existing total, not additional funds. Each includes
its available, pending, immature and bonded/unbonding outputs, excluding
watch-only outputs. PQ ownership includes native outputs and PQ bond/withdrawal
wrappers. Pending bond transactions remain in the pending balance until mined.

On first initialization with PQ spending rules active for the next block, a
wallet with no existing keys starts with a durably stored PQ receiving key, not
a classical HD seed or a prefilled legacy keypool. This PQ-first policy persists
across restart, encryption and unlock. Existing wallets retain their keys and
legacy keypool behavior; opening them does not migrate their coins. Activation
uses the locally validated chain height, not a peer's advertised height or the
wall clock. A fresh node still synchronizing from below activation can therefore
initialize a legacy wallet; the Receive tab switches its default once activation
is locally known.

In PQ-first wallets, `getnewaddress` and `getrawchangeaddress` default to PQ while
PQ rules are active. Explicit `"legacy"` requests and the existing legacy
`-addresstype` / `-changetype` overrides remain available; explicit `"pq"` RPC
requests are rejected before activation. Classical HD keys are generated only
when needed for compatibility, hybrid staking or messaging, or when explicitly
requested with `keypoolrefill`. Startup and unlock never backfill a large legacy
keypool for these wallets. Ordinary transaction change already defaults to PQ
when its rules are active. Automatically generated PQ keys are independent of the classical HD seed:
use a current complete wallet backup, not a legacy seed-only backup.

`dumpwallet` refuses text export when the wallet contains PQ coin keys,
PQ multisig policies, PQ messaging keys or pinned PQ messaging contacts,
including messaging-only wallets without PQ coin keys. Use `backupwallet`
for a complete backup of these independently stored credentials.

The Qt Receive tab offers **Post-quantum (PQ)**, **Legacy** and **Stealth** address
types. PQ is the default when its rules become active, while explicit selections
remain unchanged on ordinary balance updates. On inactive networks the PQ option
is disabled and the wallet API independently refuses creation. PQ receive keys
are durably stored under the wallet's normal encryption, with an unlock prompt
when needed. A new full-wallet backup must succeed before displaying or recording
the payment request. Canceling unlock, backup confirmation or the file picker,
and failed key/backup operations never produce an empty or legacy fallback
request. A generated but unshared PQ key remains in the wallet after backup
cancellation. PQ addresses use the normal URI, QR and request-history flow.
Backup save dialogs resolve suggested filenames under the user's Documents
directory, falling back to the home directory if Documents is unavailable or
not writable; they do not default to the application installation directory.
An explicitly selected destination is preserved. OS privacy/security policies
can still deny access; the user must select an allowed location and the backup
must succeed before the payment request is shared.
Chatkey creation remains a legacy-address operation; PQ and stealth selections
disable and clear that option. PQ messaging uses a separate hybrid identity
and public chatkey bundle, described below; a PQ coin address is not a chatkey.

**Move legacy balance to PQ** prepares an ordinary on-chain self-transfer to a
new, durably stored ML-DSA-44 address in the same wallet. It is available only
where PQ rules are active for the next block.
Nothing is migrated merely by opening an old wallet. The user unlocks the wallet,
reviews the net amount, fee, destination and input count, confirms, and saves a
new complete wallet backup before broadcast. Canceling or a failed backup does
not send the transaction. The migration uses confirmed, safe, spendable legacy
outputs only, honoring manual coin locks and excluding PQ inputs, watch-only
coins, immature rewards, bonds and still-locked withdrawals. Each transaction
uses at most 100 inputs and a conservative standard-weight budget. Larger
wallets require explicitly confirmed additional batches; the dialog reports
the remaining confirmed/unlocked legacy amount. It never auto-unbonds coins.
Readiness and the exact selected inputs are checked again before commit, so
concurrent staking/spending cannot silently substitute other inputs. A submitted
migration still needs confirmation; normal reorganization and finality rules
apply before treating its legacy inputs as safely replaced by PQ outputs.
The migration destination is derived on branch 0 of the active PQ seed. A
complete backup made after that seed exists covers subsequent receiving and
change keys (branches 0 and 1) derived from it on the same network/account.
A backup made before seed creation does not. Rescanning discovers used keys
within lookahead, not unpaid addresses or their customer assignments. This
derivation changes wallet recovery, not transaction or block validation.

Submitted migration destinations appear in the Qt Addresses tab with the label
saved in the receiving-address book. Missing entries are recovered from wallet
migration transactions on load without moving funds or creating replacement keys.
Removing an address-list entry does not remove its private key or balance.

Automatic PQ change and bond signing, reward and withdrawal credentials use a
pre-generated internal pool, replenished to 1,000 keys by a complete wallet
backup while unlocked. Derived keys can be replenished from the backed-up
active seed. Consumption is persisted before broadcast; canceled
transaction reservations are returned, and wallet rescans remove used keys
from a restored pool. Existing PQ keys remain usable without replacement.
Automatic change and bonding require backup coverage before allocating keys.
`getwalletinfo` reports `pq_internal_keypool_size`, `pq_backed_up_internal_keys`
and `pq_backup_required`. A backup made while locked preserves existing keys
but cannot replenish the pool. This pool does not replace the signing-safety
journal or make concurrently running copies safe.

Keep complete wallet backups: a PQ phrase covers only keys derived from that
seed, not pre-existing independent keys, classical keys or wallet metadata. Restore on a
separate node or with the original wallet offline: Berkeley DB deliberately
rejects loading the original and its copied internal file ID in one process.
Never run copies of active staking credentials simultaneously. The script
verification API checks spending signatures, not the entire bond lifecycle;
block/transaction consensus validation also enforces maturity and withdrawal
locks. External signer and explorer applications require their own updates.

## Post-Quantum Secure Messaging

SMSG is a separate messaging protocol, not a PoS consensus object. The PQ
paid-message envelope is version 3.1; existing 3.0 history remains readable.
New RPC/GUI sends require a pinned PQ recipient bundle and never substitute
classical encryption. Upgraded relays advertise `NODE_SMSG_PQ` (bit 26), and
exchange messages only with peers advertising this capability. This does not
exclude older peers from blockchain synchronization.
Unanswered messaging handshakes retry at most once per 30 seconds after the
chain is current. An explicit peer disable suppresses retries until that peer
re-enables messaging. Repeated local chatkey lookups are idempotent and never
fall back to returning a classical-only messaging key.

Messaging keys are independent of staking and PQ coin-spending keys. Each
local messaging identity has 96 independently generated secret bytes: a
32-byte ML-DSA-44 seed and a 64-byte ML-KEM-768 seed. The existing classical
address is retained as a compatibility label and hybrid ECDH credential;
`smsgnewaddress` creates a dedicated address rather than repurposing a coin
receiving address. The public bundle is version 1, little-endian network ID,
33-byte classical public key, 1,184-byte ML-KEM public key and 1,312-byte
ML-DSA public key, totaling 2,534 bytes. Its full 256-bit domain-separated
fingerprint identifies the complete bundle, not only its classical address.
Contact bundles are immutable once pinned. First-contact authentication is
trust-on-first-use unless users compare full fingerprints through an
independently authenticated channel; migrating an old address alone is not
proof of the new PQ identity.

The shareable chatkey is `QXchat1` followed by canonical uppercase, padded Base32
of the bundle and a four-byte double-SHA256 checksum. Input is bounded to
4,200 characters before decoding. Uppercase Base32 permits QR alphanumeric
compaction. Sharing a public bundle does not reveal its private seeds.
This is a messaging-bundle encoding, not a PQ coin address or Bech32m payload.
The same prefix is used on every network; the embedded network ID is checked
before importing or sending to a recipient. The routing address is derived
from the bundled classical public key and need not be supplied separately.
RPC identity responses and the Qt sharing/copy actions return the complete
chatkey. Qt uses one recipient field with sufficient capacity for the entire
bundle, rejects mismatched routing addresses and wrong-network keys, and can
resolve an address-only reply or saved contact to its pinned PQ bundle.
Classical-only chatkeys do not authorize new messages.

Each message encapsulates a fresh ML-KEM-768 shared secret and creates a
fresh secp256k1 ECDH ephemeral key. HKDF-SHA256 extracts from the two fixed
32-byte secrets with an authenticated-envelope-derived salt and expands with
the `Verge/SMSG/HybridKey/v1` label. AES-256-GCM encrypts the body with a fresh
96-bit nonce. Associated data binds the complete recipient fingerprint,
network, message version, flags, timestamp, retention, ephemeral public key,
payload length and KEM ciphertext. Identified senders sign the complete
unsigned plaintext and associated data using ML-DSA-44 with a separate SMSG
context. Anonymous sends remain encrypted but do not claim sender identity.
All authentication must pass before plaintext is returned or a sender bundle
is learned. An ECDH-based 128-bit recipient filter precedes KEM decapsulation;
it is only a scanning optimization, never the PQ authentication boundary.

The outer header remains 104 bytes. Its first 16 MAC bytes hold the recipient
filter; the last 16 hold the GCM tag. The payload is a 1,088-byte KEM
ciphertext, encrypted body and appended 32-byte funding transaction ID. The
body is a one-byte anonymous/identified discriminator, an optional complete
sender bundle, a little-endian four-byte plaintext length, up to 5,120 message
bytes and, for identified messages, a 2,420-byte ML-DSA signature. No message
compression is used in the PQ envelope. Maximum payload size is 11,199 bytes.
Local identities are capped at 256 and contact pins at 4,096; existing relay
rate, batch and aggregate storage limits still apply.

Paid-message authorization is still mandatory after PoS/PQ activation. New
PQ funding uses a standard OP_RETURN output containing `SMSG4`, the existing
28-byte lookup ID and an additional 32-byte domain-separated envelope hash.
The data is 65 bytes, within the existing standard data-carrier limit. This
is not a new transaction type or consensus rule. The funding transaction is
validated under the chain's active spending rules. Relays require its payment
and full-envelope commitment to be confirmed on the active chain; unconfirmed
or reorganized-away funding does not authorize relay. Legacy `SMSG3` funding
remains readable. The short bucket/lookup identifiers are not PQ signatures
or funding-authorization proofs.
The encrypted message body is relayed and stored off-chain. The funding
transaction and its inputs are public, and its appended transaction ID lets
the recipient inspect those inputs. Message encryption does not conceal this
payment link. Funding uses the wallet's ordinary spendable inputs, separately
from the messaging identity, and cannot spend bonded or otherwise locked coins.

Secret records and immutable contact pins are synchronously persisted in
wallet.dat and included in full-wallet backups. Encrypted wallets encrypt the
messaging seeds, erase plaintext records during encryption, refuse private-key
access while locked, and verify derived public bundles after decryption. The
minimum wallet version is 27000101, so older binaries refuse these wallets
rather than silently ignoring messaging keys. Wallets without these records
are not automatically upgraded. GUI creation requires a new full backup
before sharing.

This design does not provide a messaging ratchet or forward secrecy after
the recipient's long-term messaging secrets are stolen. It does not retrofit
quantum protection onto captured legacy ciphertext, make Tor quantum-safe,
or hide timing and routing metadata.

## Unbonding Transaction

A valid unbond transaction spends one bond output into one unbond output with the same credential version, principal and withdrawal credential. Classical version-1 and native PQ version-2 wrappers are both specified in this document. The wallet encodes a requested unlock height based on the next block plus 20,160 accepted blocks. Missing that next block does not expire the transaction: the effective withdrawal height is the greater of the encoded height and the actual confirmation height plus 20,160.
The version 1 unbond output uses a 35-byte script:

~~~text
PUSHDATA(8) || "VPU" || 0x01 ||
unlock_height_le32 ||
OP_DROP ||
OP_DUP OP_HASH160 withdrawal_key_id[20] OP_EQUALVERIFY OP_CHECKSIG
~~~

The requested unlock height is an absolute accepted-block height encoded as an unsigned little-endian 32-bit integer. Creation rejects heights no greater than the unbonding interval or later than the containing block height plus that interval. Delayed inclusion is allowed, but never shortens the confirmation-based lock. Zero heights, zero withdrawal identifiers, malformed pushes, altered magic/version bytes, and trailing opcodes are rejected. The transaction may use separate ordinary inputs to pay its fee; the bonded principal may not be reduced to pay fees.

The bond stops contributing eligibility and vote weight according to the delayed snapshot rules. Before the effective unlock height, spending the unbond output is invalid. At or after that height, the withdrawal credential may spend it normally or create a new bond. New bonding resets maturity and enters future snapshots normally.
The transaction-validation implementation enforces the lifecycle before and after PoS activation so stake may be prepared while the PoW history is still active:

- every bond output is at least 1,000 XVG;
- any coinbase input in a transaction that creates a bond is at least 720 accepted blocks deep;
- an unbond output cannot be created unless the transaction spends a live bond;
- a transaction spending a live bond has exactly one bond input and exactly one unbond output;
- that unbond output preserves the complete bonded principal and withdrawal credential;
- its requested unlock height is no later than the containing block height plus 20,160; and
- an unbond output cannot be spent before either its encoded height or its confirmation height plus 20,160.

Ordinary inputs and outputs may accompany an unbond transition to pay fees and return ordinary change. The bonded principal itself cannot pay the fee. Requiring every coinbase input in a bond-creation transaction to satisfy the 720-block rule is intentionally conservative: wallets should avoid mixing immature fee rewards into a bond transaction.

Wallets may begin unbonding either maturing or eligible bonds, provided no
consensus withdrawal lock applies and liquid funds are available for the fee.
The signer uses the withdrawal key and commits to the complete metadata-prefixed
script, both before and after PoS replay protection activates. Starting unbonding
does not release spendable funds immediately: the wallet excludes unbond outputs
from available balance and coin selection until the next candidate block reaches
their effective unlock height. This availability is recalculated across height
changes and reorganizations. Live bonds remain excluded from ordinary payments.

The wallet table includes pending and confirmed unbond outputs. Pending requests
show `Unbond pending` with zero confirmations and no running countdown. Confirmed
outputs show `Unbonding` and their blocks remaining, then `Unlocked` when
spendable. An outstanding request cannot be unbonded a second time. Confirmed
locked principal remains in the overview's bonded/unbonding balance until it
becomes available; pending outputs do not double-count the still-active bond.
`listunbondings` reports the encoded height separately from the effective
`unlock_height`, marks pending heights as estimates, and exposes the same
lifecycle statuses. Unconfirmed or abandoned outputs are never spendable merely
because an old encoded height has passed.

An actively locked bond cannot evade equivocation consequences by unbonding. Consensus rejects an unbond transition that conflicts with an applicable on-chain eligibility lockout.
## Rewards And Value Conservation

Let `fees` equal total ordinary transaction inputs minus total ordinary transaction outputs. The bonded principal is not an input or output of the block reward transaction. Consensus enforces:

```text
stake_reward >= 0
stake_reward <= fees
new_subsidy = 0
```

The producer may deliberately claim less than the available fees. Unclaimed fees are destroyed for that block; they are not carried forward. A zero-transaction block has zero fees and may still be valid.

Stake principal and rewards are accounted for separately. Block production does not spend or recreate the bonded principal, so its original maturity remains intact. Newly earned fee outputs retain the existing 120-block coinbase spend maturity and require 720 confirmations before they can be bonded. After unbonding completes, spending or rebonding creates ordinary new maturity state.

## Fork Choice

PoW chainwork is not assigned to PoS blocks. Before checkpoint finality exists, actual cumulative PoW work still ranks competing transition ancestors. The PoS fork-choice rule must be deterministic for the same authenticated candidate tree.

The fork-choice rule is:

1. Never reorganize below a finalized checkpoint.
2. Starting at the latest finalized checkpoint, project each fully validated candidate's branch-local latest votes onto the ancestry of their voted heads. Count at most one latest valid vote per bonded delegation in that branch view, weighted by its declared delayed snapshot.
3. For each child edge, use the maximum support assigned to that edge by any eligible descendant candidate's authenticated branch view. Never sum support from competing branch views: incompatible bond histories must not multiply the same principal.
4. Repeatedly choose the child with the greatest projected support. Break a support tie by the greatest fully validated descendant height, then by the lowest child block hash. Descend until a validated leaf is reached. This is a whole-tree rule, not a pairwise fold of candidate preferences; candidate arrival and iteration order do not select the winner.
5. Ignore votes that conflict with finalized history, are from an ineligible delegation, or target an unknown or invalid block. Off-chain relay votes do not replace the authenticated branch state.

Hash ties use lexicographic comparison of the 32-byte wire serialization,
matching `uint256::Compare`. This byte order is the reverse of the displayed
RPC hexadecimal string; it is not numeric comparison of that string. The same
ordering applies to the transition-ancestor hash tie below.

Receiving a structurally valid PoS header is not enough to add stake score or make it an active-chain candidate. A PoS branch becomes eligible only after every required full block has passed branch-local UTXO, stake proof, authorization, commitment, vote, evidence, and state-transition validation. Legacy `GetBlockProof` returns zero for `nBits` zero and is not replaced with synthetic work. Recent fully validated side-branch blocks remain servable after activation; the zero-work clock must not make them unavailable for convergence.

Before a supermajority certifies a checkpoint, select a transition ancestor at height `nPoSActivationHeight - 1` by greatest actual cumulative PoW work, then presence of an authenticated PoS descendant, then lowest transition block hash. Run tree descent only within that ancestry. The first local PoS block does not irreversibly pin that node's last-PoW block. Once checkpoint finality exists, its ancestry is fixed and the finalized barrier remains authoritative.

Legacy equivalent-work-time calculations return a saturated duration when
their reference tip has zero proof. This prevents division by zero after PoS
activation without assigning synthetic work to PoS blocks or influencing PoS
fork choice.

Historical PoS synchronization is validation-gated. A peer serves one PoS
header at a time, and the receiver requests the next header only after the
corresponding requested full block passes PoS validation. This prevents cheap
unvalidated header chains from consuming memory while allowing lagging nodes
to advance continuously through the post-activation chain.

Peers advertising the optional Verge `NODE_POS_SYNC` service bit (`1 << 25`)
can additionally prefetch full PoS blocks. `getposblocks` contains one 32-byte
hash of a fully validated active-chain anchor. `posblocks` echoes that anchor,
then a one-byte `more` flag, a CompactSize count, and the complete blocks in
parent-first order, without witness serialization. A response contains at most
eight blocks and at most 2 MiB including its envelope. This replaces repeated
header/body round trips with one bounded full-block response, not a trusted
header chain.

Only one batch may be outstanding globally, with a fixed 60-second deadline.
New requests must start at the current fully validated active tip, not an old
ancestor supplied by a peer. Blocks already validated through another peer are
skipped without reprocessing their payloads or secure messaging contents.
If an in-flight batch encounters a competing active-chain successor, it falls
back without penalizing its sender; branch exploration and selection continue
through normal legacy synchronization and the unchanged fork-choice rules.
Unsolicited replies and mismatched anchors never enter the block index. Count,
byte, framing, and linkage checks precede block processing; every accepted block
still undergoes the normal branch-local PoS, UTXO, signature, vote, evidence,
finality, and fork-choice checks before the next block is processed. No block
or header receives synthetic work or eligibility from being prefetched. A failed
block stops the batch; a future-slot block falls back to the bounded header
retry path without penalizing honest clock skew. Disconnect releases the global
request. Timeout, an empty response, a changed active-chain anchor, or a block
too large for the batch budget selects legacy download for that connection.
Serving respects pruning, historical upload limits, send-buffer backpressure,
and a per-peer token bucket (32 requests initially, eight replenished per second).
Old peers need no changes and never receive this optional request. This is a
transport optimization, not a consensus or transaction-format change. The GUI
shows validated PoS block counts instead of extrapolating a PoW header-sync
percentage from elapsed time.
The canonical extension encoding and independent producer signature are checked
against the header's `hashPoSData` commitment and authorization before
block-index admission, for both batch and legacy body transport. A
damaged extension is treated as a corrupt payload, so it cannot permanently
invalidate the committed block ID or prevent retrying the authentic body.

During initial block download an unprivileged node still serves connecting
headers. Pre-activation PoW uses the protocol's normal 2,000-header maximum so
the requester can unambiguously continue, while post-activation relay still
stops at one PoS locator header. This prevents two restarting nodes from
refusing all progress without creating an unbounded response.

The six-block reorganization limit applies until the local active chain
reaches the final PoW height. During this period, a competing PoS branch must
also have at least as much cumulative PoW work as the local tip.
At the final PoW height and beyond, stake-weighted tree descent chooses among
fully validated branches, and the finalized-checkpoint barrier rejects reorganizations that
would replace finalized history. Unfinalized branches can converge when peers
reconnect after a partition.

## Vote And Checkpoint State Transitions

A synthetic bootstrap checkpoint is assigned to the final PoW block at height
`nPoSActivationHeight - 1`. It uses checkpoint epoch `UINT64_MAX` and is
initially justified, but not automatically finalized. It is not a stake snapshot
epoch and the shared numeric sentinel is interpreted according to the serialized
field's type. The first valid PoS block creates a checkpoint in the epoch of
its slot. A supermajority link from the final-PoW bootstrap checkpoint
justifies that target. It also finalizes the bootstrap checkpoint when the
target is epoch 0. If epoch 0 is empty, the link to a later first checkpoint
leaves the bootstrap source unfinalized. A subsequent link between consecutive
epochs can finalize its source and protect its ancestry. Before finalization,
transition ancestry follows the deterministic rule above. The bootstrap
checkpoint carries no stake weight. Durable wallet signing
records permit changing this synthetic source root only at a strictly later
target epoch; same-target equivocation and regressing heads remain forbidden.

A checkpoint for epoch `e` is the first valid block in epoch `e`. If an epoch has no block, it creates no distinct checkpoint. Each signed vote contains:

```text
version
bond_outpoint
snapshot_epoch
source_epoch
source_checkpoint_root
target_epoch
target_checkpoint_root
head_slot
head_block_root
signature
```

The source is the voter's latest justified checkpoint. The target is a checkpoint descended from the source. The head is the voter's current fork-choice head descended from the target. A bond may update `head_slot` and `head_block_root` while retaining the same source and target link; only its latest valid message contributes to LMD-GHOST.

A supermajority link exists when votes for one exact source-target checkpoint pair represent at least two-thirds of eligible bonded value in the applicable delayed snapshot. A target becomes justified when its source is justified and the supermajority link is valid. The link finalizes its source only if the target epoch directly follows the source epoch. Epoch 0 directly follows the final PoW bootstrap checkpoint. A link across an empty epoch can justify its target. Once that target has a supermajority link to the following epoch, it can finalize.

A bond violates finality safety if it signs two different target checkpoint roots for one target epoch or signs surround votes as defined in the mandatory evidence rules. Merely updating the head on the same source-target link is not equivocation. Nodes retain only the latest valid head message per bond for fork choice while retaining sufficient signed history to prove finality violations.

Votes are relayed independently and may be included until stale. Inclusion order is canonical by bond outpoint, with at most one vote per bond in a block. A bond's accepted target epoch may never regress. For the same source-target link, `head_slot` must strictly increase; altered or duplicate messages at the same or an older slot are rejected. Vote age is bounded by the eight-epoch state window minus the configured snapshot delay, ensuring the required snapshot is always retained; latest-vote state is pruned on the same bound. Vote signatures are verified against the signing key and weight from the vote's declared snapshot epoch; peer-supplied weight is ignored.

## Finality And Long-Range Protection

Long-range protection combines justified and finalized checkpoints,
equivocation detection, the unbonding and eligibility locks, and trusted
checkpoints for new or long-offline nodes.

Bootstrap a new node, or one that has been offline for longer than the
20,160-block unbonding window, using a recent finalized checkpoint from a
trusted source. Use a release that supplies one in its chain parameters or
configure the exact height and block hash with
`-postrustedcheckpoint=<height>:<hash>`. The current public-network defaults
leave this checkpoint unset. Peer majority alone cannot establish a trusted
checkpoint.

Startup rejects malformed values and heights before activation. If the node
has reached the configured height, it verifies that the checkpoint matches
the active chain and is consistent with any newer local finality. Validation
rejects a different block at that height and any descendant whose ancestor
differs from the configured checkpoint. After one unbonding window beyond
the checkpoint or, if none is configured, beyond PoS activation, the node
warns and `getposinfo` reports whether a checkpoint refresh is recommended.
Checkpoint age only affects those warnings and the refresh indicator.

Release maintainers publish the network, height and hash of a recent finalized
PoS block through the project's authenticated release channel. Obtain the pair
from `getposinfo.finalized` on independently synced nodes and cross-check the
hash with `getblockhash <height>`. Choose a checkpoint at or above PoS activation.
Verify the published pair on a fresh node using `-postrustedcheckpoint` and
`getposinfo.trusted_checkpoint`. Publish the first mainnet pair before height
9,800,160, once a PoS block has finalized, and refresh the pair before its age
reaches 20,160 blocks.

After activation, the legacy fixed-depth reorganization limit does not select the chain. Reorganizations may affect any unfinalized block according to stake-weighted fork choice, but no ordinary fork may replace or precede the latest finalized checkpoint.

Checkpoint epochs contain 120 slots, approximately one hour. Empty slots remain part of the epoch and do not shift epoch boundaries. Justification and finalization use valid votes representing at least two-thirds of eligible value in the applicable delayed snapshot, according to the checkpoint-link rules above. If that threshold is unavailable, valid block production continues but finality pauses.

Voting is automatic whenever staking is enabled and the delegated staking key is available. The wallet signs and relays checkpoint votes without user prompts. A vote does not spend XVG, change reward ownership, or grant general spending authority. Users make only the explicit lifecycle decisions to bond, enable or disable staking, and begin unbonding.

Unbonding takes 20,160 accepted blocks, which is at least seven days at one accepted block per 30-second slot. Empty slots extend the wait. An active evidence lock on the original bond prevents starting an unbond. Once the unbond transaction confirms, the successor output can be withdrawn at the later of its encoded unlock height and its confirmation height plus the unbonding delay. Subsequent evidence against the original outpoint leaves that unlock height in effect.

## Equivocation

Signing two different blocks in the same slot is objectively detectable even
when the blocks name different parents. Equivocation evidence consists of both
conflicting, validly signed block authorization messages and is bounded to a
canonical fixed format.

Evidence affects consensus only after inclusion in a valid block. Withdrawal
locks begin immediately in the evidence-containing block. Production and voting
eligibility are removed at the first block of the next epoch, when the
20,160-block lockout duration begins. A withdrawal lock alone must not reject an
otherwise eligible producer in the evidence epoch. Producers and block
validation share the same maturity and eligibility check. Replaying the same
offense is idempotent, while a later offense renews an expired lockout or extends
an active one. Conflicting or malformed evidence is rejected before expensive
signature checks where possible. For surround-vote ordering, the final-PoW
checkpoint's serialized `UINT64_MAX` epoch is logically epoch -1, preceding
epoch 0; it is valid only as a source, never as a vote target.

Transactions spending a withdrawal-locked bond are rejected from the mempool. When newly included evidence activates a lock, any conflicting mempool spend and all of its descendants are evicted so stale withdrawals cannot poison subsequent PoS block templates.

Equivocation penalties restrict staking, voting and withdrawal while preserving the bonded principal.

## Consensus Security Rules

The PoS implementation uses the following cryptographic and validation requirements.

### Schnorr Authorization

Delegated block signatures and checkpoint votes require both canonical 64-byte BIP340 Schnorr signatures with 32-byte x-only secp256k1 public keys and ML-DSA-44 signatures over the key-bound transcript. Legacy DER ECDSA and Schnorr alone are not valid for new PoS authorization. The secp256k1 `extrakeys` and `schnorrsig` modules must be explicitly enabled and tested in every supported build workflow. Eligibility has no P-256 VRF dependency.

### Tagged Consensus Hashes

PoS consensus object hashes use tagged SHA-256 with distinct, versioned domains. PQ key IDs, hybrid transcripts and transaction-signature wrappers use their separately specified double-SHA-256 encodings. Tagged consensus domains include:

```text
VergePoS/Bond/v1
VergePoS/Block/v1
VergePoS/Vote/v1
VergePoS/EpochSeed/v1
VergePoS/StakeRoot/v1
VergePoS/VoteRoot/v1
VergePoS/StakeProof/v1
VergePoS/Unbond/v1
VergePoS/Equivocation/v1
VergePoS/VRFKey/v1
```

A hash from one domain is never accepted in another domain. Exact tagged-hash construction and byte vectors are part of the consensus test suite.
The version 1 tagged hash is a single SHA-256 operation constructed as:

~~~text
tag_hash = SHA256(ascii(domain))
result   = SHA256(tag_hash || tag_hash || canonical_serialization(object))
~~~

It does not use the legacy double-SHA-256 object writer. As an initial cross-platform vector, hashing the one-byte payload 00 in the VergePoS/Bond/v1 domain produces digest bytes d6a4f440647636141f9427e8cdcd6a9bf53d222c5f8eead2743de31851eaddfc, represented by the node's uint256 hexadecimal display as fcddea5118e33d74d2ea8e5f2c223df59b6acdcde827941f1436766440f4a4d6.

### Canonical Serialization

Every PoS object has an explicit version, fixed field order, fixed-width integer encoding, canonical public-key encoding, and strict maximum serialized size. Parsers reject trailing bytes, duplicate fields, unknown versions, non-canonical signatures, non-minimal encodings, and unsorted or duplicate vote entries. Consensus objects do not use permissive extension parsing.
#### Version 1 Primitive Layouts

Version 1 objects use the network serializer's little-endian fixed-width
integers and canonical 36-byte outpoints. Cryptographic byte strings have fixed
sizes with no CompactSize prefixes. The active PoS rules require the hybrid
version-2 formats described above.

The version 1 stake proof is exactly 295 bytes in this order:

| Field | Size |
| --- | ---: |
| version | 1 byte |
| bond outpoint | 36 bytes |
| slot | 8 bytes |
| snapshot epoch | 8 bytes |
| snapshot root | 32 bytes |
| epoch seed | 32 bytes |
| compressed P-256 VRF public key | 33 bytes |
| VRF output | 32 bytes |
| VRF proof | 81 bytes |
| x-only secp256k1 signing public key | 32 bytes |

The block signature is deliberately excluded from the stake proof. Including it would make the signed block message commit to a stake-proof hash that contains the signature itself. Block authorization is therefore a separate, fixed 273-byte object:

| Field | Size |
| --- | ---: |
| version | 1 byte |
| network identifier | 4 bytes |
| parent block root | 32 bytes |
| candidate header hash | 32 bytes |
| slot | 8 bytes |
| bond outpoint | 36 bytes |
| unsigned stake-proof hash | 32 bytes |
| fee-reward transaction hash | 32 bytes |
| parent randomness | 32 bytes |
| block signature | 64 bytes |

The block signing hash uses the `VergePoS/Block/v1` domain over the first 209
bytes and excludes the signature. The candidate signing-header hash is
calculated with `hashPoSData` set to zero, avoiding a signature cycle.
`hashPoSData` is the `VergePoS/Data/v1` tagged hash of the extension with only
the producer authorization signature replaced by 64 zero bytes. The full
signature remains serialized in the body and must verify independently. The
final PoS block ID hashes the extended header. Signature randomness alone
therefore cannot create another block ID; unsigned authorization changes remain
committed. Invalid signature variants cannot permanently invalidate the ID.
The version 1 checkpoint vote is exactly 229 bytes in this order:

| Field | Size |
| --- | ---: |
| version | 1 byte |
| bond outpoint | 36 bytes |
| snapshot epoch | 8 bytes |
| source epoch | 8 bytes |
| source checkpoint root | 32 bytes |
| target epoch | 8 bytes |
| target checkpoint root | 32 bytes |
| head slot | 8 bytes |
| head block root | 32 bytes |
| vote signature | 64 bytes |

Successful deserialization never establishes block validity. Semantic checks, cryptographic verification, canonical collection ordering, committed roots and activation rules are mandatory in the block-validation path.
Cheap structural validation rejects unsupported versions, null bond outpoints, slot zero, null snapshot or seed commitments, invalid version-specific key/proof shapes, missing required signatures, reversed source/target epochs, and incomplete vote heads before cryptographic verification. Vote vectors are bounded before iteration, sorted by bond outpoint and then tagged vote hash, and reject duplicates. Passing these checks does not establish key validity, signature validity, VRF validity, eligibility, snapshot membership, or finality correctness.

### Finality Safety Evidence

Consensus detects and applies lockouts for all objectively provable violations:

- two valid block authorizations by one bond for the same slot, including competing parents;
- two checkpoint votes by one bond for different targets in the same target epoch;
- a later vote whose source and target epochs surround an earlier vote; and
- a later vote surrounded by an earlier vote.

Evidence contains both conflicting signed messages, is canonically ordered, and is applied only after inclusion in a valid block. Malformed evidence cannot trigger a lockout. Relay identity commits to both unsigned conflicting messages, so distinct offenses propagate independently while signature-byte variants cannot allocate additional identities. Consensus stores one monotonic high-water record per bond for block offenses and one for vote offenses. A later slot or target epoch renews the penalty, while an old offense cannot be replayed to renew an expired lockout. The fixed-size high-water records remain until the corresponding authenticated bond history is safely pruned.
Version 1 block equivocation evidence is exactly 547 bytes: one version byte followed by two 273-byte block authorizations. Both authorizations must have the same nonzero network identifier, bond outpoint, and slot but different candidate header signing hashes; the parents may differ because signing two branches in one slot is still equivocation. Version 1 vote equivocation evidence is exactly 459 bytes: one version byte followed by two 229-byte checkpoint votes from the same bond. It proves either different target roots for one target epoch or a strict surround relation. Each pair is sorted by its signature-independent signing hash and duplicates are rejected before signature verification. The final-PoW source epoch is ordered before ordinary epochs in surround comparisons.

### Committed State

Each PoS block commits through its coinbase-like transaction and header Merkle root to:

- the bonded-stake snapshot root used for eligibility and vote weight;
- the checkpoint-vote root;
- the epoch seed;
- the canonical stake-proof hash; and
- any applied equivocation-evidence root.

Nodes independently derive and verify every root. Peer-provided totals, weights, and roots are never authoritative.

### Crash-Safe State

Bonding, unbonding, eligibility lockouts, latest votes, justified and finalized checkpoints, epoch seeds, and stake snapshots are updated atomically with block connection. Every reversible state transition has deterministic disconnect undo data. Reindex and replay from blocks must reproduce byte-identical consensus state and roots. Database caches are never a source of consensus truth. Full validator snapshots, epoch seeds, and latest votes are retained for eight epochs; retired bond keys, evidence replay markers, and expired lockouts are removed only after the unbonding safety window makes them unnecessary. Skipped-epoch create-and-prune transitions are covered by reversible undo records. Pre-snapshot blocks do not store unnecessary PoS undo, and undo records at or below a newly finalized checkpoint are erased atomically because consensus forbids disconnecting finalized history. Verification still checks old block data but stops memory-only disconnects at finality.

### Layered Verification

Validation orders inexpensive checks before cryptographic work: activation and version, canonical lengths, count limits, parent availability, slot bounds, sorted uniqueness, known bond, maturity, and snapshot membership precede VRF and signature verification. Per-peer accounting limits repeated invalid proofs, votes, evidence, and duplicate announcements. Batch verification may optimize valid traffic but must fall back to individual verification and must never change acceptance results.

Consensus permits at most 16 bond outputs in one transaction. There is no
first-come global active-bond ceiling: such a ceiling could be filled to deny
later users access to staking and could make otherwise valid mempool
transactions poison block templates at the boundary. Transaction and block
size limits bound immediate parsing work, while minimum bond value and the
on-chain transaction fee make persistent registry growth economically costly.

After two distinct, fully processed block authorizations establish that one
bond signed conflicting candidates for the same slot, nodes retain and relay
the canonical evidence but ignore third and later candidates for that
bond-slot pair. The throttle applies equally to normal and reconstructed
compact blocks and is pruned with the authorization retention window.

### Security Regression Testing

Use fixed cross-platform vectors, round-trip and differential serialization tests, parser fuzzing, malformed cryptographic proof tests, restart/reindex/disconnect tests, simulated partitions, conflicting candidates and votes, finality stalls, long-range forks, and resource-exhaustion tests to verify changes. Supported builds must agree on consensus-vector results.
## Networking And Denial-of-Service Limits

### Independent Checkpoint Vote Relay

Checkpoint votes use inventory type `MSG_POS_VOTE` and the `posvote` payload
command. The payload is a canonical 229-byte version-1 or 3,961-byte version-2 checkpoint
vote, selected by the network's authentication mode. Nodes reject any other
payload length or trailing bytes before signature verification. Unknown inventory types remain harmless to pre-PoS peers, so this
relay extension does not alter pre-activation consensus or require old nodes to
understand votes.

Nodes admit independently relayed votes only after structural validation,
required-snapshot selection, bond membership and eligibility-lock checks,
known source and target checkpoint checks, a fully validated known head with a
matching signed slot, ancestry through the target checkpoint and no future slot, and
hybrid signature verification (both Schnorr and ML-DSA). A per-peer token bucket allows a burst of 256
votes and refills 64 votes per minute. Invalid structure, signatures, or wire
sizes increase peer misbehavior; stale or temporarily unknown chain-context
votes are ignored without punishment. Exhausting processing credits also drops
votes without increasing misbehavior: an honest peer may relay many validators'
votes at once. The CPU budget and malformed-message penalties remain in force.
Producers filter pooled votes against the selected branch before applying the
per-block inclusion limit, so unusable entries do not consume inclusion capacity.

The non-consensus vote pool stores at most 4,096 votes and 2 MiB of serialized
vote data, retains one latest vote per bond, and expires votes more than three
epochs behind. Duplicate and regressing votes are ignored. Conflicting votes
for one target epoch are not allowed to replace the pool entry. Block producers select
at most 192 votes in canonical order and revalidate every
pooled vote against their current chain state before including it. Pool policy
does not change block validity.

At capacity, a new bond's vote may displace one entry if it contributes strictly
more new checkpoint weight and fits within both limits. Admission uses the
bond's value in the vote's snapshot. A head refresh on a link already recorded
for that bond contributes zero new weight, as does a vote for an already
justified target or a link absent from the active branch. The pool evicts the lowest eligible
weight, choosing the newest entry at a tie.

Local submission rotates a wallet-owned cursor across eligible bonds and signs
at most 192 votes per slot attempt. Existing usable pending votes are not
re-signed; lack of pool space is checked before durable signing. Checkpoint
links not yet represented in chain state take priority over repeated head
updates. Selection is FIFO within each priority class, replacements retain
their queue position, and selected votes are then sorted into consensus order.
The 2-MiB limit holds at most 529 full hybrid votes at once; rotation permits
larger wallets to contribute across blocks without raising that memory limit.

#### Vote Heads and Partition Recovery

A committed vote authenticates two distinct claims: a source-to-target
checkpoint link and a `(head_slot, head_block_root)` fork-choice preference.
The checkpoint link is verified against the containing branch's authenticated
PoS state, delayed stake snapshot, eligibility locks, and required authentication signatures.
The head slot must not precede the target checkpoint or exceed the containing
block's slot. Naming the target itself requires its exact slot, and a different
head cannot claim that same slot.

Block validity must not depend on whether the receiver has seen a losing
branch's headers. A correctly signed checkpoint link can therefore remain valid
when its head names an unknown or orphaned block. Such a head carries **zero
fork-choice weight** for a candidate unless its hash and signed slot match an
ancestor of that candidate. Fork-choice head resolution searches only the
candidate's ancestry, not the global collection of previously received headers.
Every fully branch-validated PoS alternative is admitted to the candidate set,
including alternatives arriving later or at a lower height. The PoS selector,
not the old height/arrival-order comparator, decides between them. Finality and
branch-tip pruning still apply.
At the activation boundary, header relay defers the first PoS body until the
PoW anchor is script-validated, then requests the next header as that anchor
connects. A stored PoS body that was previously deferred can also continue
header download after successful revalidation.
Receiving an already-validated PoS header also continues from that header,
since initial/reconnect locators intentionally start one header back. A peer's
last continuation hash suppresses repeated identical requests.
External block-file imports
activate the available parent state before each PoS body instead of repeatedly
replaying all pre-activation history while leaving the active tip at genesis.
New block producers include only votes whose heads resolve on their parent
branch. Historical block validation does not require orphan-header downloads.

Vote-equivocation evidence uses inventory type `MSG_POS_VOTE_EVIDENCE` and the
`posvevid` command with an exact 459-byte version-1 or 7,923-byte version-2 payload. Nodes stage at most 256
records and 256 KiB, admit only canonical conflicts with known snapshot bonds
and two valid signatures, and apply a separate burst/refill budget of 32 and 8
records per minute per peer. Existing valid evidence is not evicted to admit
new traffic. When two independently admitted votes form canonical double-target
or surround evidence, the node constructs and relays the evidence automatically.
Producers revalidate and include at most 16 records, removing them from the
local pool only after the containing block is accepted.

Block-equivocation evidence uses inventory type `MSG_POS_BLOCK_EVIDENCE` and
the `posbevid` command with an exact 547-byte version-1 or 8,011-byte version-2 payload. Nodes retain one bounded
authorization per bond and slot, automatically construct evidence when a
second valid authorization conflicts, verify both signatures against retained
bond history, relay the evidence, and stage at most 256 records or 256 KiB.
On restart, the authorization cache is reconstructed from up to 4,096 recent
fully validated active-chain PoS blocks so restarting during a partition does
not erase the local side of a later equivocation proof.
Producers revalidate staged evidence before inclusion and remove it only after
the containing block is accepted.

Before expensive signature or kernel checks, nodes must enforce:

- bounded proof and signature serialization;
- one canonical stake proof format;
- cheap activation-height and version checks;
- known-parent checks;
- slot and timestamp bounds;
- minimum encoded stake value checks; and
- per-peer limits for invalid or duplicate PoS announcements.

Nodes must validate the referenced UTXO against the parent state and never trust stake value, age, target, score, or finality weight supplied by a peer.

## Operational Participation Targets

Wallet count is not a consensus identity and cannot be enforced because one operator may control many keys. Participation is monitored using observed independent operators and bonded-stake concentration.

- regtest development targets at least 3 to 5 staking wallets;
- private integration testing targets 10 to 20 wallets;
- public testnet targets at least 50 independently operated staking nodes; and
- mainnet participation targets at least 100 independent operators, preferably several hundred, with more than 70 percent of bonded value reliably online.

Monitor the largest observed bond/operator concentration, the largest ten concentration, occupied-slot rate, competing-winner rate, vote participation, finality delay, and recovery from partitions. These are operational health metrics, not consensus rules or proof that on-chain keys identify distinct people.

The chain-level `getposinfo` RPC exposes activation and synchronization state,
slot and epoch parameters, tracked and eligible bond totals, concentration
indicators, snapshot roots, vote participation, justified and finalized
checkpoints, trusted-checkpoint configuration, local clock state, and aggregate
plus per-peer synchronization diagnostics. `getbondinfo` reports the public
consensus status of one bond outpoint. The wallet-scoped `listbonds` RPC reports
only bonds controlled by the selected wallet, including maturity, eligibility,
lockout, owner destinations, and latest-vote state. `listunbondings` reports
wallet-controlled unbond outputs and their remaining consensus lock duration.
These reporting RPCs do not alter consensus or wallet policy.
`getpqinfo` provides a lightweight public capability contract (`schema_version=1`)
without walking bonds, snapshots or the UTXO set. It works before and after
activation, without a loaded wallet, `txindex` or `posutxoindex`. Network ID,
genesis, atomic units per coin, preparation/PQPoS heights, accepted PQ HRPs,
native address payloads, PoW/PQPoS header encodings, transaction replay markers,
ML-DSA-44 sizes and signature domains are reported separately from active-chain
context. `chain.pq_spending_active` and `chain.next_block_proof` refer to the
next candidate height, while `chain.pos_active` refers to the selected tip.
The tip hash/height and synchronization flags let indexers detect stale cached
observations and reorganizations; block-linked fields must not be interpreted
as permanent network parameters.

ElectrumX and other clients may cache the static capability objects and serve
them without forwarding one RPC per browser or wallet request. Clients must
pin the expected network/genesis and supported rules, reject incompatible
schemas, and never let server-supplied metadata select an unsupported algorithm,
key derivation or signing domain. The response describes protocol support,
not a guarantee of transaction acceptance, a fee estimate, a proof of finality
or the Core wallet's seed derivation. `key_seed_bytes` is an algorithm size;
no mnemonic, seed, private key, wallet identifier or peer address is returned.

`getblockchaininfo`, `getposinfo`, and `getstakinginfo` expose the service
readiness state directly; the wallet report also distinguishes missing peers
from chain synchronization.

The one-way initial-block-download latch is not sufficient to authorize
network services after a node has synchronized once. Staking, automatic
bonding, secure messaging, and externally served mining templates additionally
require a fully selected active chain. Before PoS, the active chain must
contain the best known validated header. After PoS, readiness follows the
candidate selected by the existing PoS fork-choice rules and requires the
active UTXO-backed PoS state to match that candidate. A runtime-only readiness
marker is cleared when a newly validated candidate needs fork-choice evaluation,
when blocks are invalidated or reconsidered, and when state is reloaded. It
becomes usable only when chain activation reaches the selected tip. Valid
losing branches, including equal-height branches received earlier, cannot
leave staking permanently paused as synchronizing. These checks do not alter
fork choice, finality, or block validity, and they perform no branch replay
on each staking readiness query.
Authenticated peer downloads also establish a runtime-only catch-up grace.
While the selected tip is more than two slots old, staking and voting pause
for up to 60 seconds after new, fully validated peer data advances that
selected ancestry. Only increasing downloaded heights renew the grace;
duplicate blocks, peer height claims, unauthenticated announcements and losing
branches cannot renew it indefinitely. Receiving current history releases the
pause immediately. An exhausted header stream or disconnect releases only the
supplying peer's pause, not another peer's ongoing catch-up. If no more progress
arrives, the grace expires so a stale but valid network can resume production.
Tracking is bounded by connected peers. This is local service policy, not a
new block-validity or fork-choice rule. Readiness is checked again immediately
before the wallet authorizes a block.
Staking and automatic bonding also require at least one peer outside regtest. These
checks disable the affected service again if the node learns that its active
chain is behind, while avoiding a tip-age rule that could prevent an otherwise
valid stalled PoS network from recovering.

Local block production binds the selected stake proof, votes, and evidence to
the exact parent hash used during selection. Under the chain and mempool
locks, the assembler discards the attempt before transaction selection or
block signing if the active parent changed (including an equal-height tip
replacement), or if the selected timestamp no longer advances the parent.
The automatic worker treats this as an ordinary unsuccessful attempt and
retains its one-attempt-per-slot policy. It does not re-sign the same slot
against another parent. This is producer-side race handling only: block
validation, slot eligibility, fork choice, and finality rules are unchanged.

## Crash Recovery And Durability

PoS state and its transition undo are journaled atomically in the block-index
database. UTXOs are cached separately. Advancing finality must durably flush
block files, undo files, block-index entries, and the UTXO database before
deleting finalized PoS undo records. The final UTXO batch uses a synchronous
write, so a completed flush cannot be overtaken by later undo pruning.

When disconnecting the block named by the saved UTXO tip, its UTXO rollback
must be durably flushed before persisting the parent PoS state and erasing
the disconnected block's PoS undo. A crash before that step leaves the old
PoS state and the undo required to reconcile it with the saved UTXOs.
Ordinary connects and disconnects above the saved tip retain cached UTXO
updates; this does not force a disk flush for every block or competing winner.
Existing wallet and indexer notification ordering is preserved.

Interrupted multi-batch UTXO writes use the existing head markers and block
replay. Failed block/undo-file flushes stop the sequence before database
commits or undo pruning. Replay and normal UTXO flushes propagate write
failures instead of treating them as successful recovery. Recovery never
bypasses block validation or changes finality and fork-choice rules. A database missing the undo required to reconcile persisted state may require
a chainstate rebuild; recovery must not fabricate or skip that undo.

`feature_pos_crash_recovery.py` covers abrupt termination after finality
advances, recovery of an unflushed suffix, interrupted finality and disconnect
flushes, a repeated crash during startup replay, state/UTXO agreement with an
independent node, and continued block production without reindexing.
Unit coverage also checks that a failed block-file flush cannot advance the
durable UTXO tip and that a later successful flush can complete normally.

## Wallet Behavior

Staking is opt-in. `getstakinginfo` reports whether staking is enabled, whether
the wallet is locked, the current operating status, and the amounts the wallet
owns in bonded and eligible stake.

The wallet options expose the automatic-staking policy, liquid reserve, owned
bond totals, confirmations, eligibility state, and full outpoints. Users may
begin unbonding selected complete bonds to reduce their bonded balance or
disable automatic staking and unbond every currently withdrawable bond. A bond
cannot be partially spent; exact stake reductions therefore depend on bond
sizes, and released principal remains locked for the consensus unbonding
period. GUI unbond actions disable automatic staking before creating the
transactions so the wallet cannot immediately replace the selected bonds. The
GUI and RPC use the same wallet transaction implementation.

The bond table sorts numerically by amount, confirmations, or blocks to unlock
when its column headers are clicked. Refreshes preserve the chosen sort order
and selected outpoints. Transactions and recent overview entries show a green
Confirmed badge after inclusion in the active chain, or a red Unconfirmed badge
before inclusion. Conflicted, abandoned, and unaccepted transactions retain
distinct red labels. These badges do not indicate PoS finality or coinbase
maturity; the transaction details retain that additional information.

## Consensus Regression Coverage

Use fixed vectors and adversarial tests to check changes involving:

- activation boundary and rejection of post-activation PoW;
- two-way transaction replay protection across the PoW/PoS boundary;
- activation-boundary mempool revalidation and transaction recreation;
- pre-activation compatibility;
- exact 1,000 XVG and 720-confirmation boundaries;
- kernel and target arithmetic;
- stake-weight linearity and split/merge equivalence;
- signature domain separation and malformed encodings;
- principal and fee conservation, including empty blocks;
- spent, immature, missing, and competing stake outpoints;
- duplicate slots, missed slots, clock drift, and timestamp grinding;
- short and long reorganizations;
- finality and conflicting votes;
- restart, reindex, pruning, and wallet recovery; and
- cross-platform deterministic vectors.

## Resource Costs And Admission Policy

Successful branch validation caches authenticated head-height/weight summaries,
not complete branch states or unauthenticated header claims. The process-local
LRU cache is bounded to 128 entries and 16 MiB of accounted allocation usage.
Oversized summaries are evaluated without retention. Eviction removes only an
optimization, never a candidate. Hits still check failed ancestry and available
data; invalidation, reconsideration, state loading and index teardown clear
the cache. A cache miss can still require full branch replay.

`BLOCK_VALID_POS` is published only after complete admission/reconsideration
replay succeeds, not during speculative fork-choice evaluation. Read-only
validation and reporting use a state reference under `cs_main`; connection
uses a disposable state so failed validation cannot mutate active state.

Active-tip successors authenticate credentials, maturity, snapshot membership,
authorization and eligibility against read-only parent state before copying
full state. Skipped epochs stream the seed/root recurrence and materialize
snapshots only within the retained window. Finality link weights are a runtime
cache: vote replacement updates them incrementally, while snapshot changes,
pruning, lockouts, undo and deserialization invalidate them for reconstruction.

Full-body admission has per-peer and global work budgets weighted by bond count
and alternate-branch replay distance. Active-tip/alternate-fork traffic and
inbound/outbound connections have separate allowances. Exhaustion defers a
bounded header for retry without banning the sender or marking a block invalid.
All body transports share this policy; it does not change consensus validity.

Vote-pool replacement checks capacity before removing the previous vote, and
failed allocation rolls back admission. Evidence pools do not evict valid
records to admit new traffic. Staking attempt and bonding throttles belong to
each wallet instance. Signing reuses a randomized thread-local secp256k1 context
and clears temporary keypairs. PoS inventory does not invoke transaction-only
wallet notification bookkeeping.

These bounds do not eliminate validator-set costs. State copies, cold branch
replay, snapshot construction, signature verification and long unfinalized
histories require full-node profiling. Component counters from
`getmemoryinfo stats` and branch timings from `-debug=bench` aid measurement,
but neither establishes a total process-memory bound.

## State Persistence

The block-index LevelDB stores PoS metadata under key `p` and individual
records under prefix `q`. Metadata schema version is 2. Each record key contains a prefix byte, field byte,
32-byte identifier and uint32 output index. Epoch keys put the uint64 epoch
in the identifier's first eight little-endian bytes; remaining identifier
bytes and the output index are zero.

Fields 1 through 11 identify live bonds, historical bonds, snapshots, seeds,
epoch entropy, checkpoints, justified checkpoints, latest votes, lockouts,
applied evidence and retired bonds. Metadata contains schema version, state
tip, initial entropy, PoS flag, last epoch, finalized checkpoint and eleven
record counts. Readers reject incompatible versions, unknown fields,
noncanonical keys, missing metadata, count mismatches and mixed formats.
Snapshot, undo and bond records preserve immutable credential versions.

Startup may atomically upgrade version-1 metadata only for an empty mainnet
tracking state whose stored tip matches the verified UTXO tip before bond rules
activate. Nonzero entropy, any state records/counts, finality or PoS activity,
wrong tips, test chains and legacy single-record states refuse this conversion
and require an explicit rebuild. Existing version-2 testnet state is unchanged.

`StateChanges` derives affected keys from transition undo. Connection writes
only those records and metadata, together with the block undo, in one atomic
batch. The shared UTXO cache is updated only after that batch succeeds.
Disconnection writes the same affected key set from the resulting parent
state. Snapshot creation still writes a full snapshot once per epoch;
incremental persistence does not eliminate in-memory state-copy costs.

Startup recovery validates undo continuity, merges affected keys across the
rollback suffix, and atomically commits the recovered state while deleting
precisely that suffix's undo. Full state resets are reserved for initialization,
explicit rebuilding and pre-snapshot recovery without undo. An empty-UTXO
rebuild refuses an active chain or nonempty durable UTXO tip before resetting
PoS records. Ordinary writes retain their persisted-parent check.

At and after initial snapshot creation, state/undo batches are synchronous and
the snapshot-creation block retains undo. Before that boundary, asynchronous
state can be reconstructed from UTXOs. Finality flushes blocks, indexes and
UTXOs before pruning recovery undo, as specified under Crash Recovery And
Durability. Index unload clears in-memory PoS state.

Do not downgrade a database or wallet to a binary that cannot read its format.
Use matching backups or the appropriate explicit rebuild with a compatible
binary; never delete wallet files to rebuild chain state. Chainstate reindex
alone does not clear PoS records in the block-index database.

## Local Signing Safety

Before releasing either half of a hybrid block or checkpoint-vote signature,
the wallet commits a `possigning` safety record in a synchronous transaction.
Classical signing uses the same journal. Records are scoped to network,
genesis, activation height, signing key and bond outpoint. They conservatively
prevent conflicting same-slot blocks, backward slots, double-target votes and
surround votes. Repeated identical messages and safe later-head updates are
permitted. These are signer restrictions, not extra block-acceptance rules.

A failed journal write stops signing until restart. Corrupt or unknown journal
records are fatal wallet-load errors, not skippable metadata; wallet recovery
retains valid records. Never run copies of an active staking wallet
simultaneously, restore an older backup while reusing active bond signing keys,
or downgrade to a signer that ignores this journal. Independent copies cannot
coordinate through a local database, and a backup cannot reconstruct signatures
made after it was taken. Preserve the latest wallet and normal recovery files
when migrating a staking node.

The staking worker is separate from the scheduler that delivers validation
callbacks. Shutdown signals and joins it before tearing down the scheduler,
script-verification workers, wallets or networking. A wallet attempts at most
one block per canonical slot; a parent race does not authorize signing a second
candidate for the same slot.

## Verification

The regression suite exercises public stake selection, hybrid signatures and
key binding, native PQ payments and multisig, bond lifecycle rules, checkpoint
voting and finality, partition recovery, crash recovery, encrypted-wallet
backups, PQ messaging, and state/UTXO/reindex consistency.

`feature_pos_soak.py --large-wallet-bonds=1000` exercises checkpoint
justification, finalization and restart with more hybrid bonds than fit in the
vote pool. The regular functional test list includes this regression.

For resource profiling, record CPU, peak RSS, lock hold time, validation
latency and physical database bytes written. Storage-only and summary-cache
measurements are not full-node throughput benchmarks. Process-crash tests
exercise software recovery; hardware durability also depends on the storage
device honoring synchronization requests.

The resource fixtures include disk-backed 1k/10k/100k-bond storage cases through
`VERGE_POS_STORAGE_STRESS=1`. They measure record persistence, not complete
consensus throughput. `feature_pos_soak.py` supports configurable duration,
rounds, bond count and seed. For an isolated overnight run:

```sh
python test/functional/feature_pos_soak.py --rounds=120 --duration=43200 --bonds-per-node=32
```

Duration is a minimum steady-state interval; setup and final reindex are extra.
Use an isolated test directory, never a live wallet directory. Only a
`pos-soak-results.json` artifact marked `passed` includes the final state/UTXO
and reindex assertions. Test results and performance observations belong in
separate validation records, not in this consensus specification.

## Audit

The repository’s [`audits/`](../audits/) directory keeps one folder per model.
Each contains a reusable `prompt.md` and a `report.md` with dated, signed entries
tied to the source revisions reviewed.

| Model | Audit prompt | Audit report |
| --- | --- | --- |
| GPT (OpenAI Codex) | [Review procedure](../audits/gpt/prompt.md) | [Dated findings and evidence](../audits/gpt/report.md) |

## Documentation Discipline

This document describes the current network parameters, formats, validation
rules and operator behavior. Keep abandoned trial configurations, superseded
address spellings and dated implementation/test journals out of the
specification. Implementation commits must not introduce undocumented consensus
behavior. Keep this specification aligned with the implementation and the
configured activation heights.
