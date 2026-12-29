<!-- Verge Core | shared visual identity from vergecurrency/.github -->
<p align="center">
  <a href="https://vergecurrency.com"><img src="https://raw.githubusercontent.com/vergecurrency/.github/main/profile/assets/header.svg" alt="Verge Currency - decentralized, open source, built to evolve" width="100%"></a>
</p>

<h1 align="center">VERGE CORE</h1>

<p align="center"><strong>THE XVG FULL NODE // WALLET // POST-QUANTUM DEVELOPMENT</strong><br>
The reference implementation of the Verge blockchain, building the next chapter of XVG with hybrid staking, post-quantum payments, and encrypted messaging.</p>

<p align="center">
  <a href="https://github.com/vergecurrency/verge/tree/master"><img src="https://img.shields.io/badge/branch-master-9D4EDD?style=for-the-badge&amp;labelColor=0D0221" alt="master branch"></a>
  <a href="https://github.com/vergecurrency/verge/actions/workflows/check-commit.yml?query=branch%3Amaster"><img src="https://github.com/vergecurrency/verge/actions/workflows/check-commit.yml/badge.svg?branch=master" alt="master CI status"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-05D9E8?style=for-the-badge&amp;labelColor=0D0221" alt="MIT license"></a>
  <a href="https://github.com/vergecurrency/verge/releases"><img src="https://img.shields.io/github/downloads/vergecurrency/verge/total?style=for-the-badge&amp;labelColor=0D0221&amp;color=FF2A6D&amp;label=downloads" alt="Verge Core release downloads"></a>
</p>

<p align="center">
  <a href="https://vergecurrency.com"><img src="https://raw.githubusercontent.com/vergecurrency/.github/main/profile/assets/link-website.svg" alt="Official website"></a>
  <a href="https://github.com/vergecurrency/verge/releases"><img src="https://raw.githubusercontent.com/vergecurrency/.github/main/profile/assets/link-download.svg" alt="Wallet releases"></a>
  <a href="https://mempool.vergecurrency.com"><img src="https://raw.githubusercontent.com/vergecurrency/.github/main/profile/assets/link-explorer.svg" alt="Mainnet block explorer"></a>
</p>

<p align="center">
  <a href="#network-status">NETWORK STATUS</a> &nbsp;//&nbsp;
  <a href="#post-quantum-test-coverage">PQ TESTS</a> &nbsp;//&nbsp;
  <a href="#post-quantum-payments">PQ PAYMENTS</a> &nbsp;//&nbsp;
  <a href="#hybrid-proof-of-stake">PQ STAKING</a> &nbsp;//&nbsp;
  <a href="#pq-secure-messaging">PQ SMSG</a> &nbsp;//&nbsp;
  <a href="#get-started">GET STARTED</a> &nbsp;//&nbsp;
  <a href="#build-from-source">BUILD</a>
</p>

---

## Post-Quantum Test Coverage

**11 dedicated PQ validation lanes // from individual signatures to a 1,000-bond staking wallet.** Cryptography, multisig, payments, wallets, messaging, and consensus are exercised by automated tests, not just compilation.

