#!/usr/bin/env python3
"""Build a real fake-signed PS4 PKG for the Jailpanion bootstrap installer.

This creates a proper OpenOrbis/LibOrbisPkg GP4 project and invokes
PkgTool.Core pkg_build to produce a fake-signed .pkg with all files inside.

No signing keys or secrets are embedded; fake PKG signing is handled by
LibOrbisPkg (OpenOrbis). Requires PkgTool.Core from OpenOrbis toolchain.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
from pathlib import Path

VERSION = "0.1.3"
TITLE_ID = "JPBN00001"
CONTENT_ID = "IV0000-JPBN00001_00-JAILPANION000103"
TITLE = "Jailpanion Bootstrap"
APP_VER = "01.00"
PKG_VER = "1.00"


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build_manifest(assets_dir: Path, template: Path) -> dict:
    manifest = json.loads(template.read_text(encoding="utf-8"))
    manifest["version"] = VERSION
    for entry in manifest["assets"]:
        payload = assets_dir / entry["source"]
        if not payload.is_file():
            raise SystemExit(f"missing asset: {payload}")
        entry["sha256"] = sha256_file(payload)
    return manifest


def write_manifest(assets_dir: Path, template: Path) -> Path:
    manifest = build_manifest(assets_dir, template)
    out = assets_dir / "manifest.json"
    out.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return out


def gp4_xml(staging: Path) -> str:
    # Deterministic order: sce_sys, eboot, sce_module (if present), then payload files.
    files = []
    required = ["sce_sys/param.sfo", "sce_sys/icon0.png", "eboot.bin"]
    for name in required:
        p = staging / name
        if not p.is_file():
            raise SystemExit(f"missing required PKG file: {p}")
        files.append(name)

    # Optional but commonly required runtime modules (libc.prx, libSceFios2.prx).
    sce_module = staging / "sce_module"
    if sce_module.is_dir():
        for p in sorted(sce_module.glob("*.prx")):
            files.append(f"sce_module/{p.name}")
        for p in sorted(sce_module.glob("*.sprx")):
            files.append(f"sce_module/{p.name}")

    # Optional about dir contents (e.g. right.sprx) if present.
    about = staging / "sce_sys" / "about"
    if about.is_dir():
        for p in sorted(about.rglob("*")):
            if p.is_file():
                files.append(str(p.relative_to(staging)).replace("\\", "/"))

    # Payload files that the installer copies from /app0.
    for p in sorted(staging.glob("*")):
        if p.is_file() and p.name not in {"eboot.bin"}:
            files.append(p.name)

    # De-dupe while preserving order.
    deduped = []
    seen = set()
    for f in files:
        if f not in seen:
            seen.add(f)
            deduped.append(f)
    files = deduped

    def add_path(tree: dict, parts: list[str]) -> None:
        cur = tree
        for part in parts[:-1]:
            cur = cur.setdefault(part, {})
        cur.setdefault(parts[-1], None)  # file leaf

    tree: dict = {}
    for rel in files:
        add_path(tree, rel.replace("\\", "/").split("/"))

    def emit_dir(name: str, node: dict, indent: str) -> list[str]:
        out = [f"{indent}<dir targ_name=\"{name}\">"]
        # dirs first, then files
        for k in sorted(node.keys()):
            v = node[k]
            if isinstance(v, dict):
                out.extend(emit_dir(k, v, indent + "  "))
        for k in sorted(node.keys()):
            v = node[k]
            if v is None:
                out.append(f"{indent}  <file targ_name=\"{k}\"/>")
        out.append(f"{indent}</dir>")
        return out

    lines = [
        '<?xml version="1.0" encoding="utf-8" standalone="yes"?>',
        '<psproject fmt="gp4" version="1000">',
        '  <volume>',
        '    <volume_type>pkg_ps4_app</volume_type>',
        '    <volume_id>PS4VOLUME</volume_id>',
        '    <volume_ts>2027-01-01 00:00:00</volume_ts>',
        f'    <package content_id="{CONTENT_ID}" passcode="00000000000000000000000000000000"',
        f'             entitlement_key="00000000000000000000000000000000"/>',
        '  </volume>',
        '  <files img_no="0">',
    ]
    for rel in files:
        target = rel.replace("\\", "/")
        orig = str((staging / rel).resolve())
        lines.append(f'    <file targ_path="{target}" orig_path="{orig}"/>')
    lines += [
        '  </files>',
        '  <rootdir>',
    ]
    # root can contain both dirs and files
    for k in sorted(tree.keys()):
        v = tree[k]
        if isinstance(v, dict):
            lines.extend(emit_dir(k, v, "    "))
    for k in sorted(tree.keys()):
        v = tree[k]
        if v is None:
            lines.append(f'    <file targ_name="{k}"/>')
    lines += [
        '  </rootdir>',
        '</psproject>',
    ]
    return "\n".join(lines) + "\n"


def find_pkgtool(explicit: str | None) -> str:
    if explicit:
        return explicit
    for name in ("PkgTool.Core", "PkgTool.Core.exe", "PkgTool.exe"):
        found = shutil.which(name)
        if found:
            return found
    # Common locations inside extracted OpenOrbis toolchain.
    for candidate in [
        "PkgTool.Core",
        "bin/PkgTool.Core",
        "bin/linux/PkgTool.Core",
        "tools/PkgTool.Core",
    ]:
        if Path(candidate).is_file():
            return candidate
    raise SystemExit("PkgTool.Core not found; provide --pkgtool or install OpenOrbis toolchain")


def run_pkgtool(pkgtool: str, args: list[str], check: bool = True) -> subprocess.CompletedProcess:
    cmd = [pkgtool] + args
    # If it's a .dll, run with dotnet.
    if pkgtool.endswith(".dll"):
        cmd = ["dotnet", pkgtool] + args
    print("+", " ".join(cmd))
    return subprocess.run(cmd, check=check)


def ensure_param_sfo(pkgtool: str, staging: Path) -> None:
    sfo = staging / "sce_sys" / "param.sfo"
    sfo.parent.mkdir(parents=True, exist_ok=True)
    if sfo.exists():
        return
    # Create minimal param.sfo using PkgTool.Core.
    run_pkgtool(pkgtool, ["sfo_new", str(sfo)])
    # Required/common entries for a PS4 app PKG.
    entries = [
        ("APP_TYPE", "--type", "integer", "--maxsize", "4", "--value", "1"),
        ("APP_VER", "--type", "utf8", "--maxsize", "8", "--value", APP_VER),
        ("ATTRIBUTE", "--type", "integer", "--maxsize", "4", "--value", "0"),
        ("CATEGORY", "--type", "utf8", "--maxsize", "4", "--value", "gd"),
        ("CONTENT_ID", "--type", "utf8", "--maxsize", "48", "--value", CONTENT_ID),
        ("DOWNLOAD_DATA_SIZE", "--type", "integer", "--maxsize", "4", "--value", "0"),
        ("FORMAT", "--type", "utf8", "--maxsize", "4", "--value", "obs"),
        ("MASTER_VERSION", "--type", "utf8", "--maxsize", "8", "--value", PKG_VER),
        ("PARENTAL_LEVEL", "--type", "integer", "--maxsize", "4", "--value", "1"),
        ("SYSTEM_VER", "--type", "integer", "--maxsize", "4", "--value", "0"),
        ("TITLE", "--type", "utf8", "--maxsize", "128", "--value", TITLE),
        ("TITLE_ID", "--type", "utf8", "--maxsize", "12", "--value", TITLE_ID),
        ("VERSION", "--type", "utf8", "--maxsize", "8", "--value", PKG_VER),
    ]
    for name, *kv in entries:
        # CLI: sfo_setentry [--value ...] [--type ...] [--maxsize ...] <param.sfo> <entry_name>
        run_pkgtool(pkgtool, ["sfo_setentry"] + kv + [str(sfo), name])


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--assets", type=Path, required=True,
                        help="Directory containing payload files (elf/prx/config/icon0.png)")
    parser.add_argument("--manifest-template", type=Path, required=True)
    parser.add_argument("--staging", type=Path, required=True,
                        help="PKG staging dir containing eboot.bin and sce_sys/")
    parser.add_argument("--gp4", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--pkg-name", default="Jailpanion-bootstrap-v0.1.3.pkg")
    parser.add_argument("--pkgtool", default=None)
    args = parser.parse_args()

    args.output_dir.mkdir(parents=True, exist_ok=True)
    args.staging.mkdir(parents=True, exist_ok=True)
    (args.staging / "sce_sys").mkdir(parents=True, exist_ok=True)

    # Update manifest with real digests and place into staging (inside PKG).
    manifest_path = write_manifest(args.assets, args.manifest_template)
    # Copy payload assets into staging so they are inside the PKG.
    for entry in json.loads(manifest_path.read_text(encoding="utf-8"))["assets"]:
        src = args.assets / entry["source"]
        dst = args.staging / entry["source"]
        if src.resolve() != dst.resolve():
            shutil.copy2(src, dst)
    shutil.copy2(manifest_path, args.staging / "manifest.json")

    # Ensure icon0.png exists in sce_sys (package icon) and as payload.
    icon = args.assets / "icon0.png"
    sce_icon = args.staging / "sce_sys" / "icon0.png"
    if icon.is_file() and not sce_icon.exists():
        shutil.copy2(icon, sce_icon)

    pkgtool = find_pkgtool(args.pkgtool)
    ensure_param_sfo(pkgtool, args.staging)

    # Write GP4.
    args.gp4.parent.mkdir(parents=True, exist_ok=True)
    args.gp4.write_text(gp4_xml(args.staging), encoding="utf-8")
    print(f"Wrote GP4: {args.gp4}")

    # Build fake-signed PKG.
    run_pkgtool(pkgtool, ["pkg_build", str(args.gp4), str(args.output_dir)])

    # PkgTool.Core names output by content id.
    produced = args.output_dir / f"{CONTENT_ID}.pkg"
    if not produced.is_file():
        # Fallback: find any .pkg
        pkgs = sorted(args.output_dir.glob("*.pkg"))
        if not pkgs:
            raise SystemExit(f"PkgTool.Core did not produce a .pkg in {args.output_dir}")
        produced = pkgs[0]

    final = args.output_dir / args.pkg_name
    if produced.resolve() != final.resolve():
        shutil.copy2(produced, final)
    size = final.stat().st_size
    print(f"PKG built: {final} ({size} bytes)")
    # Basic sanity: PKG files start with CNT magic "\x7FCNT".
    with final.open("rb") as f:
        magic = f.read(4)
    if magic != b"\x7fCNT":
        raise SystemExit(f"output is not a valid PS4 PKG (magic={magic!r})")
    print("PKG magic OK (\\x7fCNT)")


if __name__ == "__main__":
    main()
