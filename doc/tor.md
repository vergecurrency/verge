# Tor Networking In vergeQX

vergeQX includes Tor inside both `verged` and `verge-qt`. A separate Tor
installation or Tor Browser is not required for the default peer-to-peer (P2P)
connection. This repository pins the Tor submodule to **0.4.9.18** on the
`release-0.4.9` branch. Check a binary's Tor startup log for the version it
actually includes; installing system Tor does not upgrade the embedded copy.

Tor handles network transport. PQPoS consensus, PQ payment addresses, and PQ
secure messaging have separate cryptographic rules. Using Tor does not make
transactions invisible on-chain or make Tor itself post-quantum secure.

## Quick Start And Network Modes

These are alternative mainnet invocations:

```sh
# Default: embedded Tor and onion peer selection.
./verged

# Mixed networking: embedded Tor for onions, direct IPv4/IPv6 peers too.
./verged --dynamic-network

# Direct networking: do not start embedded Tor.
./verged --without-tor
```

The Qt wallet accepts the same flags. On Windows, use `verged.exe` or
`verge-qt.exe`. Add `-testnet` or `-regtest` to select another network; for
example, `./verged -testnet --dynamic-network`. Single- and double-dash option
spellings are accepted. In `VERGE.conf`, omit dashes and use `option=value`.

| Mode | Configuration | P2P behavior without other overrides |
| --- | --- | --- |
| Default onion networking | Omit both mode flags | Embedded Tor runs; automatic peer selection is restricted to onions. |
| Dynamic networking | `dynamic-network=1` | Embedded Tor runs for onions; IPv4/IPv6 peers and clearnet seeds are also enabled, normally using direct connections. |
| Direct networking | `without-tor=1` | Embedded Tor is not started; onions are disabled unless an external proxy is configured. This option currently emits a deprecation warning. |

**Dynamic networking is not onion-only privacy.** Direct peers can see your
IP address. An explicit `proxy` can change how clearnet peers are reached.
Conversely, `without-tor` disables the embedded instance, not an externally
managed Tor process or proxy you explicitly configure.

Choose one mode; do not combine `without-tor` and `dynamic-network`. To restore
the default, **remove** `without-tor` rather than setting it to `0`: some startup
decisions check whether the option is present, not just its boolean value.
Restart after changing networking options.

### Reuse An Already-Running Tor Proxy

`--without-tor` means **do not launch embedded Tor**, not **forbid Tor**. If
your own Tor instance is already running with a SOCKS5 listener, pass that
listener explicitly:

```sh
./verged --without-tor --proxy=127.0.0.1:9050
```

Replace `9050` with your external instance's actual SOCKS port, and let that
instance bootstrap before expecting peer connections. This routes outgoing
IPv4, IPv6, onion connections, and P2P hostname lookups through the supplied
proxy instead of starting another Tor instance. Add `--onlynet=onion` if you
want to restrict outgoing destinations to onion peers as well.

