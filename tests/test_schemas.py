"""JSON schema validation for configuration, state, manifest and DM fixtures."""
from __future__ import annotations

import json
import unittest
from pathlib import Path

try:
    import jsonschema
except ImportError as exc:  # pragma: no cover
    raise SystemExit("install python 'jsonschema' to run schema validation") from exc

ROOT = Path(__file__).resolve().parents[1]
SCHEMAS = ROOT / "schemas"
FIXTURES = ROOT / "ios_app" / "Fixtures"

PAIRS = [
    ("state.schema.json", FIXTURES / "state.json"),
    ("config.schema.json", ROOT / "pkg_bootstrap" / "assets" / "config.json"),
    ("manifest.schema.json", ROOT / "pkg_bootstrap" / "manifest.json"),
    ("dms.schema.json", FIXTURES / "dms.json"),
]


class SchemaTests(unittest.TestCase):
    def test_fixtures_validate_against_schemas(self):
        for schema_name, fixture in PAIRS:
            with self.subTest(schema=schema_name, fixture=fixture.name):
                schema = json.loads((SCHEMAS / schema_name).read_text(encoding="utf-8"))
                data = json.loads(fixture.read_text(encoding="utf-8"))
                jsonschema.validate(instance=data, schema=schema)

    def test_defaults_safety(self):
        cfg = json.loads((ROOT / "pkg_bootstrap" / "assets" / "config.json").read_text(encoding="utf-8"))
        self.assertEqual(cfg["port"], 49026)
        self.assertFalse(cfg["udp_enabled"])
        self.assertFalse(cfg["upnp"]["enabled"])
        self.assertFalse(cfg["social"]["enabled"])
        self.assertTrue(cfg["social"]["require_dm_only"])
        self.assertEqual(cfg["pairing"]["hmac_algorithm"], "HMAC-SHA256")


if __name__ == "__main__":
    unittest.main()