| ![PQ test][table-pq-test] | ![What it verifies][table-pq-checks] | ![Live CI result][table-pq-result] |
| :-- | :-- | :-- |
| [**Cryptography**](src/test/pos_pqcrypto_tests.cpp) | NIST ACVP vectors, ML-DSA-44 signing, hybrid key/domain binding, concurrent signing, and encrypted keys | [![Cryptography result][pq-ci-crypto]][pq-ci-runs] |
| [**PQ multisig**](src/test/pos_pqcrypto_tests.cpp) | Canonical policies, 1/2/5-of-5 thresholds, partial-signature merging, malformed signatures, and replay rejection | [![Multisig result][pq-ci-multisig]][pq-ci-runs] |
| [**Payments**](test/functional/feature_pos_post_quantum.py) | PQ transfers, legacy migration, multi-wallet 2-of-3 signing, and withdrawals across activation | [![Payments result][pq-ci-payments]][pq-ci-runs] |
| [**Eligibility**](src/test/pos_public_eligibility_tests.cpp) | Fixed selection vectors, stake weighting, split-bond behavior, invalid snapshots, and mandatory PQ rules | [![Eligibility result][pq-ci-eligibility]][pq-ci-runs] |
| [**Consensus**](src/test/pos_validation_tests.cpp) | Hybrid blocks/votes, finality, equivocation evidence, bond rules, template sizing, and the PoW-to-PQ-PoS boundary | [![Consensus result][pq-ci-consensus]][pq-ci-runs] |
| [**Wallets**](test/functional/wallet_pq_backup.py) | PQ-first initialization, encrypted keys, bonding, unbonding, and [recovery of eight funded PQ addresses from a backup or phrase](test/functional/wallet_importmnemonic.py) | [![Wallet result][pq-ci-wallet]][pq-ci-runs] |
| [**Messaging**](test/functional/feature_smsg_post_quantum.py) | ML-KEM-768 hybrid encryption, authenticated chatkeys, tamper rejection, backup/reload, and paid relay authorization | [![Messaging result][pq-ci-messaging]][pq-ci-runs] |
| [**Qt wallet**](src/qt/test/uidisplaytests.cpp) | PQ balances, receiving, migration address history, complete chatkey entry, backup paths, and transaction/bond displays | [![Qt wallet result][pq-ci-gui]][pq-ci-runs] |
| [**Recovery**](test/functional/feature_pos_crash_recovery.py) | Incremental stake storage, process-kill recovery, restart, reindex, and state consistency | [![Recovery result][pq-ci-recovery]][pq-ci-runs] |
| [**Networking**](test/functional/p2p_pos_admission.py) | Bounded admission/prefetch, header timing, partition convergence, sync readiness, and PoS RPC statistics | [![Networking result][pq-ci-network]][pq-ci-runs] |
| [**Stress**](test/functional/feature_pos_soak.py) | 1,000 hybrid bonds, checkpoint coverage, bounded pools, multi-producer partitions, and restart/reindex soak | [![Stress result][pq-ci-stress]][pq-ci-runs] |

**Live evidence, not fixed green labels.** Badges show the named GitHub checks for `master`; a passing result requires the required PQ backends and executed tests. Failed, skipped, or missing tests are not counted as passes. New checks need their first pushed workflow run before results appear; badges may be briefly cached.

Each [PQ workflow run][pq-ci-runs] publishes commit-tagged JSON results, test reports, readable summaries, and diagnostic logs. The [test runner](test/pq_test_runner.py) lists the exact unit suites and functional regressions behind every row. These results demonstrate regression coverage, not a guarantee that software is free of vulnerabilities.

## Network Status

Verge transitions directly from PoW to public, stake-weighted PQ PoS at each network's configured height. PoS blocks and checkpoint votes require both Schnorr and ML-DSA-44 signatures.

| ![Network][table-network] | ![PQ spending / bond rules][table-bond-rules] | ![PoS transition][table-pos-transition] | ![Purpose][table-purpose] |
| :-- | :-- | :-- | :-- |
| **Mainnet** | Active from height **9,759,120** | Height **9,780,000** | Production PoW-to-PQ-PoS transition |
| **Testnet** | Active from height **1** | Height **5,000** | Public PoW-to-PoS transition and PQ testing |
| **Regtest** | Active from height **1** | Explicitly configured with `-posactivationheight` | Isolated development and functional tests |

PQ payments and bond creation begin before PoS: mainnet height 9,759,120 and testnet height 1. Users and operators must upgrade before their network's bond/PQ rules height. PQ SMSG is available between upgraded participants and PQ-capable relays independently of PoS activation.

Public testnet pays 500,000 test XVG per PoW block at heights 1 through 4,999. From height 5,000, PoS producers receive transaction fees only. Mainnet and regtest retain their existing subsidy schedules.

The implementation and activation parameters are defined in [chainparams.cpp](src/chainparams.cpp). The [PoS/PQ consensus specification](doc/PQPoS-Consensus.md) documents the protocol, formats, and operational requirements.

### Reorganization Protection

Until the local active chain reaches the final PoW block, automatic branch switches may disconnect at most **6 blocks from the local tip**. A candidate that already includes PoS blocks must obey the same limit and have at least the local tip’s cumulative PoW work. Initial synchronization and active-chain extensions can continue across the transition. `preciousblock` and `reconsiderblock` cannot bypass the limit.

