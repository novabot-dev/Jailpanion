# Jailpanion Build / Packaging / Debug Info

This document is the repo's operational reference for building, packaging, installing, and debugging Jailpanion on PS4 (GoldHEN) + iOS.

## 1. What this project ships

- **iOS app** (`ios_app/`): SwiftUI iOS 26+ client. Unsigned `.ipa` is built by CI.
- **PS4 status plugin** (`prx_plugin/`): GoldHEN plugin (`jailpanion_status.prx`) that publishes console state JSON/IPC.
- **Console daemon** (`daemon/`): `jailpaniond.elf` (HTTP/WS local API, HMAC-SHA256 pairing, UPnP optional/off by default, social bridge optional/off by default).
- **Bootstrap installer** (`pkg_bootstrap/`): PS4 app packaged as a **real fake-signed PS4 PKG**. It installs the PRX + daemon + config after explicit on-console confirmation and manifest SHA-256 verification.

Release assets should be only:
- `Jailpanion-bootstrap-vX.Y.Z.pkg`
- `Jailpanion-unsigned-vX.Y.Z.ipa`

The PRX/daemon/config are **inside** the PKG (and installed by the bootstrap app).

## 2. Important packaging rule (PS4)

**Do NOT use a custom container.** PS4 installable packages must be real PKG files.

Correct format:
- Build `eboot.bin` (fake-signed SELF) with OpenOrbis `create-fself`.
- Build `param.sfo` (PkgTool.Core `sfo_new`/`sfo_setentry` or equivalent).
- Build a GP4 project listing files under `sce_sys/`, `sce_module/` (when needed), and app root.
- Build fake-signed PKG with OpenOrbis/LibOrbisPkg `PkgTool.Core pkg_build project.gp4 <output_dir>`.

This produces a normal PS4 `.pkg` with `\x7FCNT` magic and PKG/PFS structure. No proprietary signing keys are required for fake-signed packages.

## 3. Current CE-30008-1 issue (bootstrap app)

Symptom: launching the installed bootstrap app shows `Cannot start the application (CE-30008-1)`.

What this usually means:
- `eboot.bin` is invalid / wrong format / wrong signing for runtime.
- `param.sfo` is missing/invalid required fields.
- PKG is structurally valid but missing runtime modules the eboot depends on.
- Crash happens before `main()` (so in-app file logging will not appear).

### What we already added
- Bootstrap FTP-visible logging (`pkg_bootstrap/src/main.c`):
  - `/data/jailpanion/bootstrap.log` (main, FTP-visible)
  - `/user/data/jailpanion-bootstrap.log`
  - `/mnt/usb0/jailpanion-bootstrap.log` / `/mnt/usb1/jailpanion-bootstrap.log` (if USB mounted/writable)
- If no log appears at all after launch, treat as **pre-main boot failure**.

### High-probability cause/fix
OpenOrbis apps commonly require runtime modules packaged in `sce_module/`:
- `libc.prx`
- `libSceFios2.prx`

If these are missing, the app can fail to start before `main()` with `CE-30008-1`.
The CI now stages these modules into `build/pkg_staging/sce_module/` (from toolchain if present, otherwise from OpenOrbis-PS4-Toolchain repo fallback) and includes them in GP4.

## 4. Required PKG layout (bootstrap)

Inside PKG (image):
- `eboot.bin` (fake-signed bootstrap installer)
- `sce_sys/param.sfo`
- `sce_sys/icon0.png`
- `sce_sys/about/right.sprx` (optional but included when available)
- `sce_module/libc.prx` (required for typical OpenOrbis libc-linked eboot)
- `sce_module/libSceFios2.prx` (commonly required)
- payload files in app root (copied by installer from `/app0/`):
  - `manifest.json` (SHA-256s for payloads)
  - `config.json`
  - `jailpaniond.elf`
  - `jailpanion_status.prx`
  - `icon0.png`

The installer reads `/app0/manifest.json` and installs payloads to:
- `/data/GoldHEN/plugins/jailpanion_status.prx`
- `/data/jailpanion/jailpaniond.elf`
- `/data/jailpanion/config.json`
- `/data/jailpanion/manifest.json`
- `/data/jailpanion/icon0.png`

## 5. param.sfo (minimum known-good baseline)

Use PkgTool.Core SFO commands (or equivalent). Baseline fields:

- `APP_TYPE` (Integer, 4) = `1`
- `APP_VER` (Utf8, 8) = `01.02` (or current app ver)
- `ATTRIBUTE` (Integer, 4) = `0`
- `CATEGORY` (Utf8, 4) = `gd`
- `CONTENT_ID` (Utf8, 48) = `IV0000-JPBN00001_00-JAILPANION000103` (for 0.1.3 example)
- `DOWNLOAD_DATA_SIZE` (Integer, 4) = `0`
- `FORMAT` (Utf8, 4) = `obs`
- `MASTER_VERSION` (Utf8, 8) = `01.00`
- `PARENTAL_LEVEL` (Integer, 4) = `1`
- `SYSTEM_VER` (Integer, 4) = `0`
- `TITLE` (Utf8, 128) = `Jailpanion Bootstrap`
- `TITLE_ID` (Utf8, 12) = `JPBN00001`
- `VERSION` (Utf8, 8) = `01.00`

