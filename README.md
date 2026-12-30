# Jailpanion

**Version:** `v0.1.0` · **License:** MIT · **LAN-first companion stack for a jailbroken GoldHEN console**

Jailpanion is a clean, unpersonalized, open-source companion stack for a jailbroken console running GoldHEN (status PRX + bootstrap installer + signed local daemon + iOS client). It connects to your own console over LAN (or an optional signed WAN endpoint) for live session telemetry, library/capture/save/trophy inspection, control actions, optional UPnP port mapping, and an optional DM-only social bridge. It also includes an offline mock-fixture mode in the iOS app for UI/testing without a console.

No personal names, handles, local paths, private IP addresses, certificates, or tokens are included in this repository. The project contains no references to commercial console brands or official companion applications.

## Compatibility note

Jailpanion is designed to be as broad as possible for jailbroken GoldHEN console environments and does **not** hardcode a firmware version. **Only firmware 13.52 has been tested (on one original-model console). Other firmware versions, console revisions, and GoldHEN builds are untested and not guaranteed.** Firmware 13.52 support is intentionally prioritized because newer jailbreaks may be less stable. If you run a different version, build the console components against an SDK/toolchain matching your environment and validate on-device before relying on remote/WAN features.

---

## Repository layout

| Path | Purpose |
| --- | --- |
| `assets/branding/` | Vector SVG source of truth (`viewBox="0 0 1024 1024"`): `jailpanion-mark.svg`, `jailpanion-appicon-fg.svg`, `jailpanion-monochrome.svg`. Cobalt `#0070D1` → sky `#53B1FF` over `#0B0E14`, soft squircle, dual-node link / headset arc. |
| `prx_plugin/` | Portable C status plugin (`jailpanion_status.prx`), atomic `state.json` writer, telemetry feed, UNIX datagram IPC, host test harness. |
| `pkg_bootstrap/` | Bootstrap fPKG installer: explicit confirmation, SHA-256 verification, atomic `plugins.ini` backup/update (`temp → fsync → rename`), `0644`/`0755` modes, daemon handoff. |
| `daemon/` | Dependency-free C++17 daemon (`jailpaniond.elf`) exposing signed REST + WebSocket endpoints, optional SQLite read-only `app.db` inspection, optional UPnP IGD mapping, PKG queue, DM normalization, optional social bridges. |
| `ios_app/` | iOS 26+ SwiftUI app (`Jailpanion.xcodeproj`), testable Swift core (`Package.swift`), mock fixtures, and `JailpanionTests`. |
| `schemas/` | JSON Schema files for live state, configuration, bootstrap manifest, and DM-only payloads. |
| `scripts/` | `convert_branding.py` (deterministic SVG → PNG via `rsvg-convert`/`resvg`) and `build_fpkg.py` (manifest digests + deterministic fPKG container). |
| `tests/` | Python validation suite for branding, schemas, DM sorting, avatar privacy, and zero-personalization checks. |
| `.github/workflows/release-v0.1.0.yml` | Single workflow building PRX, daemon ELF, bootstrap fPKG, and unsigned iOS IPA; runs all tests and publishes `v0.1.0` release assets. |

---

## Security model

### Pairing token and HMAC-SHA256 (always mandatory)

The daemon generates a random pairing token at `/data/jailpanion/pairing.token` with mode `0600` on first start. Every REST and WebSocket request is signed with HMAC-SHA256 using that token, **even when UPnP mapping is enabled**. Timestamps have a 300-second skew window.

Canonical signing string shared by `daemon/include/crypto.hpp` and `ios_app/Jailpanion/Core/HMACSigner.swift`:

```text
METHOD + "\n" + PATH + "\n" + TIMESTAMP + "\n" + SHA256(body hex lowercase)
```

Headers: `X-Jailpanion-Key-Id` (optional), `X-Jailpanion-Timestamp`, `X-Jailpanion-Signature`. WebSocket `/v1/events` accepts the same signature in the query string (`timestamp=...&signature=...`).

### Optional UPnP IGD (DEFAULT OFF)

UPnP is **OFF by default** in `pkg_bootstrap/assets/config.json` and `schemas/config.schema.json`. When enabled:

1. SSDP `M-SEARCH` discovers an IGD gateway.
2. The WANIPConnection service `controlURL` is resolved from the device description.
3. SOAP `AddPortMapping` maps external/internal TCP `49026` (plus UDP only when `udp_enabled: true`) with a 3600s lease, renewed automatically before expiry.
4. `GetExternalIPAddress` reports the WAN address and detects RFC 6598 / CGNAT ranges.
5. `DeletePortMapping` runs on disable and on clean shutdown.

Exact SSDP/HTTP/SOAP errors are surfaced in `/v1/upnp/status` (`state: error | timeout`, `http_status`, `soap_fault_code`, `soap_fault_string`, `error`). Jailpanion never reports a successful mapping behind CGNAT or double NAT.