This outbound setup does not need Tor control access. Verge does not start or
manage the external process or automatically configure an incoming onion
service with this command. For inbound connections, use the
[external Tor service configuration](#using-an-external-tor-instance) below.

### What Embedded Tor Starts

Without routing overrides, startup:

- Starts a local SOCKS5 proxy and an authenticated Tor control port.
- Selects onion peers for automatic connections and routes P2P hostname lookups
  through the proxy.
- Creates a persistent **v3 onion service** forwarding the selected network's
  P2P port to the same port on `127.0.0.1`.
- Uses the control connection to advertise that service to peers.

Allow Tor to bootstrap before diagnosing an empty peer list. An onion hostname
alone does not mean that bootstrapping or service publication has finished.
Normal client operation does not require becoming a Tor relay or exit, or
forwarding a port on your router.

### Restrict Incoming Connections Too

Outgoing onion selection is not a firewall. The P2P listener can bind to all
interfaces unless explicitly restricted. For an onion-only node accepting
inbound peers through its local Tor service, use:

```sh
./verged -onlynet=onion -listen=1 -bind=127.0.0.1 -discover=0 -upnp=0
```

Add `-testnet` or `-regtest` as appropriate. Loopback binding permits Tor's
local forwarding while preventing direct remote connections to this listener.
Remove conflicting `bind`, `whitebind`, proxy, or routing overrides when using
this profile.

`listen=0` disables incoming P2P connections, but the default embedded startup
still configures an onion service with no usable P2P listener to forward to.
Likewise, `listenonion=0` is **not** an embedded Tor off switch. `onion=0` is
not a substitute for direct mode: the embedded control path can re-enable the
onion proxy after authentication.

## Configuration And Files

There are two different configuration files:

| File | Purpose |
| --- | --- |
| `<base-data-dir>/VERGE.conf` | Verge options such as `dynamic-network`, `bind`, and `torsocksport`; uses `option=value`. |
| `<network-data-dir>/tor/torrc` | Optional Tor-specific settings; uses Tor's `Option value` syntax. A missing file is normal. |

The base directory defaults to:

| Platform | Default base directory |
| --- | --- |
| Windows | `%APPDATA%\VERGE` |
| macOS | `~/Library/Application Support/VERGE` |
| Linux/Unix | `~/.VERGE` |

The Qt wallet remembers a user-selected directory, and `-datadir` overrides the
default. An existing installation may therefore use another directory, including
`VERGE5`. The startup messages `Using data directory` and `Using config file`
are authoritative for the process you actually launched.

Mainnet uses the base directory directly. Testnet and regtest append `testnet3`
and `regtest`, respectively. **`VERGE.conf` is still read from the base directory,
not automatically from `testnet3` or `regtest`.** An explicit `-conf` can select
another file; relative paths are resolved against the base directory.

For example, a testnet-only onion listener profile in the base `VERGE.conf` is:

```ini
[test]
onlynet=onion
listen=1
bind=127.0.0.1
discover=0
upnp=0
```

Launch with `-testnet`; the section does not select the network. Use `[main]`
or `[regtest]` for the corresponding network. Do not assume a Qt proxy checkbox
alone describes effective routing: configuration and command-line options can
override GUI settings.

### Tor State And Service Identity

Paths below are relative to the selected network data directory:

| Path | Contents |
| --- | --- |
| `tor/tor.log` | Tor notice, bootstrap, and error messages. |
| `tor/torrc` | Optional local Tor configuration. |
| `tor/control_auth_cookie` | Sensitive local-controller authentication material. |
| `tor/onion/hostname` | Public v3 onion hostname, without a port. |
| `tor/onion/hs_ed25519_secret_key` | Private onion-service identity; never publish it. |
| `onion_private_key` | Sensitive cached service key used by the control-protocol fallback, if present. |

The embedded service normally retains its address across restarts. The
controller prefers `tor/onion/hostname`; otherwise its fallback requests an
`ED25519-V3` service using `ADD_ONION` and caches the key separately. V3 hostnames
have 56 characters before `.onion`; old short v2 addresses are not usable with
current Tor.

Keep the Tor directory private to the node account. Back up the service identity
securely if retaining the same onion address matters. A `wallet.dat` backup does
**not** back up the separate Tor identity, and the Tor identity does not recover
wallet funds or SMSG chatkeys. Do not share a Tor data directory between running
instances or delete it as routine troubleshooting: that can replace your
identity and lose Tor state.

## Ports And Routing Options

| Network | P2P / onion-service port | Embedded SOCKS5 | Tor control |
| --- | --- | --- | --- |
| Mainnet | `21102` | `127.0.0.1:9090` | `127.0.0.1:9051` |
| Testnet | `21104` | `127.0.0.1:19090` | `127.0.0.1:19051` |
| Regtest | `31102` | `127.0.0.1:29090` | `127.0.0.1:29051` |

These defaults allow one instance of each network to coexist. Multiple instances
of the same network need separate data directories and nonconflicting
listeners. SOCKS and control ports are local interfaces, **not public P2P or RPC
ports**. Do not expose them to the internet or forward them through your router.

| Verge option | Current behavior |
| --- | --- |
| `torsocksport=<port>` | Changes the embedded SOCKS listener and its P2P proxy endpoint. |
| `port=<port>` | Changes the P2P listener and the embedded service's virtual P2P port. |
| `torcontrol=<ip>:<port>` | Changes where the Verge controller connects; does not change the embedded Tor control listener. |
| `torpassword=<password>` | Uses password authentication when offered by the control endpoint. Not needed for default embedded cookie authentication. |
| `proxy=<ip>:<port>` | Explicit SOCKS5 proxy for IPv4, IPv6, onions, and P2P name resolution; does not itself disable embedded Tor. |
| `onion=<ip>:<port>` | Onion-specific proxy override during initialization; the embedded control path can subsequently restore the embedded endpoint. |
| `proxyrandomize=1` | Default for explicit proxies; supplies randomized SOCKS credentials for stream isolation. The embedded P2P proxy also requests randomized credentials. |
| `onlynet=onion` | Restricts outgoing destinations to onions, not listener interfaces. |
| `addnode=<host>:<port>` / `connect=<host>:<port>` | Adds peers or restricts outgoing connections to specified peers, subject to enabled networks. Use the peer's actual network and P2P port. |
| `debug=tor` | Adds control-protocol diagnostics to `debug.log`. |

An explicit `proxy` normally disables listening, discovery, and UPnP at startup
unless overridden. Specify `listen=1` and an appropriate `bind` to host a service
behind an external proxy.

The embedded launcher sets its data directory, SOCKS and control ports, v3
service settings, cookie authentication, and notice log on Tor's command line.
Those settings take precedence over the corresponding `torrc` settings.
Changing `ControlPort` only in `tor/torrc`, or changing Verge's `torcontrol`
endpoint, does not relocate the embedded control listener. Separate same-network
instances must account for this limit.

### Authentication

Embedded Tor enables `CookieAuthentication 1`. Verge normally uses **SAFECOOKIE**
challenge-response authentication. The controller needs read access to the
cookie, not permission to modify it. Running both parts under the same account
normally supplies the required access.

For external Tor, preserve authenticated, local-only control access. Password
authentication pairs Tor's `HashedControlPassword` with Verge's `torpassword`;
keep the plaintext secret out of shell history and protect configuration file
access. Do not disable authentication or make cookies world-readable to work
around permissions errors.

## Using An External Tor Instance

This advanced manual-service profile keeps embedded Tor and its automatic
controller out of the routing path. It is a **mainnet** example; substitute the
appropriate P2P port and network section for testnet or regtest.

In your externally managed Tor's `torrc`, configure:

```text
SocksPort 127.0.0.1:9050
HiddenServiceDir /var/lib/tor/verge-mainnet/
HiddenServiceVersion 3
HiddenServicePort 21102 127.0.0.1:21102
```

The service directory must be writable by the external Tor account. Restart
that Tor instance and read the **public** hostname from its `hostname` file.
Then configure Verge, replacing `YOUR_V3_HOSTNAME` with those 56 characters:

```ini
[main]
without-tor=1
proxy=127.0.0.1:9050
onlynet=onion
listen=1
listenonion=0
bind=127.0.0.1
discover=0
upnp=0
dnsseed=0
externalip=YOUR_V3_HOSTNAME.onion:21102
```

Keep `dynamic-network` absent. Because `without-tor` also changes built-in seed
selection, add a known reachable v3 peer with
`addnode=<peer-hostname>.onion:21102` if there are no suitable saved peers. Do
not use literal placeholders as addresses. Tor Browser is not a required
dependency or a substitute for this dedicated, managed service.

The external SOCKS port is independent of the embedded defaults. This manual
profile avoids relying on `listenonion` to disable an embedded service, or on
a proxy override surviving embedded control authentication. Keep separate
identities and directories for each network and unrelated services.

## Bridges And Local Tor Settings

Embedded Tor reads `<network-data-dir>/tor/torrc` if it exists. Optional bridge
settings belong there, not in `VERGE.conf`. Restart vergeQX after editing it.

The embedded launcher's automatic obfs4 helper detection is currently inactive;
do not assume a transport executable is included or discovered. Its
`No OBFS4 found, not using it.` console message is not a normal-connectivity
failure or a test of manually configured transports. A censored-network setup
must obtain a trusted compatible transport executable and valid bridge lines,
and explicitly configure Tor's `ClientTransportPlugin`, `UseBridges`, and
`Bridge` options. Use absolute executable paths and the transport's documentation;
do not paste untrusted helper commands into the configuration.

See the [bundled Tor manual](../src/tor/doc/man/tor.1.txt) for options supported
by the pinned version. Avoid overriding service/listener settings supplied by
the launcher. External Tor can be preferable for more extensive customization.

## Checking Connectivity

Use read-only RPCs, selecting the same network and base directory as the node:

```sh
./verge-cli -testnet getnetworkinfo
./verge-cli -testnet getpeerinfo
./verge-cli -testnet getconnectioncount
```

In Qt, the debug console accepts the RPC names without `verge-cli` or the
network flag. `getnetworkinfo` exposes per-network `limited`, `reachable`,
`proxy`, and `proxy_randomize_credentials` values, plus advertised
`localaddresses`. These describe configuration, not proof of successful
bootstrap or an active connection. Use `getpeerinfo` and logs to confirm actual
connections; do not publish unredacted peer lists.

Read `debug.log` and `tor/tor.log` in the **selected network directory**.
Useful messages include `Embedded Tor starting`, `Embedded Tor startup
requested`, and `tor: Advertising persistent service`. `debug=tor` adds control
connection/authentication details; disable verbose logging after diagnosis.

| Symptom | Checks |
| --- | --- |
| Initial proxy/control connection failures | Allow Tor time to start; inspect its bootstrap log. Investigate repeated failures rather than treating them as consensus errors. |
| Connection refused | Distinguish a local SOCKS/control listener failure from a remote P2P failure. Check the network, endpoint, listener, firewall, and port conflicts. |
| Onion host unreachable | Check bootstrap and the full v3 hostname/port. The peer may be offline or not yet published; try another trusted peer on the same network. |
| No peers / zero DNS seed results | Onion seeds are not ordinary DNS records. Inspect subsequent connection attempts, saved peers, and manual peers rather than the DNS count alone. |
| Bootstrap stalls or clock warnings | Check internet access, firewall/censorship restrictions, and the system clock. Consider bridges where appropriate. |
| Control authentication fails | Check the intended Tor endpoint, cookie read permissions, and any password configuration. |
| Service exists but inbound peers cannot connect | Check `listen=1`, the loopback P2P listener, virtual/target ports, Tor publication, and enabled networks. |
| `Embedded Tor exited` / startup exception | Inspect `tor/tor.log` for permissions, invalid settings, directory locks, and address-in-use errors. |

Changing routing settings or repairing Tor connectivity does not require a
blockchain reindex. Stop the application cleanly before changing service files.

## Privacy Boundaries

- These modes describe P2P networking, not a system-wide VPN. RPC clients,
  payment-request fetching, embedded web/exchange views, and other applications
  have their own networking behavior. In particular, Linux QtWebEngine currently
  specifies SOCKS port `9090` separately; do not assume it follows testnet/regtest
  ports or a `torsocksport` override.
- Keep RPC local and authenticated. The automatic onion service forwards only
  P2P, not RPC.
- Randomized SOCKS credentials support circuit isolation when the proxy honors
  them. They are not proxy access passwords or an anonymity guarantee.
- Do not expose public SOCKS/control ports, publish keys/cookies, or reuse one
  onion identity for an unrelated website or service.
- Direct and onion connections from one node can be correlated. On-chain
  amounts and transaction history remain observable regardless of transport.
- Tor bootstrap and circuit latency are distinct from blockchain synchronization
  and PoS slot timing. Connectivity alone does not establish staking readiness;
  consult `getstakinginfo` and `getposnetworkstats` for the node's actual state.

## Implementation And References

For maintainers:

- [`src/torcontroller.cpp`](../src/torcontroller.cpp): embedded startup, ports,
  `torrc` path, and persistent v3 service configuration.
- [`src/torcontrol.cpp`](../src/torcontrol.cpp): authentication, service
  advertisement, reconnection, and `ADD_ONION` fallback.
- [`src/init.cpp`](../src/init.cpp) and [`src/net.cpp`](../src/net.cpp): routing
  modes, proxy setup, network restrictions, and listener behavior.
- [`src/chainparams.cpp`](../src/chainparams.cpp): network P2P ports and seeds.
- [`src/test/torcontrol_tests.cpp`](../src/test/torcontrol_tests.cpp): control
  parsing and network-specific embedded endpoint tests.

Upstream guidance:

- [Tor Project: onion service setup and identity protection](https://community.torproject.org/onion-services/setup/).
- [Tor control specification: authentication and bootstrap reporting](https://spec.torproject.org/control-spec/implementation-notes.html).
- [Tor manual for the version included here](../src/tor/doc/man/tor.1.txt).
