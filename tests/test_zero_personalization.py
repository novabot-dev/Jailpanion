"""Repository-wide zero-personalization and brand-safety validation."""
from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TEXT_SUFFIXES = {
    ".c", ".h", ".cpp", ".hpp", ".swift", ".py", ".sh", ".yml", ".yaml",
    ".json", ".svg", ".md", ".plist", ".pbxproj", ".json5", ".txt",
    ".gitignore", ".gitattributes",
}
SKIP_FILES = {"LICENSE", "VERSION"}
FORBIDDEN_BRANDS = ["son" + "y", "play" + "station", "ps" + "n", "ps" + " app"]
PRIVATE_IP_RE = re.compile(
    r"\b(?:10\.\d{1,3}\.\d{1,3}\.\d{1,3}"
    r"|172\.(?:1[6-9]|2\d|3[01])\.\d{1,3}\.\d{1,3}"
    r"|192\.168\.\d{1,3}\.\d{1,3}"
    r"|169\.254\.\d{1,3}\.\d{1,3}"
    r"|100\.(?:6[4-9]|[7-9]\d|1[01]\d|12[0-7])\.\d{1,3}\.\d{1,3})\b"
)
EMAIL_RE = re.compile(
    r"(?<![A-Za-z0-9._%+-])[A-Za-z][A-Za-z0-9._%+-]*@[A-Za-z][A-Za-z0-9.-]*\.[A-Za-z]{2,}\b"
)
LOCAL_PATH_RE = re.compile(r"(?:[A-Za-z]:\\Users\\|/Users/|/home/)[A-Za-z0-9._-]+")
CERT_RE = re.compile(r"-----BEGIN (?:CERTIFICATE|PRIVATE KEY|RSA PRIVATE KEY)-----")
HEX_SECRET_RE = re.compile(r"\b[0-9a-fA-F]{40,}\b")
SWIFT_ATTRS = {
    "main", "State", "Binding", "Published", "Environment", "Observable",
    "ObservedObject", "StateObject", "AppStorage", "ViewBuilder", "available",
    "escaping", "Sendable", "MainActor", "objc", "discardableResult",
    "inlinable", "inline", "preconcurrency", "retroactive", "unknown",
    "FocusState", "Namespace", "GestureState", "SceneBuilder", "testable",
    "v1", "v2", "v3", "v4", "v5", "v6", "v7", "executable_path",
}


def text_files():
    for path in sorted(ROOT.rglob("*")):
        if not path.is_file():
            continue
        if ".git" in path.parts or "build" in path.parts or "DerivedData" in path.parts:
            continue
        if path.suffix.lower() in TEXT_SUFFIXES and path.name not in SKIP_FILES:
            yield path


class ZeroPersonalizationTests(unittest.TestCase):
    def test_no_forbidden_brands_anywhere(self):
        offenders = []
        for path in text_files():
            text = path.read_text(encoding="utf-8", errors="ignore").lower()
            for brand in FORBIDDEN_BRANDS:
                if brand in text:
                    offenders.append(f"{path.relative_to(ROOT)}: {brand}")
        self.assertEqual(offenders, [], "forbidden brand references found: " + ", ".join(offenders))

    def test_no_private_ips_or_personal_local_paths(self):
        offenders = []
        for path in text_files():
            text = path.read_text(encoding="utf-8", errors="ignore")
            if PRIVATE_IP_RE.search(text):
                offenders.append(f"{path.relative_to(ROOT)}: private IP")
            if LOCAL_PATH_RE.search(text):
                offenders.append(f"{path.relative_to(ROOT)}: personal local path")
        self.assertEqual(offenders, [], "personalization found: " + ", ".join(offenders))

    def test_no_emails_certificates_or_tokens(self):
        offenders = []
        for path in text_files():
            text = path.read_text(encoding="utf-8", errors="ignore")
            if EMAIL_RE.search(text):
                offenders.append(f"{path.relative_to(ROOT)}: email")
            if CERT_RE.search(text):
                offenders.append(f"{path.relative_to(ROOT)}: certificate")
            for match in HEX_SECRET_RE.findall(text):
                if set(match) != {"0"}:
                    offenders.append(f"{path.relative_to(ROOT)}: hex token/digest literal")
        self.assertEqual(offenders, [], "secrets found: " + ", ".join(offenders))

    def test_no_personal_handles(self):
        offenders = []
        handle_re = re.compile(r"@([A-Za-z][A-Za-z0-9_]*)")
        for path in text_files():
            text = path.read_text(encoding="utf-8", errors="ignore")
            for handle in handle_re.findall(text):
                if handle not in SWIFT_ATTRS:
                    offenders.append(f"{path.relative_to(ROOT)}: @{handle}")
        self.assertEqual(offenders, [], "personal handles found: " + ", ".join(offenders))

    def test_version_is_0_1_0(self):
        self.assertEqual((ROOT / "VERSION").read_text(encoding="utf-8").strip(), "0.1.0")
        self.assertIn("v0.1.0", (ROOT / ".github/workflows/release-v0.1.0.yml").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
