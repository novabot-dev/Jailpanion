#!/usr/bin/env python3
"""Deterministic fPKG payload packer for Jailpanion v0.1.0.

Bundles jailpaniond.elf, jailpanion_status.prx, config.json, manifest.json,
and icon0.png. Manifest digests are computed from the real build outputs.

If a local gengp4 tool and user-supplied signing keys are provided via
--gengp4 and --keys-dir, the script delegates to that tool; no keys or
certificates are ever embedded in this repository.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import subprocess
from pathlib import Path

VERSION = "0.1.0"
TITLE_ID = "JPBN00001"
MAGIC = b"JPFPKG01"


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def build_manifest(assets_dir: Path, template: Path) -> dict:
    manifest = json.loads(template.read_text(encoding="utf-8"))
    manifest["version"] = VERSION
    for entry in manifest["assets"]:
        payload = assets_dir / entry["source"]
        if not payload.is_file():
            raise SystemExit(f"missing asset: {payload}")
        entry["sha256"] = sha256_bytes(payload.read_bytes())
    (assets_dir / "manifest.json").write_text(
        json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8"
    )
    return manifest


def pack_container(assets_dir: Path, output: Path, manifest: dict) -> None:
    names = [entry["source"] for entry in manifest["assets"]] + ["manifest.json"]
    payloads = [(name, (assets_dir / name).read_bytes()) for name in names]

    header = bytearray()
    header += MAGIC
    header += struct.pack(">I", 1)  # container format version
    header += TITLE_ID.encode("ascii")
    header += VERSION.encode("ascii").ljust(16, b"\0")
    header += struct.pack(">I", len(payloads))
    entry_size = 2 + 64 + 32 + 4 + 4  # name_len + name + sha256 + offset + size
    offset = len(header) + sum(entry_size + len(data) for _, data in payloads)

    table = bytearray()
    body = bytearray()
    for name, data in payloads:
        raw_name = name.encode("utf-8")
        table += struct.pack(">H", len(raw_name)) + raw_name.ljust(64, b"\0")
        table += bytes.fromhex(sha256_bytes(data))
        table += struct.pack(">II", offset, len(data))
        body += data
        offset += len(data)

    blob = bytes(header) + bytes(table) + bytes(body)
    digest = bytes.fromhex(sha256_bytes(blob))
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(blob + digest)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--assets-dir", type=Path, required=True)
    parser.add_argument("--manifest-template", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--gengp4", type=str, default="")
    parser.add_argument("--keys-dir", type=Path, default=None)
    args = parser.parse_args()

    manifest = build_manifest(args.assets_dir, args.manifest_template)
    if args.gengp4:
        if args.keys_dir is None:
            raise SystemExit("--keys-dir is required when using --gengp4 (keys are never embedded)")
        cmd = [
            args.gengp4,
            "--title-id", TITLE_ID,
            "--version", VERSION,
            "--content", str(args.assets_dir),
            "--keys", str(args.keys_dir),
            "--out", str(args.output),
        ]
        subprocess.run(cmd, check=True)
    else:
        pack_container(args.assets_dir, args.output, manifest)
    print(f"fPKG written: {args.output} (sha256={sha256_bytes(args.output.read_bytes())})")


if __name__ == "__main__":
    main()