Notes:
- `CONTENT_ID` must be valid and consistent with package.
- Keep `TITLE_ID` 9 chars.
- `CATEGORY=gd` for game/app package.

## 6. eboot build (OpenOrbis)

Compile (C):
- target: `x86_64-pc-freebsd12-elf`
- flags: `-fPIC -funwind-tables -fno-stack-protector -isysroot <OO_PS4_TOOLCHAIN> -isystem <OO_PS4_TOOLCHAIN>/include -O2 -Wall -Wextra`
- define `JP_CONSOLE_TARGET=1` for PS4 build

Link (match OpenOrbis sample style):
- `ld.lld -m elf_x86_64 -pie --script <OO>/link.x --eh-frame-hdr -L<OO>/lib <objects> -lc -lkernel <OO>/lib/crt1.o -o installer.elf`

Fake-sign:
- `create-fself -in installer.elf -out eboot.bin --eboot "eboot.bin" --paid 0x3800000000000011`

## 7. GP4 / PKG build

`PkgTool.Core pkg_build <project.gp4> <output_directory>` builds a fake-signed PKG.

Our builder script: `scripts/build_pkg.py`
- regenerates `manifest.json` with real SHA-256 hashes
- copies payloads into PKG staging
- generates `param.sfo` (if missing) via PkgTool.Core
- generates GP4
- runs `PkgTool.Core pkg_build`
- verifies output magic is `\x7FCNT`

## 8. GoldHEN plugin (`jailpanion_status.prx`)

### Install location
- `/data/GoldHEN/plugins/jailpanion_status.prx`

### plugins.ini format
GoldHEN plugin loader expects full PRX paths (and supports `=true/false`):

```ini
; /data/GoldHEN/plugins.ini
[default]
/data/GoldHEN/plugins/jailpanion_status.prx
```

Per-title:
```ini
[CUSA00001]
/data/GoldHEN/plugins/jailpanion_status.prx=true
```

The bootstrap installer now writes the **full path** to `plugins.ini` and is idempotent.

## 9. Memory offsets / firmware-version notes

### Current project stance (important)
The `jailpanion_status.prx` in this repo is a **lifecycle/state publisher** (hooked by GoldHEN plugin host / exported callbacks). It does **not** hardcode kernel/firmware memory offsets and does **not** depend on per-firmware syscall/ROP offsets.

That is intentional for broad compatibility.

### If offset-based features are added later
Do not hardcode offsets in source. Use a versioned table keyed by firmware version, and gate features at runtime.

Recommended structure:
- `fw_version -> { name, offset, size, notes, source }`
- Load from a data file (JSON) bundled/installed alongside the plugin.
- Fail closed (disable feature) when firmware version is unknown.

Typical offset categories (for future research only):
- kernel base / kernel data symbols
- proc/thread structures
- socket/proc auth patches (not used by this project)
- GoldHEN-specific hooks/ABI differences

Sources to consult when researching offsets (verify before use):
- OpenOrbis SDK headers/samples (ABI expectations)
- GoldHEN source/releases and plugin loader behavior
- ps4debug / scene reversing notes for firmware-specific symbol offsets
- firmware-specific community docs (cross-check multiple sources)

Do not guess offsets. A wrong offset = crash/kernel panic.

## 10. Debug checklist (when CE-30008-1 persists)

1. **Confirm PKG is real**: starts with `7F 43 4E 54` (`\x7FCNT`).
2. **Confirm assets in PKG**: `eboot.bin`, `sce_sys/param.sfo`, `sce_sys/icon0.png`, `sce_module/libc.prx`, `sce_module/libSceFios2.prx`, payload files.
3. **Check FTP logs** after launch:
   - `/data/jailpanion/bootstrap.log`
4. If no log exists: failure is pre-`main()` (eboot/signing/module/SFO issue).
5. Rebuild with verbose link + `readelf -h` and verify eboot type is PIE (`ET_DYN`) for x86_64.
6. Test minimal "hello world" OpenOrbis eboot packaged by same pipeline to isolate installer code vs packaging.

## 11. Local/CI build commands

### Tests (local)
```powershell
python -m unittest discover -s tests -v
```

### CI workflows
- `.github/workflows/release-v0.1.3.yml` - iOS IPA (no console packaging)
- `.github/workflows/console-pkg-v0.1.3.yml` - PRX/daemon/bootstrap tests + real PS4 PKG build + release publish

### Manual console packaging (requires OpenOrbis toolchain)
```bash
# Build PS4 eboot with OpenOrbis clang/lld + create-fself (see workflow for exact flags)
# Then:
python scripts/build_pkg.py \
  --assets build/pkg_assets \
  --manifest-template pkg_bootstrap/manifest.json \
  --staging build/pkg_staging \
  --gp4 build/pkg_staging/Jailpanion.gp4 \
  --output-dir dist \
  --pkg-name Jailpanion-bootstrap-v0.1.3.pkg \
  --pkgtool /path/to/PkgTool.Core
```

## 12. Safety rules

- No personal names/handles/private IPs/emails/tokens/certificates in repo.
- Do not replace old release assets unless explicitly requested; prefer a new version/release.
- Do not cancel running/queued IPA builds unless explicitly requested.
- Keep social bridge default OFF and UPnP default OFF.
