# Verge Core RPC Reference

This document lists the RPC commands registered by `verged` and `verge-qt`.
Examples use `verge-cli`; JSON-RPC clients can call the same method names with the listed parameters.

Use `verge-cli help <command>` for the exact JSON result schema exposed by the running binary.

## Notes

- Secure messaging is paid-only. `smsgsend` defaults to 31 days retention and accepts either a recipient address or a shared chatkey line in the form `address-publickey`.
- Verge does not use SegWit/witness data. Some raw transaction and wallet RPC arguments retain old Bitcoin-compatible names such as `iswitness` or `address_type`; use non-witness transaction data.
- Hidden and deprecated commands are listed because they are registered RPC commands, but they are mainly for compatibility, testing, or advanced operator workflows.

## Control

| Command | Usage | Example |
| --- | --- | --- |
| `help` | `help ( "command" )` | `verge-cli help smsgsend` |
| `stop` | `stop ( "wait" )` | `verge-cli stop` |
| `uptime` | `uptime` | `verge-cli uptime` |
| `getmemoryinfo` | `getmemoryinfo ( "mode" )` | `verge-cli getmemoryinfo` |
| `logging` | `logging ( ["include",...] ["exclude",...] )` | `verge-cli logging '["net","smsg"]' '[]'` |

## Blockchain

| Command | Usage | Example |
| --- | --- | --- |
| `getblockchaininfo` | `getblockchaininfo` | `verge-cli getblockchaininfo` |
| `getpqinfo` | `getpqinfo` | `verge-cli getpqinfo` |
| `getchaintxstats` | `getchaintxstats ( nblocks "blockhash" )` | `verge-cli getchaintxstats 2016` |
| `getblockstats` | `getblockstats "hash_or_height" ( ["stats",...] )` | `verge-cli getblockstats 100000` |
| `getbestblockhash` | `getbestblockhash` | `verge-cli getbestblockhash` |
| `getblockcount` | `getblockcount` | `verge-cli getblockcount` |
| `getblock` | `getblock "blockhash" ( verbosity )` | `verge-cli getblock 0000000000000000000000000000000000000000000000000000000000000000 1` |
| `getblockhash` | `getblockhash height` | `verge-cli getblockhash 100000` |
| `getblockheader` | `getblockheader "blockhash" ( verbose )` | `verge-cli getblockheader 0000000000000000000000000000000000000000000000000000000000000000 true` |
| `getchaintips` | `getchaintips` | `verge-cli getchaintips` |
| `getdifficulty` | `getdifficulty` | `verge-cli getdifficulty` |
| `getmempoolancestors` | `getmempoolancestors "txid" ( verbose )` | `verge-cli getmempoolancestors <txid> true` |
| `getmempooldescendants` | `getmempooldescendants "txid" ( verbose )` | `verge-cli getmempooldescendants <txid> true` |
| `getmempoolentry` | `getmempoolentry "txid"` | `verge-cli getmempoolentry <txid>` |
| `getmempoolinfo` | `getmempoolinfo` | `verge-cli getmempoolinfo` |
| `getrawmempool` | `getrawmempool ( verbose )` | `verge-cli getrawmempool true` |
| `gettxout` | `gettxout "txid" n ( include_mempool )` | `verge-cli gettxout <txid> 0 true` |
| `gettxoutsetinfo` | `gettxoutsetinfo` | `verge-cli gettxoutsetinfo` |
| `pruneblockchain` | `pruneblockchain height` | `verge-cli pruneblockchain 100000` |
| `savemempool` | `savemempool` | `verge-cli savemempool` |
| `verifychain` | `verifychain ( checklevel nblocks )` | `verge-cli verifychain 3 6` |
| `preciousblock` | `preciousblock "blockhash"` | `verge-cli preciousblock <blockhash>` |
| `gettxoutproof` | `gettxoutproof ["txid",...] ( "blockhash" )` | `verge-cli gettxoutproof '["<txid>"]'` |
| `verifytxoutproof` | `verifytxoutproof "proof"` | `verge-cli verifytxoutproof <proof>` |

