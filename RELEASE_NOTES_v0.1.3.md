# Jailpanion v0.1.3

Detailed packaging/debug fix release for PS4 bootstrap `CE-30008-1`.

## Included

- **Bootstrap PS4 installer PKG** (`Jailpanion-bootstrap-v0.1.3.pkg`) - real fake-signed PS4 package built with OpenOrbis/LibOrbisPkg (`PkgTool.Core`). Contains the payloads inside the PKG and installs them after explicit on-console confirmation (SHA-256 manifest verification, atomic `plugins.ini` backup/update, daemon handoff).
- **iOS app IPA** (`Jailpanion-unsigned-v0.1.3.ipa`) - unsigned SwiftUI iOS 26+ client (install/sign with your own tooling).

## Fixes / notes

- Includes OpenOrbis runtime modules in PKG (`sce_module/libc.prx`, `sce_module/libSceFios2.prx`) when available/fetched, to fix pre-`main()` startup failures (common `CE-30008-1` cause when modules are missing).
- Includes `sce_sys/about/right.sprx` when available.
- Keeps full-path GoldHEN `plugins.ini` entry (`/data/GoldHEN/plugins/jailpanion_status.prx`).
- Adds FTP-visible bootstrap log: `/data/jailpanion/bootstrap.log` (fallbacks: `/user/data/jailpanion-bootstrap.log`, USB). If the app fails before `main()` (e.g. `CE-30008-1`), no log may be created.
- Adds `info.md` with build/packaging/debug details and version/offset research notes.