Once the local chain reaches the final PoW height, PoS fork choice governs branch selection and finalized checkpoints protect history. `getblockchaininfo` reports the active protection mode and protected height and hash. `maxreorgdepth` is null in `pos-finality` mode.

## The Next Chapter Of Verge

<p align="center">
  <img src="https://img.shields.io/badge/PQ%20payments-ML--DSA--44-05D9E8?style=for-the-badge&amp;labelColor=0D0221" alt="PQ payments using ML-DSA-44">
  <img src="https://img.shields.io/badge/PQ%20staking-Schnorr%20%2B%20ML--DSA--44-FF2A6D?style=for-the-badge&amp;labelColor=0D0221" alt="Hybrid Schnorr and ML-DSA-44 staking">
  <img src="https://img.shields.io/badge/PQ%20messaging-ML--KEM--768-9D4EDD?style=for-the-badge&amp;labelColor=0D0221" alt="PQ messaging using ML-KEM-768">
</p>

| ![Layer][table-layer] | ![What this branch adds][table-features] |
| :-- | :-- |
| **Payments** | Native PQ outputs, ML-DSA-44 spending, PQ receiving and change, and native PQ multisig |
| **Staking** | Bonded, stake-weighted public eligibility with hybrid Schnorr + ML-DSA-44 block and vote authentication |
| **Finality** | Stake-weighted fork choice, checkpoint justification/finalization, and protection of finalized history |
| **Messaging** | PQ encrypted SMSG, authenticated sender identities, complete `QXchat1` chatkeys, and confirmed on-chain payment authorization |
| **Qt wallet** | Separate legacy/PQ balance views, legacy-to-PQ migration, PQ receiving, sortable bonds, bond lifecycle status, and transaction confirmation badges |
| **Node operations** | Bounded PoS block prefetch, signing paused during catch-up, durable signing protection, incremental PoS persistence, and crash-recovery handling |
| **Capacity** | An **8,000,000-byte** serialized block limit at PoS activation, with transaction selection accounting for the PoS extension |

Post-quantum cryptography protects the operations that actually use it. Legacy coins are not automatically converted, and cryptography does not eliminate network outages, stake concentration, software defects, or metadata exposure.

## Post-Quantum Payments

### One Wallet, Two Generations Of Addresses

PQ coin addresses use **Bech32m** encoding with network-specific prefixes:

| ![Network][table-network] | ![PQ coin address starts with][table-pq-prefix] |
| :-- | :-- |
| Mainnet | `vergeqx1` |
| Testnet | `vergeqxtest1` |
| Regtest | `vergeqxreg1` |

These are native PQ destinations, not SegWit addresses. Both single-key destinations and PQ multisig policies use the network's PQ address family.

**In Verge-Qt:** select the PQ option on the **Receive** tab. Where PQ rules are active, a newly created wallet defaults to PQ receiving and change. Existing wallets retain their legacy keys and transaction history.

### One Phrase For PQ Receiving And Change

New wallets store a **24-word recovery phrase** in `wallet.dat`. New single-key PQ receiving addresses, change addresses, and the destination used by **Move legacy balance to PQ** derive from that wallet's active PQ seed. Upgrading an existing wallet does not change its legacy balances or convert older independent PQ keys.

On a trusted local console, `getwalletinfo` shows nonsecret PQ seed status. `getpqhdseed` reveals the secret phrase after unlock if the wallet is encrypted. To restore automatic derivation, use `setpqhdseed` with the original **18- or 24-word** phrase and account on the same network. This supports vergexvr's 18-word phrases without an extra seed passphrase. See [recovery instructions and rescan limits](RPC.md#mnemonic-recovery).

### StealthPQ Receiving Codes

[StealthPQ](doc/pq-stealth-addresses.md) lets you share one reusable code and receive each payment at a fresh PQ address. Mainnet codes begin with **`vergespqmain`**. The wallet enables StealthPQ alongside regular PQ addresses when bonding opens at block **9,759,120**.