**Security caveat:** opening `49026` to the WAN exposes the daemon port to your network perimeter. Keep the pairing token secret, rotate it if exposed, restrict forwarding to the console's reserved LAN IP, and disable the WAN endpoint when remote access is not needed. UPnP adds no authentication of its own; the pairing token and HMAC signature are the only request authentication.

### Social / messaging bridge (DEFAULT OFF)

`Social / Messaging Bridge` is **OFF by default** and produces **zero external traffic** until explicitly enabled with a user-supplied endpoint and Keychain token. Choose `BotRelayBridge` (webhook/bot relay for presence and DM text) or `ExperimentalDaveVoiceBridge` (DAVE/MLS-compatible voice framing, transform hooks, gateway DM / call-state sync).

Enabling a third-party messaging or voice service may violate that service's Terms of Service and put your account at risk. The app displays an explicit warning and requires acknowledgement before enabling.

Direct messages are limited to **1:1 DMs and group DMs only** (`scope: direct_messages_only`). Servers/guilds, channel lists, forums, and announcements are excluded. Threads are sorted strictly newest-to-oldest by `last_message_at` descending with a deterministic thread ID ascending tie-break. Avatars are fetched and rendered for **remote DM peers/participants only**; the local signed-in user's avatar is stripped from the payload and never requested.

---

## Manual Port Forwarding Guide (UPnP fallback)

When UPnP fails, times out, or is disabled, Jailpanion provides an in-app **Manual Setup Guide** with copyable values and router instructions:

- **Open it manually:** `Settings → Transport / Remote Access → Manual Setup Guide`.
- **Automatic fallback:** the sheet is presented automatically whenever `/v1/upnp/status` or a `upnp.status` WebSocket event reports `state: "error"` or `state: "timeout"`, including CGNAT suspicion. A floating **Port Guide** pill also appears while the failure state is active.
- **Copyable details:** Console LAN IP, gateway hint (if reported), external port `49026`, internal port `49026`, and protocol `TCP` (or `TCP (and UDP if enabled)` when `udp_enabled` is true), plus a **Copy all** action.
- **Router steps:**
  1. Reserve a static IP / DHCP lease for the console.
  2. Open the router admin page and add a **Port Forwarding / Virtual Server** rule: external `49026` → internal `49026` → console LAN IP, protocol `TCP` (and `UDP` if enabled).
  3. Enable the WAN/remote endpoint in Jailpanion with the pairing token and HMAC-SHA256 request signing active.
  4. Test from cellular or another network outside your Wi-Fi; avoid hairpin / NAT loopback tests from inside the LAN.
- **Troubleshooting callouts:** double NAT / AP or bridge mode, router UPnP or firewall blocks, and ISP CGNAT (local port forwarding rules alone cannot bypass carrier-grade NAT).
- **Diagnostics:** exact UPnP state, HTTP status, SOAP fault code/string, gateway hint, external address, and a **Retry UPnP** action.

To preview the fallback offline, open `Settings → Mock Fixtures`, turn on **Use offline mock daemon**, and pick `upnpError` or `upnpTimeout`.

---

## Daemon API

Default TCP/WebSocket port: **`49026`** (configurable in `config.json`). All endpoints require a valid HMAC-SHA256 signature.

| Method | Path | Description |
| --- | --- | --- |
| `GET` | `/v1/health` | Status, version, port, uptime, authentication, UPnP status |
| `GET` | `/v1/state` | Merged PRX state, thermals, daemon transport, UPnP status |
| `GET` | `/v1/telemetry` | Recent telemetry datagrams |
| `GET` | `/v1/events` | Event log since `since` cursor |
| `GET` | `/v1/library` | Installed titles, storage usage, read-only warnings |
| `POST` | `/v1/library/launch`, `/v1/library/close` | Title lifecycle (`title_id`, 9 chars) |
| `GET` | `/v1/trophies` | Local trophy tiers and per-title entries |
| `GET` | `/v1/captures` | Screenshots/clips; `GET /v1/captures/{id}/export` returns bytes |
| `GET` | `/v1/saves` | Save folders; `POST /v1/saves/backup`, `/v1/saves/restore` |
| `POST` | `/v1/power` | Reboot/suspend/shutdown (`confirm: true`) |
| `POST` | `/v1/plugins/backup`, `/v1/plugins/restore` | `plugins.ini` backup/restore |
| `GET`, `POST` | `/v1/pkg/queue` | List or enqueue `.pkg` (`X-Jailpanion-Filename`) |
| `POST`, `DELETE` | `/v1/pkg/queue/{id}/install`, `/v1/pkg/queue/{id}` | Confirmed verified install / removal |
| `GET` | `/v1/upnp/status` | Current UPnP mapping state and errors |
| `POST` | `/v1/upnp/toggle` | Enable/disable UPnP (`enabled`, `udp_enabled`, `gateway_hint`) |
| `GET`, `POST` | `/v1/config` | Read/update persisted configuration |
| `GET` | `/v1/social/status`, `/v1/social/dms` | Bridge health and normalized DM-only payload |
| `POST` | `/v1/social/reconnect`, `/v1/social/presence`, `/v1/social/dm` | Bridge reconnect / presence / DM text |
| `WS` | `/v1/events` | Signed real-time event stream |

