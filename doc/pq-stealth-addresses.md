# StealthPQ

Give a payer one reusable receiving code. They paste it into **Pay To** and send XVG. Each send creates a fresh native PQ destination. Your wallet recognizes incoming payments as it syncs, even if it was offline when the sender paid.

```mermaid
flowchart LR
    C["One StealthPQ code<br/>vergespqmain…"]
    C -->|First payment| A["Fresh PQ address A"]
    C -->|Second payment| B["Fresh PQ address B"]
    A --> W["Your wallet"]
    B --> W
```

The code stays out of both payment transactions. An explorer shows each destination and amount. It cannot look up a list of receipts by treating the code as a payment address. See [what observers can learn](#privacy-and-key-security) before sharing a code publicly.

## Availability

StealthPQ follows the same activation rule as regular PQ addresses and bonding. On mainnet, the first eligible block is **9,759,120**. The later switch to PoS block production at 9,780,000 does not change the code. The wallet checks eligibility for the next block, so it can prepare a registration when the synced tip is 9,759,119. A registration must confirm in an eligible block before the wallet releases its code.

| Network | Receiving code begins with | On-chain destination begins with | First eligible block |
| --- | --- | --- | ---: |
| Mainnet | `vergespqmain` | `vergeqx1` | 9,759,120 |
| Testnet | `vergetestspq` | `vergeqxtest1` | 1 |
| Regtest | `vergespqreg3` | `vergeqxreg1` | 1 by default |

On testnet, start Verge-Qt with `verge-qt -testnet` or the daemon with `verged -testnet`. StealthPQ is already enabled there. No additional feature flag is needed.

Both wallets need StealthPQ support, ML-KEM-768 and ML-DSA-44. Sync both nodes on the same network. The receiving wallet needs spendable XVG for a one-time network fee per registration. The fee depends on the transaction size and fee rate. Copying or reusing a code costs nothing. The sender pays the usual transaction fee for each payment.

> [!IMPORTANT]
> **Make a full wallet backup after each registration, before sharing the code.** A recovery phrase or an older backup alone cannot recover the profile's scan material. Keep the backup and wallet passphrase secure.

## Receive and send in Verge-Qt

1. In the receiving wallet, open **Receive → StealthPQ → Manage StealthPQ codes**. Choose **Register new code**, unlock the wallet if prompted, review the fee and confirm. Opening the manager does not create a transaction.
2. Back up the wallet. When the registration shows **Ready**, select it and choose **Copy receiving code**. If the registration is not in a backup yet, Verge-Qt asks you to save one before it shows the code. Share all 108 characters through an authenticated channel. The code is case-sensitive.
3. In the paying wallet, paste the code into **Send → Pay To**, enter the amount and review the confirmation. The code must be the only recipient in that send.
4. Check the receiving wallet's transaction history. After starting an encrypted wallet, unlock it once to find any new StealthPQ payments. It continues recognizing payments after you lock it for the rest of that session. Unlock it to spend received XVG using the usual wallet controls.

## Use verge-cli

These examples use mainnet. Add `-testnet` or `-regtest` to every command for the corresponding network. Use the correct wallet on each node.

**Receiver** — Register once. Save the returned `txid` and use a new, private absolute path for the backup.

```sh
verge-cli getnewstealthpqcode
verge-cli backupwallet "/absolute/private/path/stealthpq-wallet.dat"
verge-cli getstealthpqcode "REGISTRATION_TXID"
```

Poll the last command until `status` is `ready` and `backup_required` is `false`. Share only the `code` value. To find a previous registration, call `liststealthpqcodes`. An `unbroadcast` registration is saved in the wallet for rebroadcast. Repeating `getnewstealthpqcode` creates another registration and charges another fee.

**Sender** — Replace the placeholder with the complete code. This example sends 10 XVG.

```sh
verge-cli sendtostealthpqaddress "RECEIVING_CODE" 10
```

The result is the payment transaction ID. Check `gettransaction` in the receiving wallet or use `listunspent` to see confirmed, unspent outputs. See the [RPC reference](../RPC.md#stealthpq-receiving-codes) for status handling and optional arguments.

## How the payment works

```mermaid
sequenceDiagram
    participant R as Receiving wallet
    participant B as Verge blockchain
    participant S as Sending wallet
    R->>R: Create a scan key and a separate spending root
    R->>B: Register an encrypted public profile
    B-->>R: Confirm the registration at height H
    R-->>S: Share the reusable code once
    loop Each payment
        S->>B: Read the registration block at H locally
        S->>S: Verify the record and derive a fresh PQ destination
        S->>B: Pay the destination and include an announcement
        B-->>R: Deliver the transaction during sync
        R->>R: Match the announcement to a positive PQ output
    end
    R->>R: Reconstruct the signing key when spending
```

### 1. Registration keeps the shared code short

The wallet generates a scan key pair and a separate spending root. The one-time registration puts the encrypted public receiving profile on-chain so each sender can retrieve it using the short code. Its data output carries zero XVG. The wallet pays a network fee and keeps the private scan key and spending root locally. Before registration, the wallet checks that it can resolve the profile, recognize a locally generated payment and sign and verify a message for that destination.

A confirmed registration gives the sender a block to look up. The 12-character prefix identifies the network. The remaining 96 characters encode 72 bytes using unpadded base64url.

| Field | Bytes | Purpose |
| --- | ---: | --- |
| Block height | 4 | Locates the registration block, encoded little-endian |
| Read key | 32 | Decrypts the public receiving profile |
| SHA-256 commitment | 32 | Identifies the exact registration script within the block |
| Checksum | 4 | First four bytes of SHA-256 over the prefix and the preceding 68 bytes |

The checksum catches transcription errors. Verify the code with the recipient to protect against substitution.

### 2. The sender creates a fresh destination

The sender checks the network, checksum and registration height, then finds the committed script in the local active chain. AES-256-GCM authenticates the encrypted profile and binds it to the network. The profile contains a 2,944-byte packed public vector and a 1,184-byte ML-KEM-768 public key.

For each payment, ML-KEM encapsulation produces a fresh shared secret and a ciphertext. The wallet uses the secret to derive a public-key adjustment, combines it with the profile's public vector and pays the resulting ML-DSA-44 key hash. A zero-value announcement carries the ciphertext in the same transaction. The sender knows the resulting destination and adjustment. Spending also requires the recipient's secret key material.

### 3. The wallet detects and spends the output

The receiving wallet decapsulates the announcement using its scan key and reconstructs the expected public key. It credits a payment only when a positive output matches that key hash. The wallet saves the matching profile reference, ciphertext and public key. When spending, it derives the expanded signing key in memory using the spending root and the announcement. The normal PQ script rules verify the signature. Mainnet, testnet and regtest each use separate derivation labels for the shared matrix, profile master vector, payment adjustment and child-key nonce. Those labels are fixed so receiving codes and spending keys remain usable across wallet upgrades.

## Relay and block compatibility

| Data output | Version 1 tag | Payload | Script size |
| --- | --- | --- | ---: |
| Registration | `SPR` | 12-byte nonce, 4,128 encrypted bytes and 16-byte authentication tag | 4,186 bytes |
| Payment announcement | `SPQ` | 1,088-byte ML-KEM ciphertext | 1,101 bytes |

Each uses one zero-value `OP_RETURN` with data pushes of at most 520 bytes. After PQ activation, updated nodes with default standard relay policy allow these exact frame layouts. A payment announcement also requires a positive native PQ key-hash output. The ordinary 83-byte data limit and single-data-output rule remain in place. Nodes check the layout at relay time. Only a wallet with the necessary key material can authenticate the encrypted contents.

The existing block and script rules handle both transactions. No new opcode, consensus change, transaction index or directory service is required. Relay still needs a path through peers to a block producer that accepts these transactions. Older strict peers may decline them. An explicit `-datacarriersize` limit overrides the default exception, including an explicit value of 83. Setting `-datacarrier=0` disables standard data relay.

## Recovery and troubleshooting

| Symptom | What to check |
| --- | --- |
| StealthPQ is disabled | Check the network, sync progress and the activation height for regular PQ addresses. |
| Registration is pending | Wait for confirmation. Check the registration transaction and peer relay before paying for another registration. |
| A confirmed registration says `locked` | Unlock the wallet once after startup to access its receiving code and catch up on StealthPQ payments. |
| Registration is conflicted or its block disconnected | Stop sharing the code. Check `getstealthpqcode` after reconfirmation. A change in registration height changes the code. |
| Registration block unavailable | The sender needs that block on disk. Check sync and pruning, then use a node with the required block. |
| Profile missing or invalid | Check the network and exact code. Ask the receiver for the current confirmed code. |
| The wallet could not save an incoming payment | Check free space and wallet storage permissions. Once storage is working, run `rescanblockchain` from the payment height or earlier. If the failure occurred during normal sync, restarting also retries confirmed payments from the last saved sync point. |
| The code manager reports an incomplete scan | Some payments may be missing. Check storage, cryptographic support and block availability, then unlock again or rescan from before the affected payment. Check `getwalletinfo` for [StealthPQ scan status](../RPC.md#stealthpq-receiving-codes). |
| Backup is blocked for encryption cleanup | Check available disk space and wallet storage, then unlock to retry cleanup. Wait for `backupwallet` to succeed before sharing a code. |
| A receipt is missing after restore | Load a full backup made after registration, sync and unlock if the wallet is encrypted. If necessary, run `rescanblockchain` from the registration height or earlier. The required blocks must be available. |

## Privacy and key security

- Anyone with the code can locate the registration and decrypt its public receiving profile. The code's read key opens only that profile. The recipient keeps the private scan key and the keys that authorize spending. The registration transaction, funding inputs, announcement, payment amounts, destinations and later spends are public. A sender can link their own payments to the code. Timing, coin selection and spending several outputs together can reveal additional links.
- Within a network, a shared matrix makes spent StealthPQ public keys recognizable as a group. Transaction inputs and outputs are publicly visible.
- Encrypted wallets protect the scan seed, read key and the records linking payments to a profile with AES-256-GCM. The wallet keeps its scanning material in memory after the first unlock so it can continue recognizing payments through later locks. Spending still requires an unlocked wallet. Existing encrypted wallets upgrade their StealthPQ records on first unlock. Once upgraded, the file requires a Verge version that supports encrypted StealthPQ records. Make a fresh backup after upgrading and protect older backups, which can still contain readable scanning material.
- A new announcement with an unknown PQ destination can require one ML-KEM decapsulation per receiving profile. The wallet reuses its prepared scan keys and skips destinations it already recognizes.
- StealthPQ derives related keys using a shared matrix and additive secret vectors. Exposure of one derived private key, especially together with a sender's adjustment, may compromise related keys. If you suspect exposure, stop using the profile and move funds to fresh, independently generated keys.

## Verification

The wallet suite checks the mainnet activation boundary, network-specific codes, profile authentication, distinct destinations, spending keys and standard relay limits. It also covers scan failures, interrupted encryption cleanup and failed writes to either the receipt or transaction record. It checks that a rescan or restart recovers the payment and its spending key. Verge-Qt tests cover activation, the receiving-code manager, pasting a code and confirming or cancelling a send. The two-node functional test covers registration, a chain reorganization, locked-wallet discovery, backup restoration, restart and spending. Run it against a local build using the following command.

```sh
python test/functional/wallet_stealthpq.py --mode=native
```