In Verge-Qt, open **Receive → StealthPQ → Manage StealthPQ codes**. Register once for a network fee, **make a full wallet backup**, then share the code after confirmation. The sender pastes it into **Pay To** or uses [`sendtostealthpqaddress`](RPC.md#stealthpq-receiving-codes). Your wallet finds payments automatically. If your wallet is encrypted, unlock it once after startup to catch up on StealthPQ payments.

The reusable code stays off chain. Amounts and individual destinations remain public. Read the [privacy and key security guidance](doc/pq-stealth-addresses.md#privacy-and-key-security) before use. The wallet, Qt and multi-node test suites cover activation, payment discovery, recovery and spending.

Services issuing a fresh PQ address per invoice can use the [independent PQ address pool](contrib/pq-address-pool/README.md). The issuer holds public addresses and keeps a durable allocation record. The signing wallet holds the spending keys.

### Move Legacy Balance To PQ

The **Move legacy balance to PQ** action creates an on-chain transaction to a wallet-owned PQ destination. The destination appears in the address book and migration request history, so ownership and the transaction can be inspected afterward.

Migration requires spendable coins, the applicable transaction fees, an unlocked wallet when encrypted, and an active PQ network. It does not rewrite historical transactions or instantly convert locked, immature, or bonded balances.

> [!WARNING]
> **Back up after the PQ seed exists.** A complete `wallet.dat` backup containing that seed can recover later addresses derived from it; a backup taken before seed creation cannot. The phrase is not a full wallet backup: legacy and independent PQ keys, StealthPQ profiles, messaging identities, staking records, and address labels are separate. Keep full backups and never run duplicate copies of active staking credentials simultaneously.
>
> **Using a shared (PQ multisig) wallet?** The recovery phrase does not bring it back on its own. Every owner should make a new full `wallet.dat` backup after adding the shared address, and keep a copy of the policy: how many signatures it needs and every owner's PQ address. If only the phrase and the policy are left, restore the phrase, add the policy again with `addpqmultisigaddress`, then run `rescanblockchain`.

## Hybrid Proof Of Stake

### Permissionless Participation

There is no centrally approved validator list. Anyone who satisfies the bond and consensus rules can participate. Producer selection is weighted by **eligible XVG value**, not by wallet, node, or bond count.

The PQ mode uses public, deterministic stake-weighted eligibility instead of an elliptic-curve VRF. This avoids that classical cryptographic dependency, but the resulting producer schedule is publicly predictable. Block authorizations and checkpoint votes require both Schnorr and ML-DSA-44 signatures.

| ![Parameter][table-parameter] | ![Current testnet / regtest setting][table-setting] |
| :-- | :-- |
| Minimum bond | **1,000 XVG** |
| Bond maturity | **720 blocks** |
| Slot duration | **30 seconds** |
| Epoch length | **120 slots**, approximately one hour |
| Snapshot delay | **2 epochs** |
| Unbonding delay | **20,160 blocks** |
| Checkpoint quorum | **At least two-thirds** of the applicable eligible stake |
| Block compensation | **Transaction fees only; no new block subsidy** |

**In Verge-Qt:** configure the reserve balance and enable staking in the wallet options. Automatic bonding uses mature funds above the reserve. A mature bond can still be **awaiting snapshot** before becoming eligible.

**Manual control:** `createbond` creates and broadcasts a bond even while automatic staking is disabled. It is not a queued transaction waiting for the staking toggle.

| ![RPC][table-rpc] | ![Purpose][table-purpose] |
| :-- | :-- |
| `getposinfo` | Network stake, snapshots, slot occupancy, peers, justification, and finality |
| `getstakinginfo` | This wallet's staking policy, owned bonds, and eligible value |
| `listbonds` / `getbondinfo` | Bond maturity, snapshot membership, and lock status |
| `setstaking true` / `setstaking false` | Enable or disable automatic signing and production |
| `createbond` / `unbond` | Explicitly bond funds or begin the withdrawal delay |

Staking requires an online, synchronized node and access to its signing keys. Disabling staking or closing the wallet **does not unbond its funds or remove eligible bonds from snapshots**. Missed producers leave empty slots. If sufficient eligible voting weight is unavailable, finality pauses even if other producers continue building blocks. A transaction's confirmation badge is not a finality certificate.

## PQ Secure Messaging

### A Chatkey, Not A Coin Address

**SMSG** provides paid, encrypted wallet-to-wallet messaging. Create an identity through **Messages > My Chatkeys**, complete the wallet backup, and share the generated chatkey:

```text
QXchat1...
```

The send dialog has **one recipient field for the complete chatkey**. It contains the public identity and network information needed to derive the routing address; users do not need to split it into an address and a public key. A messaging chatkey is distinct from a `vergeqx1` PQ coin address.

| ![Protection][table-protection] | ![Implementation][table-implementation] |
| :-- | :-- |
| Key establishment | **ML-KEM-768 + ephemeral secp256k1 ECDH** |
| Message encryption | **HKDF-SHA256 + AES-256-GCM** |
| Identified sender authentication | **ML-DSA-44**, bound to the messaging identity and envelope |
| Contact identity | Complete PQ public-key bundle and fingerprint, pinned locally |
| Relay authorization | Funding transaction confirmed on the active chain |
| Retention | Sender-selected **1 to 31 days** |

New sends require the recipient's PQ keys; they do not silently fall back to classical encryption. Compare fingerprints through an independently authenticated channel when verifying a new contact.

> [!NOTE]
> **Message content stays off-chain. Payment does not.** The encrypted body travels over the SMSG network. Its funding transaction and payment commitment are public, and the receiver can inspect the funding transaction's inputs. Anonymous messaging omits the authenticated sender identity; it does not make the funding transaction anonymous.

Message funding uses the wallet's ordinary spendable coins, separately from the chat identity. The chatkey does not need its own balance. Bonded, immature, and otherwise locked funds remain unavailable.

Verge-Qt enables SMSG by default. The daemon leaves it disabled by default for infrastructure operators; opt in with `-smsg=1` or `smsg=1` in `verge.conf`. Compatible messaging peers must advertise PQ SMSG support. Running without wallet support does not provide message decryption or sending.

<details>
<summary><strong>Terminal workflow // PQ messaging on testnet</strong></summary>

Use an updated build with the PQ backend available. Unlock an encrypted wallet before generating messaging keys or sending. The wallet needs spendable funds for the message payment and transaction fee.

```sh
# Start a testnet daemon with messaging enabled.
./src/verged -testnet -daemon -smsg=1

# Generate a messaging identity. The response includes address, chatkey, and fingerprint.
./src/verge-cli -testnet smsgnewaddress "My chatkey"

# Save a full backup before sharing the new identity.
./src/verge-cli -testnet backupwallet "/absolute/writable/path/wallet-pq-messaging.dat"

# Use the returned local address as the sender and the recipient's complete chatkey.
./src/verge-cli -testnet smsgsend "YOUR_LOCAL_MESSAGING_ADDRESS" "RECIPIENT_QXchat1_CHATKEY" "Hello from Verge" true 31

./src/verge-cli -testnet smsginbox all
./src/verge-cli -testnet smsgoutbox all
```

The values in capitals and the backup path are placeholders. See the [RPC reference](RPC.md#secure-messaging) and [protocol specification](doc/PQPoS-Consensus.md#post-quantum-secure-messaging) for details.

</details>

## Get Started

**Download only from the [official releases](https://github.com/vergecurrency/verge/releases) or [official website](https://vergecurrency.com).** Select the build for your operating system and intended network, and follow the activation schedule above.

| ![Program][table-program] | ![Role][table-role] |
| :-- | :-- |
| `verge-qt` | Desktop wallet, balances, receiving, migration, staking, messaging, and RPC console |
| `verged` | Headless full node for operators and services |
| `verge-cli` | RPC client for a running node |
| `verge-tx` | Transaction utility |

For public testnet:

```sh
./src/qt/verge-qt -testnet
```

Or run a headless node:

```sh
./src/verged -testnet -daemon
./src/verge-cli -testnet getblockchaininfo
./src/verge-cli -testnet getposinfo
```

On macOS, install the application from its DMG into Applications before launching it with a network flag. Choose **ARM64** for Apple Silicon, including M-series Macs, and **x86_64** for Intel.

Testnet uses a separate `testnet3` data directory. Regtest uses `regtest`. Use a dedicated `-datadir` when running separate instances; do not open one wallet or data directory in multiple processes. Testnet coins have no mainnet value.

| ![Network][table-network] | ![Default P2P][table-p2p] | ![Default RPC][table-rpc-port] |
| :-- | --: | --: |
| Mainnet | `21102` | `20102` |
| Testnet | `21104` | `20104` |
| Regtest | `31102` | `18334` |

Local RPC clients use cookie authentication. For remote access, use [`rpcauth`](share/rpcauth/README.md), restrict `rpcbind` and `rpcallowip`, and keep RPC behind a firewall. Never expose a wallet RPC endpoint directly to the public internet.

## Build From Source

The main node uses **Autotools + Make**. Use the platform instructions and CI recipes for the selected architecture; there is no top-level CMake build for Verge Core.

| ![Build target in CI][table-build-target] | ![Architecture][table-architecture] | ![Instructions][table-instructions] |
| :-- | :-- | :-- |
| Ubuntu 24.04 / 26.04 | x86_64 | [Unix](doc/build-unix.md) |
| Raspberry Pi / Ubuntu ARM | aarch64 | [ARM64](doc/build-pi-aarch64.md) |
| macOS 26 | Intel x86_64 / Apple Silicon arm64 | [macOS](doc/build-osx.md) |
| Windows | x86_64, native MSVC toolchain | [Windows](doc/build-windows.md) / [MSVC tooling](contrib/windows-msvc) |

**Dependencies matter:** PQ-enabled networks require working **ML-DSA-44** support, and PQ messaging additionally requires **ML-KEM-768**. The pinned [OpenSSL dependency](depends/packages/openssl.mk) is **4.0.3 with repository security patches**. Use the maintained dependency/CI recipes rather than assuming a distribution's system OpenSSL includes the required algorithms. There is no classical fallback when the required PQ backend is unavailable.

The core supports C++14, with `--enable-cxx17` available; Qt 6 requires C++17. Wallet-enabled builds use Berkeley DB, and release builds use 4.8 for wallet compatibility. GUI builds also need Qt and their selected optional components. See [dependencies](doc/dependencies.md), [depends](depends/README.md), and the [current CI workflow](.github/workflows/check-commit.yml).

<details>
<summary><strong>Linux x86_64 // headless wallet-enabled build with pinned dependencies</strong></summary>

Install the platform prerequisites from the Unix build notes first. This builds `verged` and command-line tools without the Qt GUI; `NO_QT=1` does not disable the wallet.

```sh
git clone --branch master --recurse-submodules https://github.com/vergecurrency/verge.git
cd verge

make -C depends -j2 HOST=x86_64-linux-gnu NO_QT=1 install
./autogen.sh

export DEPENDS_PREFIX="$PWD/depends/x86_64-linux-gnu"
export CPPFLAGS="-I$DEPENDS_PREFIX/include"
export LDFLAGS="-L$DEPENDS_PREFIX/lib"
export PKG_CONFIG_PATH="$DEPENDS_PREFIX/lib/pkgconfig:$DEPENDS_PREFIX/share/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"

CONFIG_SITE="$DEPENDS_PREFIX/share/config.site" \
  ./configure --without-gui --disable-bench
make -j2
```

For a Qt wallet, follow the platform's GUI recipe. WebEngine is optional; builds without it omit WebEngine-backed features. Reduce parallelism on memory-constrained machines. A large, long-lived pool wallet can require substantially more memory than a small personal wallet.

</details>

### Verification

Use an isolated data directory and disposable wallets for testing. Functional tests start their own nodes; do not point them at a production wallet.

```sh
make check
python3 test/functional/test_runner.py
```

The [functional test directory](test/functional) includes PoW-to-PoS activation, snapshots, fork choice, finality, unbonding, restart/reindex recovery, PQ spending, and PQ SMSG scenarios. Passing tests is not a replacement for independent consensus and cryptographic review.

## The Existing XVG Chain

Before its configured PoS transition, Verge remains a multi-algorithm PoW chain using **Scrypt, X17, Lyra2REv2, Myr-Groestl, and Blake2s**, with a 30-second target spacing. PoS does not replace or rewrite that history.

The historical issuance schedule reached zero block subsidy after height **7,200,000**. Post-transition producers also receive transaction fees rather than a new staking subsidy. The mainnet's existing rules remain the authority until a coordinated activation changes them.

For the detailed historical subsidy schedule, see [GetBlockSubsidy](src/validation.cpp). Mining configuration belongs to the PoW phase; the staking toggle and bond lifecycle are separate from PoW mining.

## Documentation And Infrastructure

| ![Resource][table-resource] | ![Link][table-link] |
| :-- | :-- |
| PoS / PQ protocol | [Consensus specification](doc/PQPoS-Consensus.md) |
| Node and wallet commands | [RPC reference](RPC.md) |
| Build and operator notes | [Documentation](doc) |
| Mainnet explorer | [mempool.vergecurrency.com](https://mempool.vergecurrency.com) |
| Testnet explorer | [testnet.verge-blockchain.info](https://testnet.verge-blockchain.info) |
| Explorer source | [verge-mempool](https://github.com/vergecurrency/verge-mempool) |
| Containers | [Docker tooling](contrib/docker) |
| Releases and artifacts | [Wallet releases](https://github.com/vergecurrency/verge/releases) / [CI builds](https://github.com/vergecurrency/verge/actions) |

Explorers and other integrations need support for the active transaction formats and PoS block extensions. A working legacy integration does not automatically understand PQ destinations or distinguish confirmations from checkpoint finality.

## Community And Contributions

<p align="center">
  <a href="https://x.com/vergecurrency"><img src="https://raw.githubusercontent.com/vergecurrency/.github/main/profile/assets/link-x.svg" alt="Follow Verge on X"></a>
  <a href="https://discord.gg/vergecurrency"><img src="https://raw.githubusercontent.com/vergecurrency/.github/main/profile/assets/link-discord.svg" alt="Join Verge on Discord"></a>
  <a href="https://t.me/officialxvg"><img src="https://raw.githubusercontent.com/vergecurrency/.github/main/profile/assets/link-telegram.svg" alt="Join Verge on Telegram"></a>
</p>

Verge is community-driven and open source. Read the [contribution guide](CONTRIBUTING.md), open a focused pull request, or report a reproducible non-security bug through the [issue tracker](https://github.com/vergecurrency/verge/issues).

**Report suspected vulnerabilities privately** to [contact@vergecurrency.com](mailto:contact@vergecurrency.com). Do not publish exploit details, wallet secrets, RPC credentials, or private logs in an issue.

<details>
<summary><strong>Support development // acknowledgments</strong></summary>

Donations support the open-source development effort:

| ![Network][table-network] | ![Donation address][table-donation] |
| :-- | :-- |
| Verge / XVG | `DDd1pVWr8PPAw1z7DRwoUW6maWh5SsnCcp` |
| Bitcoin / BTC | `bc1qay9r9ujxhz28dae5kjuq4jfhdjj5e3xmn0mmqt` |

Thanks to Sunerok, CryptoRekt, MKinney, BearSylla, Hypermist, Pallas1, FuzzBawls, BuZz, glodfinch, InfernoMan, AhmedBodi, BitSpill, MentalCollatz, ekryski, and everyone contributing to the Verge ecosystem.

</details>

<p align="center"><strong>OPEN SOURCE SINCE 2014 // BUILT BY THE COMMUNITY // XVG</strong><br>
<a href="LICENSE">MIT License</a> &nbsp;&middot;&nbsp; <a href="https://github.com/vergecurrency/verge/graphs/contributors">Contributors</a> &nbsp;&middot;&nbsp; <a href="https://github.com/orgs/vergecurrency/repositories">Explore the ecosystem</a></p>

<p align="center"><img src="https://raw.githubusercontent.com/vergecurrency/.github/main/profile/assets/footer.svg" alt="Independent, decentralized, and open source since 2014" width="100%"></p>

<!-- Retrowave table headers; table contents remain native Markdown. -->
[table-pq-test]: https://img.shields.io/badge/PQ%20TEST-B51756?style=flat-square
[table-pq-checks]: https://img.shields.io/badge/WHAT%20IT%20VERIFIES-007F8B?style=flat-square
[table-pq-result]: https://img.shields.io/badge/LIVE%20CI%20RESULT-7B2CBF?style=flat-square
[pq-ci-runs]: https://github.com/vergecurrency/verge/actions/workflows/pq-tests.yml?query=branch%3Amaster
[pq-ci-crypto]: https://img.shields.io/github/check-runs/vergecurrency/verge/master?nameFilter=PQ%20Cryptography&label=CI&labelColor=0D0221&style=flat-square
[pq-ci-multisig]: https://img.shields.io/github/check-runs/vergecurrency/verge/master?nameFilter=PQ%20Multisig&label=CI&labelColor=0D0221&style=flat-square
[pq-ci-payments]: https://img.shields.io/github/check-runs/vergecurrency/verge/master?nameFilter=PQ%20Payments&label=CI&labelColor=0D0221&style=flat-square
[pq-ci-eligibility]: https://img.shields.io/github/check-runs/vergecurrency/verge/master?nameFilter=PQ%20Eligibility&label=CI&labelColor=0D0221&style=flat-square
[pq-ci-consensus]: https://img.shields.io/github/check-runs/vergecurrency/verge/master?nameFilter=PQ%20Consensus&label=CI&labelColor=0D0221&style=flat-square
[pq-ci-wallet]: https://img.shields.io/github/check-runs/vergecurrency/verge/master?nameFilter=PQ%20Wallet&label=CI&labelColor=0D0221&style=flat-square
[pq-ci-messaging]: https://img.shields.io/github/check-runs/vergecurrency/verge/master?nameFilter=PQ%20Messaging&label=CI&labelColor=0D0221&style=flat-square
[pq-ci-gui]: https://img.shields.io/github/check-runs/vergecurrency/verge/master?nameFilter=PQ%20Qt%20Wallet&label=CI&labelColor=0D0221&style=flat-square
[pq-ci-recovery]: https://img.shields.io/github/check-runs/vergecurrency/verge/master?nameFilter=PQ%20Recovery&label=CI&labelColor=0D0221&style=flat-square
[pq-ci-network]: https://img.shields.io/github/check-runs/vergecurrency/verge/master?nameFilter=PQ%20Networking&label=CI&labelColor=0D0221&style=flat-square
[pq-ci-stress]: https://img.shields.io/github/check-runs/vergecurrency/verge/master?nameFilter=PQ%20Stress&label=CI&labelColor=0D0221&style=flat-square
[table-network]: https://img.shields.io/badge/NETWORK-007F8B?style=flat-square
[table-bond-rules]: https://img.shields.io/badge/PQ%20SPENDING%20%2F%20BOND%20RULES-7B2CBF?style=flat-square
[table-pos-transition]: https://img.shields.io/badge/POS%20TRANSITION-B51756?style=flat-square
[table-purpose]: https://img.shields.io/badge/PURPOSE-0D0221?style=flat-square
[table-layer]: https://img.shields.io/badge/LAYER-B51756?style=flat-square
[table-features]: https://img.shields.io/badge/WHAT%20THIS%20BRANCH%20ADDS-007F8B?style=flat-square
[table-pq-prefix]: https://img.shields.io/badge/PQ%20COIN%20ADDRESS%20STARTS%20WITH-7B2CBF?style=flat-square
[table-parameter]: https://img.shields.io/badge/PARAMETER-B51756?style=flat-square
[table-setting]: https://img.shields.io/badge/CURRENT%20TESTNET%20%2F%20REGTEST%20SETTING-007F8B?style=flat-square
[table-rpc]: https://img.shields.io/badge/RPC-7B2CBF?style=flat-square
[table-protection]: https://img.shields.io/badge/PROTECTION-B51756?style=flat-square
[table-implementation]: https://img.shields.io/badge/IMPLEMENTATION-007F8B?style=flat-square
[table-program]: https://img.shields.io/badge/PROGRAM-7B2CBF?style=flat-square
[table-role]: https://img.shields.io/badge/ROLE-007F8B?style=flat-square
[table-p2p]: https://img.shields.io/badge/DEFAULT%20P2P-7B2CBF?style=flat-square
[table-rpc-port]: https://img.shields.io/badge/DEFAULT%20RPC-B51756?style=flat-square
[table-build-target]: https://img.shields.io/badge/BUILD%20TARGET%20IN%20CI-B51756?style=flat-square
[table-architecture]: https://img.shields.io/badge/ARCHITECTURE-7B2CBF?style=flat-square
[table-instructions]: https://img.shields.io/badge/INSTRUCTIONS-007F8B?style=flat-square
[table-resource]: https://img.shields.io/badge/RESOURCE-7B2CBF?style=flat-square
[table-link]: https://img.shields.io/badge/LINK-007F8B?style=flat-square
[table-donation]: https://img.shields.io/badge/DONATION%20ADDRESS-B51756?style=flat-square
