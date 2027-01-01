# Jailpanion v0.1.0

First public release of the Jailpanion open-source monorepo.

## Included

- **Bootstrap PS4 installer PKG** (`Jailpanion-bootstrap-v0.1.0.pkg`) - real fake-signed PS4 package built with OpenOrbis/LibOrbisPkg (`PkgTool.Core`). Contains the payloads inside the PKG and installs them after explicit on-console confirmation (SHA-256 manifest verification, atomic `plugins.ini` backup/update, daemon handoff).
- **iOS app IPA** (`Jailpanion-unsigned-v0.1.0.ipa`) - unsigned SwiftUI iOS 26+ client (install/sign with your own tooling).

## Safety / compatibility

- PS4 compatibility is broad by design (no firmware hardcode). **Only PS4 firmware 13.52 has been tested (one matte fat PS4).** Other versions are untested/not guaranteed.
- UPnP is OFF by default. No fake success on failure/CGNAT/double NAT.
- Social/Messaging bridge is OFF by default with zero external traffic until enabled.
- No personal names, handles, private IPs, emails, certificates, or tokens are included in repo/release content.

## Install

1. Install/sign `Jailpanion-unsigned-v0.1.0.ipa` with your own iOS signing workflow.
2. Copy `Jailpanion-bootstrap-v0.1.0.pkg` to USB and install on a jailbroken GoldHEN PS4 (Package Installer).
3. Run the Jailpanion Bootstrap app; confirm install when prompted.
4. Pair the iOS app to the console daemon using the local pairing token.