`getblockchaininfo` also returns `reorgprotectionmode`, `maxreorgdepth`, `reorgprotectedheight`, and `reorgprotectedhash`. Under `pow-depth`, the local automatic PoW rollback limit is 6; `preciousblock` and `reconsiderblock` do not override it. Under `pos-finality`, `maxreorgdepth` is null and the protected height/hash identify the finalized checkpoint, or are null if unavailable. The fixed PoW limit does not override PoS fork choice or finality; see [reorganization protection](README.md#reorganization-protection). Verify the intended chain before deliberate recovery actions.

### Public PQ Capabilities

`getpqinfo` is a read-only, wallet-independent protocol contract for ElectrumX,
mobile wallets, explorers and other clients. It accepts no parameters and works
before and after PQ/PQPoS activation. No wallet, `txindex`, `posutxoindex`,
database migration or reindex is required. It does not scan bonds or UTXOs.

| Object Or Field | Contents |
| --- | --- |
| `schema_version` | Capability schema version; currently `1`. |
| `network`, `network_id`, `genesis_hash` | Selected chain name, numeric signature-domain network ID and genesis identity. |
| `atomic_units_per_coin` | Integer denomination: `1000000` atomic units per XVG. |
| `chain` | Selected tip height/hash, IBD/service readiness, whether the tip is PoS, and next-candidate height, proof type and PQ-spending status. |
| `activation` | Configured `bond_rules_height`, `pq_spending_height` and `pos_height`. Regtest overrides are reflected. |
| `addresses` | Native Bech32m HRP and accepted network-scoped aliases, key-ID/payload sizes, single-key and multisig script types, and multisig payload version. These are not witness programs. |
| `headers` | 80-byte PoW and 112-byte PQPoS sizes, PoS version bit/zero-`nBits` discriminator, required PoS nonce and block-ID hash algorithms. |
| `transactions` | Timestamp/non-witness encoding, post-PoS transaction version, replay marker and required signature-hash flag. |
| `signing` | ML-DSA-44 backend availability, key-seed/public-key/signature sizes, key-ID domain/hash, transaction context, replay domain, hybrid producer authentication and eligibility scheme. |
| `limits` | Next-candidate block byte/weight limits, standard transaction byte limit, pre-PoS scriptSig limit, native PQ multisig proof/key limits and PQ signature sigop cost. |

`chain.pos_active` describes the selected tip. `chain.pq_spending_active` and
`chain.next_block_proof` describe the next candidate height, so the last PoW
tip already reports `next_block_proof: "pos"`. Reorganizations can change
these observations. Synchronization/readiness flags remain separate from
configured protocol capabilities.

Collectors may cache static protocol objects, but must refresh `chain` and
the next-block limits as the selected tip changes. Pin the expected
network/genesis and supported signing rules; metadata supplied by a server is
not a trust root or permission to negotiate an unreviewed algorithm. The
response is not a fee estimate, transaction-acceptance guarantee, finality
proof or specification of the Core wallet's key derivation. `key_seed_bytes`
is an algorithm size, not exported key material. No mnemonic, private key,
wallet identifier or peer address is included.

Example for testnet: `verge-cli -testnet getpqinfo`. Keep the daemon RPC
authenticated/private; public-facing services should expose only a restricted,
cached read-only API.

## Network

| Command | Usage | Example |
| --- | --- | --- |
| `getconnectioncount` | `getconnectioncount` | `verge-cli getconnectioncount` |
| `ping` | `ping` | `verge-cli ping` |
| `getpeerinfo` | `getpeerinfo` | `verge-cli getpeerinfo` |
| `addnode` | `addnode "node" "add|remove|onetry"` | `verge-cli addnode 127.0.0.1:20102 onetry` |
| `disconnectnode` | `disconnectnode ( "address" nodeid )` | `verge-cli disconnectnode 127.0.0.1:20102` |
| `getaddednodeinfo` | `getaddednodeinfo ( "node" )` | `verge-cli getaddednodeinfo` |
| `getnettotals` | `getnettotals` | `verge-cli getnettotals` |
| `getnetworkinfo` | `getnetworkinfo` | `verge-cli getnetworkinfo` |
| `setban` | `setban "subnet" "add|remove" ( bantime absolute )` | `verge-cli setban 192.0.2.0/24 add 86400 false` |
| `listbanned` | `listbanned` | `verge-cli listbanned` |
| `clearbanned` | `clearbanned` | `verge-cli clearbanned` |
| `setnetworkactive` | `setnetworkactive true|false` | `verge-cli setnetworkactive true` |
| `getnodeaddresses` | `getnodeaddresses ( count )` | `verge-cli getnodeaddresses 8` |

## Mining And Fees

| Command | Usage | Example |
| --- | --- | --- |
| `getnetworkhashps` | `getnetworkhashps ( nblocks height )` | `verge-cli getnetworkhashps` |
| `getallnetworkhashps` | `getallnetworkhashps ( nblocks height )` | `verge-cli getallnetworkhashps 120` |
| `getmininginfo` | `getmininginfo` | `verge-cli getmininginfo` |
| `prioritisetransaction` | `prioritisetransaction "txid" dummy fee_delta` | `verge-cli prioritisetransaction <txid> 0 10000` |
| `getblocktemplate` | `getblocktemplate ( template_request algorithm )` | `verge-cli getblocktemplate '{}' scrypt` |
| `decodeblock` | `decodeblock "hexdata"` | `verge-cli decodeblock <blockhex>` |
| `reserializeblock` | `reserializeblock "hexdata"` | `verge-cli reserializeblock <blockhex>` |
| `estimatesmartfee` | `estimatesmartfee conf_target ( "estimate_mode" )` | `verge-cli estimatesmartfee 6` |

## Raw Transactions

At PoS activation, raw-transaction creation, funding, combining, and signing
automatically use the replay-protected PoS format 5 transaction envelope and the
selected network's PoS signature domain. A legacy transaction prepared before
activation must be recreated and re-signed if it was not confirmed before the
fork.

For a fixed-price listing from a native PQ or PQ multisig output, use
`signrawtransactionwithwallet "<txhex>" '[]' "SINGLE|ANYONECANPAY"`.
Put the seller's payout at the same index as the seller's input. The buyer
can append funding inputs and other outputs before signing the completed
transaction with the default `ALL`. This option is scheduled for mainnet
block 9,759,120 and is available on regtest. It requires a separate activation
on public testnet.

| Command | Usage | Example |
| --- | --- | --- |
| `getrawtransaction` | `getrawtransaction "txid" ( verbose "blockhash" )` | `verge-cli getrawtransaction <txid> true` |
| `createrawtransaction` | `createrawtransaction inputs outputs ( locktime replaceable )` | `verge-cli createrawtransaction '[{"txid":"<txid>","vout":0}]' '{"<address>":1.0}'` |
| `decoderawtransaction` | `decoderawtransaction "hexstring" ( iswitness )` | `verge-cli decoderawtransaction <txhex>` |
| `decodescript` | `decodescript "hexstring"` | `verge-cli decodescript <scripthex>` |
| `sendrawtransaction` | `sendrawtransaction "hexstring" ( allowhighfees )` | `verge-cli sendrawtransaction <txhex>` |
| `combinerawtransaction` | `combinerawtransaction ["hexstring",...]` | `verge-cli combinerawtransaction '["<txhex1>","<txhex2>"]'` |
| `signrawtransaction` | `signrawtransaction "hexstring" ( prevtxs privkeys sighashtype )` | `verge-cli signrawtransaction <txhex>` |
| `signrawtransactionwithkey` | `signrawtransactionwithkey "hexstring" ["privkey",...] ( prevtxs sighashtype )` | `verge-cli signrawtransactionwithkey <txhex> '["<privkey>"]'` |
| `signrawtransactionwithwallet` | `signrawtransactionwithwallet "hexstring" ( prevtxs sighashtype )` | `verge-cli signrawtransactionwithwallet <txhex>` |
| `testmempoolaccept` | `testmempoolaccept ["rawtx",...] ( allowhighfees )` | `verge-cli testmempoolaccept '["<txhex>"]'` |
| `fundrawtransaction` | `fundrawtransaction "hexstring" ( options iswitness )` | `verge-cli fundrawtransaction <txhex>` |

## Utility

| Command | Usage | Example |
| --- | --- | --- |
| `validateaddress` | `validateaddress "address"` | `verge-cli validateaddress <address>` |
| `createmultisig` | `createmultisig nrequired ["key",...]` | `verge-cli createmultisig 2 '["<pubkey1>","<pubkey2>"]'` |
| `verifymessage` | `verifymessage "address" "signature" "message"` | `verge-cli verifymessage <address> <signature> "hello"` |
| `signmessagewithprivkey` | `signmessagewithprivkey "privkey" "message"` | `verge-cli signmessagewithprivkey <privkey> "hello"` |
| `setalgo` | `setalgo "algo"` | `verge-cli setalgo scrypt` |
| `debuginfo` | `debuginfo` | `verge-cli debuginfo` |
| `getinfo` | `getinfo` | `verge-cli getinfo` |

## Wallet

| Command | Usage | Example |
| --- | --- | --- |
| `abandontransaction` | `abandontransaction "txid"` | `verge-cli abandontransaction <txid>` |
| `abortrescan` | `abortrescan` | `verge-cli abortrescan` |
| `addmultisigaddress` | `addmultisigaddress nrequired ["key",...] ( "label" "address_type" )` | `verge-cli addmultisigaddress 2 '["<pubkey1>","<pubkey2>"]' "vault"` |
| `backupwallet` | `backupwallet "destination"` | `verge-cli backupwallet wallet-backup.dat` |
| `bumpfee` | `bumpfee "txid" ( options )` | `verge-cli bumpfee <txid>` |
| `createmnemonic` | `createmnemonic` | `verge-cli createmnemonic` |
| `getpqhdseed` | `getpqhdseed ( "seed_id" )` | Secret export; use only on a trusted, local console. |
| `setpqhdseed` | `setpqhdseed "mnemonic" ( options )` | `verge-cli -stdin setpqhdseed` |
| `createwallet` | `createwallet "wallet_name"` | `verge-cli createwallet testwallet` |
| `dumpprivkey` | `dumpprivkey "address"` | `verge-cli dumpprivkey <address>` |
| `dumpwallet` | `dumpwallet "filename"` | `verge-cli dumpwallet wallet-dump.txt` |
| `encryptwallet` | `encryptwallet "passphrase"` | `verge-cli encryptwallet "change-me"` |
| `exportstealthaddress` | `exportstealthaddress "label"` | `verge-cli exportstealthaddress "private"` |
| `getaddressinfo` | `getaddressinfo "address"` | `verge-cli getaddressinfo <address>` |
| `getbalance` | `getbalance ( "dummy" minconf include_watchonly )` | `verge-cli getbalance "*" 1 false` |
| `getnewaddress` | `getnewaddress ( "label" "address_type" )` | `verge-cli getnewaddress "receiving"` |
| `getnewstealthaddress` | `getnewstealthaddress ( "label" )` | `verge-cli getnewstealthaddress "private"` |
| `getrawchangeaddress` | `getrawchangeaddress ( "address_type" )` | `verge-cli getrawchangeaddress` |
| `getreceivedbyaddress` | `getreceivedbyaddress "address" ( minconf )` | `verge-cli getreceivedbyaddress <address> 1` |
| `gettransaction` | `gettransaction "txid" ( include_watchonly )` | `verge-cli gettransaction <txid>` |
| `getunconfirmedbalance` | `getunconfirmedbalance` | `verge-cli getunconfirmedbalance` |
| `getwalletinfo` | `getwalletinfo` | `verge-cli getwalletinfo` |
| `importmulti` | `importmulti requests ( options )` | `verge-cli importmulti '[{"scriptPubKey":{"address":"<address>"},"timestamp":"now"}]'` |
| `importmnemonic` | `importmnemonic "mnemonic" ( options )` | `verge-cli -stdin importmnemonic` |
| `importprivkey` | `importprivkey "privkey" ( "label" rescan )` | `verge-cli importprivkey <privkey> "imported" false` |
| `importwallet` | `importwallet "filename"` | `verge-cli importwallet wallet-dump.txt` |
| `importaddress` | `importaddress "address" ( "label" rescan p2sh )` | `verge-cli importaddress <address> "watch" false` |
| `importprunedfunds` | `importprunedfunds "rawtransaction" "txoutproof"` | `verge-cli importprunedfunds <txhex> <proof>` |
| `importpubkey` | `importpubkey "pubkey" ( "label" rescan )` | `verge-cli importpubkey <pubkey> "watch" false` |
| `importstealthaddress` | `importstealthaddress "scan_secret" "spend_secret" ( "label" )` | `verge-cli importstealthaddress <scan_secret> <spend_secret> "private"` |
| `keypoolrefill` | `keypoolrefill ( newsize )` | `verge-cli keypoolrefill 1000` |
| `listaddressgroupings` | `listaddressgroupings` | `verge-cli listaddressgroupings` |
| `listlockunspent` | `listlockunspent` | `verge-cli listlockunspent` |
| `listreceivedbyaddress` | `listreceivedbyaddress ( minconf include_empty include_watchonly address_filter )` | `verge-cli listreceivedbyaddress 1 true false` |
| `listsinceblock` | `listsinceblock ( "blockhash" target_confirmations include_watchonly include_removed )` | `verge-cli listsinceblock <blockhash> 6` |
| `liststealthaddresses` | `liststealthaddresses ( show_secrets )` | `verge-cli liststealthaddresses false` |
| `listtransactions` | `listtransactions ( "dummy" count skip include_watchonly )` | `verge-cli listtransactions "*" 10 0 false` |
| `listunspent` | `listunspent ( minconf maxconf addresses include_unsafe query_options )` | `verge-cli listunspent 1 9999999 '["<address>"]'` |
| `listwallets` | `listwallets` | `verge-cli listwallets` |
| `loadwallet` | `loadwallet "filename"` | `verge-cli loadwallet wallet.dat` |
| `lockunspent` | `lockunspent unlock ( transactions )` | `verge-cli lockunspent false '[{"txid":"<txid>","vout":0}]'` |
| `sendmany` | `sendmany "dummy" {"address":amount,...} ( minconf "comment" subtractfeefrom replaceable conf_target estimate_mode )` | `verge-cli sendmany "" '{"<address>":1.0}'` |
| `sendtoaddress` | `sendtoaddress "address" amount ( "comment" "comment_to" subtractfeefromamount replaceable conf_target estimate_mode )` | `verge-cli sendtoaddress <address> 1.0` |
| `sendtostealthaddress` | `sendtostealthaddress "address" amount ( "narration" "comment" "comment_to" )` | `verge-cli sendtostealthaddress <stealthaddress> 1.0` |
| `settxfee` | `settxfee amount` | `verge-cli settxfee 0.1` |
| `signmessage` | `signmessage "address" "message"` | `verge-cli signmessage <address> "hello"` |
| `walletlock` | `walletlock` | `verge-cli walletlock` |
| `walletpassphrasechange` | `walletpassphrasechange "oldpassphrase" "newpassphrase"` | `verge-cli walletpassphrasechange "old" "new"` |
| `walletpassphrase` | `walletpassphrase "passphrase" timeout` | `verge-cli walletpassphrase "passphrase" 60` |
| `removeprunedfunds` | `removeprunedfunds "txid"` | `verge-cli removeprunedfunds <txid>` |
| `rescanblockchain` | `rescanblockchain ( start_height stop_height )` | `verge-cli rescanblockchain 0 100000` |
| `sethdseed` | `sethdseed ( newkeypool "seed" )` | `verge-cli sethdseed true <wif_privkey>` |
| `submitblock` | `submitblock "hexdata" ( "dummy" )` | `verge-cli submitblock <blockhex>` |
| `generatetoaddress` | `generatetoaddress nblocks "address" ( maxtries )` | `verge-cli generatetoaddress 1 <address>` |
| `generate` | `generate nblocks ( maxtries )` | `verge-cli generate 1` |

### StealthPQ receiving codes

StealthPQ is available with regular PQ payments and bonding, starting at mainnet
block **9,759,120**. The wallet evaluates the next block for transaction creation.
A registration must confirm in an eligible block before its code is available.

Codes are case-sensitive and 108 characters long. Mainnet uses `vergespqmain`,
testnet uses `vergetestspq` and regtest uses `vergespqreg3`. Pass the whole code
to `sendtostealthpqaddress`. Ordinary address checks such as `validateaddress`
do not resolve receiving codes.

| Method | Parameters | Result |
| --- | --- | --- |
| `getnewstealthpqcode` | None | Saves a registration and attempts to broadcast it. Returns `txid`, `fee` in XVG and `status` of `pending` or `unbroadcast`. A saved `unbroadcast` registration is eligible for wallet rebroadcast. |
| `getstealthpqcode` | Registration `txid` | Returns `txid`, `confirmations`, `status`, `backup_required` and, when ready, `code`. |
| `liststealthpqcodes` | None | Returns an array of registration records for the selected wallet. |
| `sendtostealthpqaddress` | `address` (receiving code), `amount` in XVG, then optional `sendtoaddress` arguments | Sends to a fresh PQ destination, includes an announcement and returns the payment txid. |

Use a funded wallet with broadcasting enabled. Unlock encrypted wallets to
register or send. **Make a full wallet backup after each registration.** The
recovery phrase alone cannot restore a StealthPQ profile. `backup_required` stays
`true` until `backupwallet` has saved a backup that includes the registration.

```sh
# Receiver
verge-cli getnewstealthpqcode
verge-cli backupwallet "/absolute/private/path/stealthpq-wallet.dat"
verge-cli getstealthpqcode "REGISTRATION_TXID"

# Sender
verge-cli sendtostealthpqaddress "RECEIVING_CODE" 10
```

Poll `getstealthpqcode` until `ready`. Share only the returned `code`. A `locked`
status means you need to unlock the wallet once after startup. After a reorg,
check the registration again. Reconfirmation at a new height changes the code.

The sender needs the registration block on disk. Unlock an encrypted receiving
wallet once after startup to catch up on payments. It continues scanning through
later locks in the same session. Use `gettransaction` or `listunspent` to inspect receipts.

Check `getwalletinfo.stealthpq_scan_status` before relying on the receiving balance.

| Status | Meaning |
| --- | --- |
| `no_profiles` | This wallet has no StealthPQ receiving profiles. |
| `unlock_required` | Unlock once after startup to begin scanning. |
| `incomplete` | Some payments may be missing. Check wallet storage, cryptographic support and block availability. Retry the unlock or rescan from before the first missed payment. |
| `current` | StealthPQ has no pending catch-up or recorded scan failures. Check node synchronization and transaction confirmations separately. |

`walletpassphrase` normally returns `null`. If unlocking succeeds but catch-up
fails, it returns an object with a `warning` field. The wallet remains unlocked
for the requested timeout. `backupwallet` refuses to copy a wallet that still
needs StealthPQ encryption cleanup. Unlock again to retry cleanup, then make a
new backup. The [StealthPQ guide](doc/pq-stealth-addresses.md) covers recovery,
privacy and key security.

For ordinary PQ invoice addresses issued by `getnewpqrequestaddress` or retrieved
by `getpqrequestaddress`, use `sendtoaddress`.

### One-time PQ payment requests

The selected wallet can issue a fresh single-key PQ address for each payment
request once PQ rules are active. Share each request privately with its payer.
The receiving address, amount and transaction history are visible on-chain in
the standard PQ format. Recipients can share the address, payment link or QR
code, and payers can use the regular **Send** tab or wallet RPCs.

| Method | Parameters | Result |
| --- | --- | --- |
| `getnewpqrequestaddress` | `( "label" "request_id" )` | Issues a new address. A retry with the same ID returns the original address. Omitting the ID issues a fresh address on each call. |
| `getpqrequestaddress` | `"request_id"` | Looks up the address issued by this wallet for the given ID. An unknown ID returns an error. |
| `sendtoaddress` | `"address" amount` followed by the optional `sendtoaddress` parameters | Sends XVG to a single-key PQ address and returns the transaction ID. |

```sh
verge-cli -named getnewpqrequestaddress label="Invoice 7342" request_id=inv-7342
verge-cli getpqrequestaddress inv-7342
verge-cli sendtoaddress ADDRESS 10
```

Use a private, opaque request ID of 1 to 128 ASCII letters, digits or the
characters `_.:-`. IDs are local to the wallet. Unlock an encrypted wallet to
issue a new address. Lookup and retries for existing IDs work while it is
locked. Keep a current full wallet backup to preserve keys and assignments.
When recovering an older backup, reconcile past issuance records before
creating new requests, since unpaid assignments cannot be recovered from the
chain. Issue requests from a single current copy of the wallet.

### Mnemonic Recovery

`createmnemonic` generates a new **24-word English BIP39** phrase (256 bits of
entropy). Its result contains `mnemonic`, `word_count`, `pq_profile` and a
backup warning. It does not modify the wallet, import keys or move funds.
Keep the returned phrase private and back it up offline.

`importmnemonic` restores an explicit address range from an **18- or 24-word
English BIP39** phrase into the selected wallet, alongside its existing keys.
This supports vergexvr's 18-word recovery phrases (192 bits of entropy). No
additional seed passphrase is used or requested. The wallet's encryption/unlock
password is separate and does not change derived addresses. Other word counts,
non-English word lists and invalid checksums are rejected.

| Option | Default | Meaning |
| --- | --- | --- |
| `account` | `0` | Account index, from `0` to `2147483647`. |
| `range` | `[0,19]` | Inclusive child indices; at most 1000 indices per call. |
| `branch` | `"both"` | `"receive"` (0), `"change"` (1), or `"both"`. |
| `type` | `"both"` | `"legacy"`, `"pq"`, or `"both"`. |
| `rescan` | `true` | Scan locally stored blocks for imported keys; unavailable in pruned mode. |

PQ derivation uses `verge-pq-hd-v1`, including its network/genesis binding.
Legacy derivation uses `m/44'/77'/account'/branch/index` on mainnet and coin type
`1` on testnet/regtest. Existing labels are preserved; new labels include the key
family and derivation path. Repeating an import does not replace existing keys.
PQ imports require PQ rules to be active for the next block; before that,
`{"type":"legacy"}` can restore only the legacy keys.

The result reports `pq_profile`, `network`, `account`, `imported`,
`already_owned`, `rescan_completed`, a backup warning, and `addresses` containing
`address`, `type`, numeric `branch`, `index`, `path` and `already_owned`.
Private keys and seeds are not returned. Keys are durably saved in the existing
wallet format and encrypted when the wallet is encrypted. Unlock it first.
If a rescan fails after keys were imported, the error explicitly says so;
finish a rescan before relying on the balance. No chain reindex is needed.

Use local authenticated RPC. To avoid placing the phrase in command-line
arguments or shell history, run `verge-cli -stdin importmnemonic`, provide the
phrase on one line and an optional JSON options object on the next, then end
input. For example, the options line can be
`{"account":0,"range":[0,99],"branch":"both","type":"both","rescan":true}`.
Qt's debug console accepts the same RPCs and redacts `importmnemonic` arguments
from its command history. Do not share its secret output, screenshots or logs.

`importmnemonic` imports only the requested keys. It does not select a seed for
future payments. New wallets automatically store a separate 24-word seed for
PQ receiving (branch 0) and change/internal keys (branch 1). Address issuance
still follows network activation rules. Older wallets keep their existing keys.

To recover automatic derivation, use `verge-cli -stdin setpqhdseed` with the
phrase on one line and optional JSON on the next. Options are `account`
(default 0), `rescan` (default true), and `backup_confirmed` (default false;
set true only after securely backing up that exact phrase). This RPC keeps
previous seeds and keys. Reselecting a seed does not rewind its counters.
`getwalletinfo.pq_hd` reports nonsecret status; `getaddressinfo.pq_hd` identifies
the seed, branch and index of derived keys. `getpqhdseed` exports the active
phrase, or a previous one by ID; encrypted wallets must be unlocked.

A rescan finds used addresses within the configured keypool lookahead.
Large unused gaps, unconfirmed payments, and previously issued but unpaid addresses
cannot reliably be discovered from chain history. Preserve allocation indices and
customer mappings separately, and use explicit import ranges for larger gaps.
Never issue addresses concurrently from two copies of the same seed and account.
Keep full wallet backups for independent PQ keys, legacy keys, staking credentials,
SMSG keys, policies and metadata. A wallet using this feature requires wallet
format 27010001; the original v27.1.0 binary cannot reopen it. Back up before
upgrading. No chain reindex is required.

## Proof Of Stake

Staking is disabled per wallet until explicitly enabled. Encrypted wallets pause
production while locked without changing their saved preference. Enabling
staking automatically creates an on-chain bond from mature funds above the
saved reserve; unbonding remains an explicit transaction.

| Command | Usage | Example |
| --- | --- | --- |
| `setstaking` | `setstaking enabled ( reserve )` | `verge-cli setstaking true 10000` |
| `getstakinginfo` | `getstakinginfo` | `verge-cli getstakinginfo` |
| `getposinfo` | `getposinfo` | `verge-cli getposinfo` |
| `getposnetworkstats` | `getposnetworkstats` | `verge-cli getposnetworkstats` |
| `getposutxostats` | `getposutxostats` | `verge-cli getposutxostats` |
| `getposbonds` | `getposbonds ( count cursor )` | `verge-cli getposbonds 100` |
| `getpospoolinfo` | `getpospoolinfo` | `verge-cli getpospoolinfo` |
| `getbondinfo` | `getbondinfo "txid" vout` | `verge-cli getbondinfo <txid> 0` |
| `listbonds` | `listbonds` | `verge-cli listbonds` |
| `listunbondings` | `listunbondings` | `verge-cli listunbondings` |
| `createbond` | `createbond amount ( "reward_address" "withdrawal_address" )` | `verge-cli createbond 1000` |
| `unbond` | `unbond "txid" vout` | `verge-cli unbond <txid> 0` |
| `generatestake` | `generatestake` | `verge-cli generatestake` |

A bond's signing key is separate from the recovery phrase. After restoring a phrase, or a
backup made before bonding, the wallet can still own its bonds but cannot stake them.
`getstakinginfo` reports `status: "missing_signing_key"` when it cannot sign for any of its
bonds, and `bonds_missing_signing_key` counts the affected ones; `listbonds` shows
`signing_key_available: false`. To recover, keep the original wallet offline and either
restore a wallet backup made after bonding, or unbond and bond again. Unbonding requires the
bond's withdrawal key and remains subject to the normal withdrawal lock and unbonding delay.

`listunbondings` includes `status` (`unbond_pending`, `unbonding`, or `unlocked`),
actual confirmations, `blocks_until_unlock`, and the effective `unlock_height`.
For pending requests, `unlock_height_estimated` is true and the full lock has
not started. `encoded_unlock_height` is the value signed into the transaction;
delayed confirmation moves the effective unlock later to preserve the complete
20,160-block withdrawal lock. `listbonds` marks bonds with an outstanding wallet
spend as `unbond_pending`; they remain active on-chain until that spend confirms.

`getposinfo` is the primary operator view. It reports activation and sync state,
tip age and local timing, slot and epoch progress, missed-slot and occupancy
metrics, tracked and eligible stake, largest-bond concentration, current
snapshot vote participation, checkpoint and finality lag, trusted-checkpoint
configuration, and aggregate plus per-peer synchronization diagnostics.
Individual peer entries omit network addresses but include direction, protocol,
subversion, services, starting and synchronized heights, clock offset, latency,
activity times, blocks in flight, and misbehavior score.

### Public Network Statistics

`getposnetworkstats` is a wallet-independent collector view. It works without a
loaded wallet and returns no wallet ownership, private keys, or peer records.
It does not change consensus, require a new index, or require reindexing.

| Object | Fields And Meaning |
| --- | --- |
| Identity | `schema_version`, `network`, `height`, `bestblockhash`, `previousblockhash` (except genesis), `state_block_hash`, and `block_time` identify one consistent chain sample. `observed_time` is local time; `adjusted_time` and `local_time_offset` report the clock used for slot health. |
| Activation | `active` describes the tip; `next_block_proof`, `bond_rules_active`, and `pq_spending_active` describe the next block. |
| `rules` | Activation heights, minimum bond, maturity, withdrawal delay, slot/epoch lengths, snapshot delay, next-block byte/weight limits, and PoS vote/evidence limits. |
| `bonds` | Each lifecycle group contains `count` and `amount` in XVG. The disjoint groups below sum to `total`. Only confirmed, unspent active bonds are counted. |
| `activation_readiness` | Present only while activation is scheduled, bonding is open and the next block is still PoW. `last_bond_height` is the last height at which a new bond can mature by activation, `blocks_remaining` counts down to it, `projected_stake` is the count and XVG amount of confirmed, still active bonds that will be mature in time, and `low_stake` compares that amount with `-poslowstakewarning`. |
| `eligible_snapshot` | Snapshot source epoch/height/root, bond count, XVG amount, and largest-bond/largest-ten concentration. This is the snapshot associated with the tip's eligibility epoch, not a prediction of a future wall-clock snapshot. |
| `voting` | Latest stored support for the newest checkpoint, separated by justified source checkpoint. Each link has a bond count, XVG amount, participation percentage, and `quorum_reached`. `required_amount` is the exact rounded-up two-thirds snapshot quorum. |
| `finality` | Latest checkpoint, latest justified checkpoint, finalized checkpoint, its block time, and `unfinalized_blocks`. `wallclock_lag_epochs`, when available, continues advancing without new blocks. |
| `production` | Tip epoch/slot/block count, wall-clock epoch/slot, slot lag, current epoch block count, completed slots, missed slots, and occupancy. |

Bond lifecycle groups, evaluated in order:

- `immature`: creation height plus maturity exceeds the current height.
- `awaiting_activation`: mature, but the next block is still PoW.
- `eligibility_locked`: mature, post-activation bonds subject to an eligibility lock.
- `awaiting_snapshot`: mature, unlocked bonds absent from the reporting snapshot.
- `eligible`: remaining mature, unlocked bonds present in that snapshot.

Snapshot membership/value and the current unspent-bond categories are separate
measurements. In particular, a delayed snapshot can still contain a bond that
has since been unbonded. Do not subtract snapshot count from total bond count
to calculate pending bonds. Concentration describes individual bond outpoints,
not independent people or operators.

`voting` excludes votes for older target checkpoints and uses the target's own
snapshot denominator. Support for different source/target links is never added
together to claim a quorum. `best_link_amount` and
`best_link_participation_percent` describe the strongest individual link;
`target_justified` describes actual consensus state. Stored votes are not proof
that their owners remain online. The older `getposinfo` field
`eligible_snapshot.vote_participation_percent` is a broader latest-vote metric,
not this checkpoint-specific metric and not an online-stake percentage.

`production.missed_slots` counts only completed slots in the wall-clock epoch;
the current, still-open slot is excluded. `occupied_percent` uses those same
completed slots and is null when none have completed. If the local clock is
behind the tip, `clock_behind_tip` is true and current-epoch occupancy is omitted.
Before the first PoS block, production timing is unavailable. The legacy
`getposinfo.current_epoch_*` fields remain tip-anchored.

Chain-derived aggregates are cached for one tip; time, sync status, tip age,
and wall-clock slot health are refreshed on every request. The cache is bounded
and rebuilt after a tip change or reorganization. The first call at a new tip
walks current bonds/snapshot/votes, not historical blocks or the UTXO database.

`bonds.mempool_included` is false. Unconfirmed bonds are node-local observations
reported separately by `getmempoolinfo.staking`. With the optional UTXO index
disabled or unavailable, `bonds.unbonding_totals_available` is false. When it is
ready, that flag becomes true and `unbonding_locked`/`unbonding_unlocked` are
added. These withdrawal totals are separate from the active-bond categories;
they do not contribute to `bonds.total`. `utxo_index` contains index status and,
when available, the balances also returned by `getposutxostats`. Do not
substitute wallet-specific `listbonds` or `listunbondings` for network totals.

### Optional Persistent UTXO Aggregates

Enable the collector index in the daemon's configuration and restart:

```ini
posutxoindex=1
```

It is disabled by default. Ordinary nodes do not create an index database,
scan the UTXO set, or maintain its per-block aggregates. Enabled nodes store
only current totals and one bucket per distinct effective withdrawal height
under the network data directory's `indexes/posutxo`. Individual UTXOs,
addresses, transactions, and complete historical chart data are not duplicated.

First enablement scans existing chainstate before network startup. Its cost
depends on UTXO count and storage speed; a large mainnet database can take a
substantial time. A matching checkpoint is reused on clean restart, avoiding
that scan. Missing, stale, incompatible, or invalid checkpoints are rebuilt
from current chainstate without requiring block-history reindexing, `txindex`,
or downloading blocks again. Pruned nodes are supported.

While running, only changed coins update in-memory totals and withdrawal
buckets. Changed buckets plus a tagged totals record are committed atomically
when their block hash matches durable chainstate. No full index rewrite occurs
for each block. An unclean shutdown can require another scan if the two
checkpoints differ. Index failures make statistics unavailable; they do not
reject blocks, change fork choice, or prevent wallet operation.

The index has a separate 2 MiB database cache. Aggregate heap use scales with
distinct heights of unspent withdrawals, not total wallet transaction history.
The default cap is 100,000 buckets; `posutxoindexmaxbuckets` can select 1 through
1,000,000. Exceeding the cap disables index reporting until a restart with a
suitable limit. The RPC reports bucket count/limit and estimated aggregate heap
usage. Disk use includes normal LevelDB logs and compaction overhead; it is not
a fixed size. Removing or disabling this derived index does not affect coins.

`getposutxostats` returns `enabled`, `available`, `status`, the current and
persisted block hashes, and whether startup reused a matching checkpoint
(`loaded_checkpoint`). Ready results contain `height` and disjoint `balances`,
each with `count` and XVG `amount`: `legacy_other`, `pq_payments`, `bonds`,
`unbonding_locked`, `unbonding_unlocked`, and their `total`. PQ payments are
native single-key or multisig payment outputs. Bonds/withdrawals respect the
rules applicable at creation; unsupported or inactive formats remain
`legacy_other`. Unbond outputs become unlocked at their effective unlock
height, not merely at the height encoded by the sender.

These are confirmed UTXO balances, not necessarily spendable balances:
coinbase maturity, script restrictions and key ownership are not inferred for
payment/other outputs. Mempool transactions are excluded. When disabled or
unavailable the RPC does not return zero-filled balances that could be mistaken
for real measurements.

### Bond Inventory And Local Health

`getposbonds` returns active public bond records without consulting a wallet.
Pages are ordered by transaction outpoint; `count` defaults to 100 and is capped
at 1,000. Return `next_cursor` unchanged as the second argument for the next
page. A null cursor ends the inventory. Every page includes `height`,
`bestblockhash`, and total active bond count. A tip-bound cursor is rejected if
the chain changes, so clients must restart rather than combine inconsistent
pages. No per-client full validator-set copies or historical snapshots are
retained. For large continuously changing inventories, collectors should
maintain their own reorg-aware index from block updates.

`getmempoolinfo.staking` reports local pending bond/unbond transaction counts,
output counts, gross XVG amounts, oldest admission time/age, and a process-local
update sequence. Admission/removal/confirmation/replacement/eviction maintain
the counters; polling does not rescan the mempool. Timestamp bookkeeping is
included in mempool memory accounting. Amounts can double-count coins reused
through dependent transactions: this is pending gross output activity, not net
future bonded stake. An amount beyond the signed 64-bit reporting range is null
with `amount_overflow: true`; removals can restore a reportable value. Empty
categories have null oldest timestamps, not a fictitious age since 1970.

`getpospoolinfo` returns node-local vote, vote-evidence, block-evidence and
authorization-pool counts and limits. Vote/evidence byte counts and utilization
refer to serialized payloads, not resident memory. Each pool is sampled under
its own lock. These observations are not a globally synchronized queue and are
not network-wide online-stake or participation measurements.

`getposnetworkstats.monitoring` provides process start/counter-reset times,
disconnected-block count, observed branch-replacement count, replacements during
initial sync, maximum replacement depth and the last replacement's old/new/fork
hashes. Counters are local and reset with process/chainstate initialization.
Raw disconnections include manual invalidation and rollback; replacement events
require an observed switch to a different branch. The current `getchaintips`
inventory is not a historical replacement rate.

`health` reports `scope: "local_observer"`, status (`ok`, `syncing`, `warning`),
and reason-coded flags including `initial_sync`, `stale_tip`, `missing_snapshot`,
`empty_snapshot`, `no_projected_stake`, `low_projected_stake`, `clock_behind_tip`, `finality_delayed`, `low_checkpoint_participation`, and
`utxo_index_unavailable`. An available stake snapshot with no bonds triggers
`empty_snapshot` as soon as the snapshot is taken, including before activation.
On mainnet that is after the last useful bonding height, so `no_projected_stake`
warns earlier: from the opening of bonding, while no active confirmed bond will be
mature at activation. It also appears if every bond in the snapshot is unbonded
before activation, because later snapshots would then be empty. `low_projected_stake` reports a non-zero total
below the optional `-poslowstakewarning=<amt>`, which is disabled by default.
If the next block requires PoS and the snapshot is unavailable, the flag is
`missing_snapshot`. A tip older than six slot intervals triggers `stale_tip`
starting with the last PoW block, so a delayed first PoS block is visible.
Other thresholds include finality lag above three epochs and a half-epoch
grace period before reporting low current-checkpoint support. Initial sync
suppresses normal chain-health alarms. These monitoring thresholds are not
consensus rules or proof that every observer sees the same network condition.

### Block And Transaction Collector Fields

Verbose `getblock` (verbosity 1 or 2) adds these fields for both PoW and PoS:

- `size_breakdown`: `header_bytes`, `transaction_count_bytes`,
  `transaction_bytes`, `block_signature_bytes`, and `pos_extension_bytes`.
  These sum exactly to `size`; vector byte sizes include their length prefixes.
- `capacity`: `max_block_bytes`, `max_block_weight`, and weight `used_percent`
  for that block's proof type. Historical PoW limits remain unchanged.
- `output_stats`: `bonds_created`, `unbond_outputs_created`, and
  `pq_payment_outputs`, each with `count` and XVG `amount`. Bond/unbond counts
  respect bond-rule activation. PQ payments count native single-key and
  multisig payment outputs, not bond or unbond scripts. These are gross output
  totals, including change and reward outputs, not distinct payments, net
  transfers, unspent balances, or transaction fees. In the exceptional case
  that gross output turnover exceeds the signed 64-bit amount range, `amount`
  is null and `amount_overflow` is true; counts remain available.

For PoS blocks only, `pos` adds extension version, epoch, slot within epoch,
global slot, proposer bond outpoint, snapshot epoch/root, epoch seed, extension
commitment, eligibility/authentication schemes, vote/evidence counts, and
serialized stake-proof, authorization, vote-vector, evidence-vector and total
extension byte sizes. `extension_bytes` includes the one-byte extension version.
Side-branch epochs use that block's own final-PoW ancestor, not the active
chain's ancestor. Epoch `-1` denotes the initial snapshot/final-PoW sentinel.
Use `proof` to select PoW versus PoS metrics. Legacy algorithm/difficulty fields
remain for compatibility and are not measures of PoS security.

Transaction `scriptPubKey.pos`, when the script has a valid bond/unbond format,
is available through `getblock` verbosity 2, verbose `getrawtransaction`, and
`decoderawtransaction`. The existing script `type`, hex, and address fields
are preserved. The added object contains:

- Bonds: `type: "bond"`, credential `version`, `signing_public_key`,
  `reward_address`, `withdrawal_address`, and hybrid `pq_signing_key_id`.
- Unbond outputs: `type: "unbond"`, credential `version`,
  `encoded_unlock_height`, and `withdrawal_address`.

These script fields decode format, not activation, ownership, current
eligibility, or spendability. For a confirmed unbond output, the effective
unlock height is the larger of `encoded_unlock_height` and confirmation height
plus `rules.unbonding_blocks`. Pending outputs do not yet have a fixed effective
unlock height. Spend tracking uses the existing transaction input outpoints.
Historical transaction lookup can supply a block hash without enabling
`-txindex`; pruned block bodies are still unavailable.

Collectors should persist samples and canonical block hashes, replace the
unfinalized suffix after a reorganization, and distinguish finalized from
merely confirmed history. These RPCs do not provide an unlimited historical
time-series database. Keep daemon RPC private and serve a cached, restricted
read-only API to website visitors.

## Label Wallet Commands

| Command | Usage | Example |
| --- | --- | --- |
| `getaddressesbylabel` | `getaddressesbylabel "label"` | `verge-cli getaddressesbylabel "receiving"` |
| `getreceivedbylabel` | `getreceivedbylabel "label" ( minconf )` | `verge-cli getreceivedbylabel "receiving" 1` |
| `listlabels` | `listlabels ( "purpose" )` | `verge-cli listlabels` |
| `listreceivedbylabel` | `listreceivedbylabel ( minconf include_empty include_watchonly )` | `verge-cli listreceivedbylabel 1 true false` |
| `setlabel` | `setlabel "address" "label"` | `verge-cli setlabel <address> "receiving"` |

## Secure Messaging

| Command | Usage | Example |
| --- | --- | --- |
| `smsgenable` | `smsgenable ( "walletname" )` | `verge-cli smsgenable` |
| `smsgdisable` | `smsgdisable` | `verge-cli smsgdisable` |
| `smsgoptions` | `smsgoptions ( list with_description \| set "optname" "value" )` | `verge-cli smsgoptions list true` |
| `smsglocalkeys` | `smsglocalkeys ( whitelist\|all\|wallet\|recv +/- "address"\|anon +/- "address" )` | `verge-cli smsglocalkeys all` |
| `smsgscanchain` | `smsgscanchain` | `verge-cli smsgscanchain` |
| `smsgscanbuckets` | `smsgscanbuckets` | `verge-cli smsgscanbuckets` |
| `smsginfo` | `smsginfo` | `verge-cli smsginfo` |
| `flushsmgsdb` | `flushsmgsdb` | `verge-cli flushsmgsdb` |
| `smsgaddaddress` | `smsgaddaddress "address" "pubkey"` | `verge-cli smsgaddaddress <address> <publickey>` |
| `smsgaddlocaladdress` | `smsgaddlocaladdress "address"` | `verge-cli smsgaddlocaladdress <address>` |
| `smsgimportprivkey` | `smsgimportprivkey "privkey" ( "label" )` | `verge-cli smsgimportprivkey <privkey> "chat"` |
| `smsggetpubkey` | `smsggetpubkey "address"` | `verge-cli smsggetpubkey <address>` |
| `smsgsend` | `smsgsend "address_from" "address_to|shared_chatkey" "message" ( paid_msg days_retention testfee fromfile decodehex )` | `verge-cli smsgsend <fromaddress> "<toaddress>-<publickey>" "hello" true 31` |
| `smsginbox` | `smsginbox ( "all|unread|clear" "filter" )` | `verge-cli smsginbox unread` |
| `smsgoutbox` | `smsgoutbox ( "all|clear" "filter" )` | `verge-cli smsgoutbox all` |
| `smsgbuckets` | `smsgbuckets ( stats\|dump )` | `verge-cli smsgbuckets stats` |
| `smsgview` | `smsgview` | `verge-cli smsgview` |
| `smsg` | `smsg "msgid" ( options )` | `verge-cli smsg <msgid>` |
| `smsgpurge` | `smsgpurge "msgid"` | `verge-cli smsgpurge <msgid>` |

## Hidden And Compatibility Commands

| Command | Usage | Example |
| --- | --- | --- |
| `invalidateblock` | `invalidateblock "blockhash"` | `verge-cli invalidateblock <blockhash>` |
| `reconsiderblock` | `reconsiderblock "blockhash"` | `verge-cli reconsiderblock <blockhash>` |
| `waitfornewblock` | `waitfornewblock ( timeout )` | `verge-cli waitfornewblock 60` |
| `waitforblock` | `waitforblock "blockhash" ( timeout )` | `verge-cli waitforblock <blockhash> 60` |
| `waitforblockheight` | `waitforblockheight height ( timeout )` | `verge-cli waitforblockheight 100000 60` |
| `syncwithvalidationinterfacequeue` | `syncwithvalidationinterfacequeue` | `verge-cli syncwithvalidationinterfacequeue` |
| `estimatefee` | `estimatefee nblocks` | `verge-cli estimatefee 6` |
| `estimaterawfee` | `estimaterawfee conf_target ( threshold )` | `verge-cli estimaterawfee 6` |
| `setmocktime` | `setmocktime timestamp` | `verge-cli setmocktime 0` |
| `echo` | `echo ( arg0 arg1 ... arg9 )` | `verge-cli echo hello` |
| `echojson` | `echojson ( arg0 arg1 ... arg9 )` | `verge-cli echojson '{"ok":true}'` |
| `resendwallettransactions` | `resendwallettransactions` | `verge-cli resendwallettransactions` |

## Deprecated Commands

These commands are registered for compatibility, but should not be used for new integrations.

| Command | Usage | Example |
| --- | --- | --- |
| `sendfrom` | `sendfrom "fromaccount" "toaddress" amount ( minconf "comment" "comment_to" )` | `verge-cli sendfrom "" <address> 1.0` |
| `smsgsendanon` | `smsgsendanon "address_to|shared_chatkey" "message" ( days_retention )` | `verge-cli smsgsendanon "<toaddress>-<publickey>" "hello" 31` |
| `addwitnessaddress` | `addwitnessaddress "address" ( p2sh )` | `verge-cli addwitnessaddress <address>` |
| `getaccountaddress` | `getaccountaddress "account"` | `verge-cli getaccountaddress ""` |
| `getaccount` | `getaccount "address"` | `verge-cli getaccount <address>` |
| `getaddressesbyaccount` | `getaddressesbyaccount "account"` | `verge-cli getaddressesbyaccount ""` |
| `getreceivedbyaccount` | `getreceivedbyaccount "account" ( minconf )` | `verge-cli getreceivedbyaccount "" 1` |
| `listaccounts` | `listaccounts ( minconf include_watchonly )` | `verge-cli listaccounts 1 false` |
| `listreceivedbyaccount` | `listreceivedbyaccount ( minconf include_empty include_watchonly )` | `verge-cli listreceivedbyaccount 1 true false` |
| `setaccount` | `setaccount "address" "account"` | `verge-cli setaccount <address> ""` |
| `move` | `move "fromaccount" "toaccount" amount ( minconf "comment" )` | `verge-cli move "" "savings" 1.0` |
