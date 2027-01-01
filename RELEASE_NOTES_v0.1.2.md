# Jailpanion v0.1.2

Patch release: attempts to fix PS4 bootstrap `CE-30008-1` (boot/eboot packaging) and keeps FTP-visible installer logging.

## Included

- **Bootstrap PS4 installer PKG** (`Jailpanion-bootstrap-v0.1.2.pkg`) - real fake-signed PS4 package built with OpenOrbis/LibOrbisPkg (`PkgTool.Core`). Contains the payloads inside the PKG and installs them after explicit on-console confirmation (SHA-256 manifest verification, atomic `plugins.ini` backup/update, daemon handoff).
- **iOS app IPA** (`Jailpanion-unsigned-v0.1.2.ipa`) - unsigned SwiftUI iOS 26+ client (install/sign with your own tooling).

## Notes

- Matches OpenOrbis sample link order for the PS4 eboot (`crt1.o` placement) to address `CE-30008-1` on launch.
- Adds bootstrap install log for FTP debugging: `/data/jailpanion/bootstrap.log` (fallbacks: `/user/data/jailpanion-bootstrap.log`, USB). If the app fails before `main()` (e.g. `CE-30008-1`), no log may be created.

## Safety / compatibility

- PS4 compatibility is broad by design (no firmware hardcode). **Only PS4 firmware 13.52 has been tested (one matte fat PS4).** Other versions are untested/not guaranteed.
- UPnP is OFF by default. No fake success on failure/CGNAT/double NAT.
- Social/Messaging bridge is OFF by default with zero external traffic until enabled.
- No personal names, handles, private IPs, emails, certificates, or tokens are included in repo/release content.

## Install

1. Install/sign `Jailpanion-unsigned-v0.1.2.ipa` with your own iOS signing workflow.
2. Copy `Jailpanion-bootstrap-v0.1.2.pkg` to USB and install on a jailbroken GoldHEN PS4 (Package Installer).
3. Run the Jailpanion Bootstrap app; confirm install when prompted.
4. Pair the iOS app to the console daemon using the local pairing token.

