# Jailpanion v0.1.4

PS4 bootstrap packaging fix (create-gp4 keystone) and 13.52 hello test.

## Included

- **Bootstrap PS4 installer PKG** (`Jailpanion-bootstrap-v0.1.4.pkg`) - real fake-signed PS4 package built with OpenOrbis/LibOrbisPkg (`create-gp4` + `PkgTool.Core`). Contains payloads inside the PKG and installs them after explicit on-console confirmation (SHA-256 manifest verification, atomic `plugins.ini` backup/update, daemon handoff).
- **iOS app IPA** (`Jailpanion-unsigned-v0.1.4.ipa`) - unsigned SwiftUI iOS 26+ client (install/sign with your own tooling).
- **13.52 Hello Test PKG** (`Jailpanion-hello-13.52-v0.1.4.pkg`) - minimal test build to verify PKG/eboot boot on FW 13.52.

## Fixes / notes

- Uses `create-gp4` + `PkgTool.Core` pipeline (matching OpenOrbis Makefile) to generate proper fake-signed PKG with keystone.
- Includes runtime modules: `sce_module/libc.prx`, `sce_module/libSceFios2.prx`, `sce_sys/about/right.sprx`.
- Generates `param.sfo` via `PkgTool.Core` with correct fields.
- Runs `create-gp4` from staging directory with relative paths (matches OpenOrbis sample Makefile).
- Adds FTP-visible bootstrap log: `/data/jailpanion/bootstrap.log` (fallbacks: `/user/data/jailpanion-bootstrap.log`, USB).
- Adds `info.md` with build/packaging/debug details.
- 13.52 hello test (`Jailpanion-hello-13.52-v0.1.4.pkg`) available as separate test asset.
