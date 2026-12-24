<div align="center">

# 🌐 VergeQX // v27.2

### ＴＨＥ  P O S T  ＱＵＡＮＴＵＭ  ＥＲＡ

![Release v27.2](https://img.shields.io/badge/RELEASE-v27.2-ff00ff?style=for-the-badge)
![Mainnet](https://img.shields.io/badge/NETWORK-MAINNET-00e5ff?style=for-the-badge)
![Verginal NFT listings](https://img.shields.io/badge/NEW-PQ_VERGINAL_LISTINGS-00ffbb?style=for-the-badge)
![Wallet recovery](https://img.shields.io/badge/WALLET-RECOVERY_HARDENING-fb923c?style=for-the-badge)
![Post-quantum cryptography](https://img.shields.io/badge/CRYPTOGRAPHY-POST--QUANTUM-9d00ff?style=for-the-badge)
![PQPoS consensus](https://img.shields.io/badge/CONSENSUS-PQPoS-ff0080?style=for-the-badge)

━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━

**FIXED-PRICE VERGINAL LISTINGS · POST-QUANTUM SIGNING · SAFER WALLET RECOVERY**

━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━

</div>

## ⚡ List Verginals from a post-quantum address

**Set your price. Sign from a PQ address. Let the buyer complete the sale.**

Verge Core **27.2** brings fixed-price Verginal listings to native post-quantum (PQ) addresses. A seller can sign the input holding the Verginal and lock in the exact XVG payout. The buyer can then add funding and the outputs needed to complete the purchase. The sale can settle in one transaction, with the seller's payout and the Verginal transfer together.

Verginals uses the same fixed-price sale flow for legacy and PQ listings. With 27.2, sellers can authorize that listing from a native PQ output using ML-DSA-44. The new signing mode also supports native PQ multisig, so a shared wallet can authorize a listing under its existing signing policy. [Verginals marketplace](https://verginals.com/)

## 🗓️ Mainnet upgrade before block 9,759,120

> [!IMPORTANT]
> **Verge Core v26 and earlier are incompatible with mainnet validation starting at block 9,759,120**, when native PQ payments and bonding activate. Upgrade to **v27.2** before that height. Older v27 builds with the previous PQ signing rules reject blocks containing the new listing signatures.

| Mainnet block | What activates |
| ---: | --- |
| **9,759,120** | Native PQ payments and stake bonding become available. Verge Core 27.2 also enables fixed-price listing signatures for native PQ inputs. |
| **9,780,000** | Post-quantum proof of stake (PQPoS) replaces mining. Blocks and checkpoint votes require both Schnorr and ML-DSA-44 signatures. |

## 💎 How a fixed-price sale works

The seller signs a listing that fixes their XVG payout. The inscription stays in the seller's wallet until a buyer completes the purchase. Verge Core 27.2 adds the native PQ signing path shown below.

```mermaid
flowchart TB
    L["Legacy listing<br/>Seller signs a legacy input"]
    Q["Native PQ listing · New in 27.2<br/>Seller signs a PQ input with ML-DSA-44"]
    L --> P["Signed offer on Verginals<br/>Seller's XVG amount and payout address are fixed"]
    Q --> P
    P --> B["Buyer accepts the offer<br/>Funds the purchase and signs their inputs"]
    B --> T["One on-chain transaction<br/>Pays the seller and transfers the inscription"]
    T --> X["Seller receives XVG"]
    T --> N["Buyer receives the Verginal"]
    classDef legacy fill:#1e293b,stroke:#94a3b8,color:#f8fafc,stroke-width:2px
    classDef pq fill:#31174d,stroke:#d8b4fe,color:#faf5ff,stroke-width:3px
    classDef market fill:#082f49,stroke:#38bdf8,color:#f0f9ff,stroke-width:2px
    classDef settlement fill:#064e3b,stroke:#34d399,color:#ecfdf5,stroke-width:2px
    class L legacy
    class Q pq
    class P,B market
    class T,X,N settlement
```

| Signature mode | What it authorizes |
| --- | --- |
| **`SIGHASH_ALL`** | The default for wallet payments. The signature commits to all inputs and outputs. |
| **`SIGHASH_SINGLE \| SIGHASH_ANYONECANPAY`** | The seller's signature commits to the input being spent and the payout output at the same index. The buyer can add funding inputs and other outputs. Changing the payout amount or destination invalidates that signature. |

<details>
<summary><strong>For marketplace developers · Signing and settlement</strong></summary>

1. Build the seller's partial transaction with the seller's payout at the same index as the Verginal input.
2. Sign the seller's native PQ or PQ multisig input with ML-DSA-44 using `SINGLE|ANYONECANPAY`. Each policy-required PQ signature uses the selected mode.
3. Construct the buyer's side with the funding, delivery, and change outputs required by the marketplace. Preserve the seller's signed input and payout, and verify the Verginal's destination with the indexer before signing the buyer's inputs and broadcasting.

```sh
verge-cli signrawtransactionwithwallet "<listing-tx-hex>" '[]' "SINGLE|ANYONECANPAY"
```

Verge Core validates the transaction and its signatures. Marketplace software handles Verginal indexing, listing discovery, and asset routing. The new mode requires a corresponding payout output, and PQ signatures on bond and unbond spends continue to use `SIGHASH_ALL`. After PQPoS activates, the wallet applies the PoS replay-protection domain. Recreate and re-sign any unconfirmed listing carried over from before that boundary.

The new mode is available on regtest. Public testnet requires its own activation height.

</details>

## 🛡️ Wallet recovery hardening since 27.1.1

Verge Core 27.2 writes salvaged Berkeley DB wallet records to a separate database and verifies it before replacing the wallet. The replacement happens in one database transaction. If recovery fails, the original wallet stays in place. If it succeeds, Verge Core keeps the original as a timestamped backup.

Recovery now fails when a required record can't be read or a database write, commit, or close fails. Regression tests cover successful backup creation and preservation of the original wallet when recovery fails. [Wallet recovery hardening · `5db8ec45`](https://github.com/vergecurrency/verge/commit/5db8ec45663f7248bfc568f9506e1e3610a14449)

The PQPoS specification also links to the correct path for the existing NIST ACVP ML-DSA-44 conformance fixtures.

## 🧰 Updated release dependencies

| Component | Version |
| --- | --- |
| OpenSSL | 4.0.4 |
| Boost | 1.93.0 |
| zlib | 1.4 |
| Qt | 6.12.1 |
| Qt WebEngine | 6.140.1 |

The Trade widget continues to use Qt WebEngine in Verge-Qt on Windows, macOS, and x86-64 Linux. The embedded Tor version remains 0.4.9.18. About Verge now includes the StealthPQ copyright credit for Justin Valo.

**[Transaction RPC reference](https://github.com/vergecurrency/verge/blob/f18ee9c9deaf5d8bd2e106beb5dfcc39352465b3/RPC.md#raw-transactions) · [PQPoS specification](https://github.com/vergecurrency/verge/blob/f18ee9c9deaf5d8bd2e106beb5dfcc39352465b3/doc/PQPoS-Consensus.md)**

> **Windows portable ZIP:** On a clean Windows system, run `vc_redist.x64.exe` from the ZIP folder before launching `verge-qt.exe`.
