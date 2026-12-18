# Independent PQ address pool

Use this tool when an application needs a fresh Verge PQ receiving address per
invoice and the spending wallet is on a separate host. The signing host derives
native single-key ML-DSA-44 addresses through Verge Core's `verge-pq-hd-v1`
receiving branch. The issuer loads public addresses into SQLite and allocates
one per request ID. The issuer can serve requests while the signing wallet is
offline. Ordinary Verge wallets can pay these addresses once PQ payments are
active on that network. The tool works with existing node and transaction
formats. [PQ wallet and recovery RPCs](../../RPC.md#mnemonic-recovery)

Keep the public inventory and the mapping from request ID to address private.
Anyone who obtains the inventory can link those outputs to the pool. Amounts and
transaction history remain public. Give each payer only their assigned address.

To issue a request from the spending wallet directly, use the
[one-time PQ payment RPCs](../../RPC.md#one-time-pq-payment-requests).
To share one code that gives each payment a fresh PQ destination, see
[StealthPQ receiving codes](../../doc/pq-stealth-addresses.md).

## Set up and provision

Run the tool with Python 3.8 or newer. On the signing host, use matching
`verged` and `verge-cli` builds that include the `createmnemonic` and
`importmnemonic` RPC changes. The v27.1.0 release binaries predate those changes.
Use a single authoritative issuer database
on a local filesystem with SQLite locking and durable writes. Multiple workers
on that host can call the CLI concurrently against the same database. Use a
directory restricted to the issuer account. The filesystem used for manifests
and snapshots must support hard links so a completed file can be published
atomically without replacing an existing file.

1. On the issuer, initialize the database and record the returned `issuer_id`.
   Use `main` for mainnet, `test` for testnet, or `regtest` for an isolated test.

   ```sh
   python pq_address_pool.py init --db /srv/xvg/issuer.sqlite --network main
   ```

2. On the signing host, create a dedicated encrypted Verge Core wallet. Run
   `verge-cli createmnemonic` on a trusted local console to generate a separate
   recovery phrase for this pool, and save it offline. Reserve this phrase and
   account exclusively for the pool. Keep a full encrypted wallet backup too,
   as wallet change and other keys may use a different seed. Unlock the wallet
   locally for provisioning. The signing host needs a synced local Verge
   Core node with PQ rules active. The CLI uses loopback RPC and the node's
   local authentication configuration.

3. Generate the initial manifest and back it up separately **before loading it
   on the issuer**. Transfer the original manifest over an authenticated,
   confidential channel. The issuer checks address formats and pool identity.
   Its trust in who generated those addresses comes from this transfer.

   ```sh
   python pq_address_pool.py provision --network main --datadir /srv/verge \
     --wallet pool-signer --issuer-id YOUR_ISSUER_ID --first-index 0 --count 1000 \
     --output addresses-0000.json
   ```

   The tool prompts for the phrase without echo and passes it to the local
   `verge-cli` over standard input. For controlled automation, `--phrase-stdin`
   accepts one line from a private input stream. Keep the phrase out of CLI
   arguments, shell history and logs. Lock the signing wallet again when done.

4. Load the manifest on the issuer. Continuing batches must use the same phrase,
   account and issuer ID, and start at the `next_index` in `status`. A batch can
   contain up to 1,000 addresses. Archive each batch before loading it, including
   its full range of issued and unused addresses.

   ```sh
   python pq_address_pool.py load --db /srv/xvg/issuer.sqlite addresses-0000.json
   python pq_address_pool.py status --db /srv/xvg/issuer.sqlite
   ```

## Issue and track payments

Give each invoice a stable opaque ID. Persist that ID in your application before
requesting an address. Return the address to the payer only after a successful
exit from `issue`. Save the returned address with the invoice in the
application's own durable records.

```sh
python pq_address_pool.py issue --db /srv/xvg/issuer.sqlite invoice-7342
python pq_address_pool.py lookup --db /srv/xvg/issuer.sqlite invoice-7342
```

The JSON response includes `network`, `request_id`, `address` and `index`.
Issuance commits before the address is printed. Retrying the same ID against the
live database returns the same assignment, even after a restart or when the
pool is exhausted. Use a new ID for a new payment request. Leave addresses
assigned after canceled or expired invoices in case a payer sends late. The
tool allocates addresses. Use your existing node integration to match
transaction outputs and check their confirmation and finality status before
crediting deposits.

## Recover funds and handle issuer loss

- Keep the dedicated recovery phrase offline. Keep separate backups of every
  manifest and the signer's complete encrypted wallet.
- Use `backup` to create a consistent issuer snapshot while issuance continues.
  A snapshot supports `lookup` and `status` but is permanently sealed against
  further issuance through this tool. Retain application invoice records because
  payments or assignments made after a snapshot may be missing from it.

  ```sh
  python pq_address_pool.py backup --db /srv/xvg/issuer.sqlite \
    --output /srv/xvg-backup/issuer-snapshot.sqlite
  ```

- If the authoritative live database is lost or rolled back, stop issuing from
  that inventory. Initialize a fresh issuer and generate a **new dedicated
  phrase** for its addresses. Retain old invoices, watch their addresses for
  late payments and return their original addresses on retries. Use the archived
  manifests for wallet recovery. Reusing a stale database can hand out an
  address that a payer already received.
- On a trusted synced node, create or load an encrypted recovery wallet, unlock
  it locally, and supply all manifests starting at index 0. The tool checks
  that the phrase regenerates the archived addresses, imports those keys and
  performs one rescan. Use an archival node for the default scan from genesis.
  If you know a block height at or before the earliest possible payment, pass
  it with `--start-height` to shorten the scan.

  ```sh
  python pq_address_pool.py recover --network main --datadir /srv/verge \
    --wallet pool-recovered addresses-0000.json addresses-1000.json
  ```

## Functional tests

```sh
python test/functional/test_runner.py wallet_stealthpq.py
```

Run from the repository root with the wallet-enabled test binaries built. The
PQ Wallet CI job runs the same test. It covers encrypted provisioning, concurrent
issuance, retries, exhaustion, refill, sealed snapshots, and interrupted writes.
It also recovers two payments across a 1,002-address range, checks that the payer
cannot sign the recovery spend, and verifies the funding and spend on a walletless
peer through a block disconnection and revalidation.

The extended suite runs the child-key test
when a compatible OpenSSL executable is available. Set `STEALTHPQ_OPENSSL` to
its path to use an executable outside your search path.