---

## Building from source

### Prerequisites

- Linux CI/host: `build-essential`, `libsqlite3-dev` (optional; set `JP_USE_SQLITE=0` to omit), `librsvg2-bin` or `resvg`, Python 3.12 with `jsonschema`.
- macOS/iOS: Xcode 26+, Swift 6, `librsvg` (for `rsvg-convert`) via Homebrew.

### 1. Validate everything

```sh
python -m unittest discover -s tests -v
make -C prx_plugin test
make -C pkg_bootstrap test
make -C daemon test
```

### 2. Build vector branding PNGs

SVGs in `assets/branding/` are the only rasterization source; conversion is deterministic with `SOURCE_DATE_EPOCH=0`:

```sh
python scripts/convert_branding.py \
  --out build/generated \
  --appiconset ios_app/Jailpanion/Assets.xcassets/AppIcon.appiconset
```

This generates every iOS `AppIcon.appiconset` size plus `icon0.png` (512×512) and 1024×1024 PNGs for the fPKG.

### 3. Build console components

```sh
make -C prx_plugin all
make -C daemon build/jailpaniond.elf
make -C pkg_bootstrap all
```

For a console SDK build, pass `JP_CONSOLE_TARGET=1` so hardware calls are compiled in; without it, host builds guard hardware-only actions behind `console_hardware_only` responses.

### 4. Pack the bootstrap fPKG

```sh
mkdir -p build/fpkg_assets
cp daemon/build/jailpaniond.elf build/fpkg_assets/jailpaniond.elf
cp prx_plugin/build/jailpanion_status.prx build/fpkg_assets/jailpanion_status.prx
cp pkg_bootstrap/assets/config.json build/fpkg_assets/config.json
cp build/generated/icon0.png build/fpkg_assets/icon0.png

python scripts/build_fpkg.py \
  --assets-dir build/fpkg_assets \
  --manifest-template pkg_bootstrap/manifest.json \
  --output build/jailpanion-bootstrap-v0.1.0.fpkg
```

`build_fpkg.py` fills the SHA-256 placeholders in `manifest.json` from the real build artifacts. `pkg_bootstrap` refuses to install any asset whose digest does not match the manifest. If you have a local packaging tool and your own signing keys, pass `--gengp4 PATH --keys-dir DIR`; no keys or certificates are stored in this repository.

### 5. Build and sideload the iOS app

```sh
cd ios_app
swift test
xcodebuild -project Jailpanion.xcodeproj -scheme Jailpanion \
  -configuration Release -sdk iphoneos \
  -derivedDataPath build/DerivedData \
  CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO CODE_SIGN_IDENTITY="" build
mkdir -p build/Payload
cp -R build/DerivedData/Build/Products/Release-iphoneos/Jailpanion.app build/Payload/
(cd build && zip -qry Jailpanion-unsigned-v0.1.0.ipa Payload)
```

The CI artifact is an **unsigned** IPA. To install on your own device, sign it with your own Apple developer certificate and provisioning profile (for example with a local sideloading tool), or build directly in Xcode with your own team selected. Jailpanion does not distribute signing material.

---

## Mock fixtures

`ios_app/Fixtures/` contains deterministic offline data for SwiftUI previews and tests:

- `state.json`, `library.json`, `trophies.json`, `captures.json` — sample console state and media/library views.
- `dms.json` — shuffled DM threads with an out-of-order timestamp, an identical-timestamp tie (`thread-a-tie` before `thread-z-tie`), a group DM, and a local-user avatar URL that must be stripped before rendering or fetching.

In the app, enable **Settings → Mock Fixtures → Use offline mock daemon** and pick a scenario (`normal`, `upnpError`, `upnpTimeout`, `cgnat`, `offline`) to exercise live views and the automatic Manual Setup Guide fallback without a console.

---

## Design notes

- Dark `#000000` canvas with `#121314`/`#181818` cards and `rgba(229,229,229,0.18)` hairlines; cobalt `#0070D1` accent, `#0064B7` pressed, `#004D8D` active, `#53B1FF` highlight; tabular numerals for all telemetry and counters.
- Liquid Glass (`glassEffect`, `GlassEffectContainer`, `ToolbarSpacer`, `.navigationTransition(.zoom)`) is limited to floating chrome, pills, toolbars, and sheets. Dense lists and cover grids remain opaque. `accessibilityReduceTransparency` falls back to solid elevated surfaces.
- Five tabs: Play, Explore, Library, Trophies, Social, with Settings reachable from the Social tab and a floating glass gear pill.

---

## Release

`.github/workflows/release-v0.1.0.yml` runs in a single CI pass: validation tests, PRX/daemon/bootstrap builds, deterministic SVG conversion, fPKG packing, Swift core tests, unsigned IPA build, artifact uploads, and publication of `v0.1.0` release assets.
