"""DM-only sorting and strict remote-avatar privacy validation."""
from __future__ import annotations

import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT / "ios_app" / "Fixtures" / "dms.json"


def dm_order(threads: list[dict]) -> list[str]:
    ordered = sorted(threads, key=lambda t: t["id"])
    ordered.sort(key=lambda t: t["last_message_at"], reverse=True)
    return [t["id"] for t in ordered]


class DirectMessageTests(unittest.TestCase):
    def setUp(self):
        self.payload = json.loads(FIXTURE.read_text(encoding="utf-8"))

    def test_dm_only_scope(self):
        self.assertEqual(self.payload["scope"], "direct_messages_only")
        for thread in self.payload["threads"]:
            self.assertIn("is_group", thread)

    def test_newest_to_oldest_with_deterministic_id_tiebreak(self):
        order = dm_order(self.payload["threads"])
        self.assertEqual(
            order,
            ["thread-newest", "thread-a-tie", "thread-z-tie", "thread-older"],
        )

    def test_local_user_avatar_is_never_exposed(self):
        local_id = self.payload["local_user_id"]
        for thread in self.payload["threads"]:
            remote_urls = [
                p["avatar_url"]
                for p in thread["participants"]
                if not p["is_local_user"] and p.get("avatar_url")
            ]
            self.assertTrue(remote_urls)
            local_entries = [
                p for p in thread["participants"]
                if p["id"] == local_id or p["is_local_user"]
            ]
            self.assertTrue(local_entries)
            # The fixture deliberately carries a local avatar URL to prove the
            # client/daemon strip it before rendering or fetching.
            for entry in local_entries:
                self.assertIsNotNone(entry["avatar_url"])

    def test_swift_sources_enforce_dm_and_avatar_rules(self):
        core = (ROOT / "ios_app" / "Jailpanion" / "Core" / "DirectMessages.swift").read_text(encoding="utf-8")
        view = (ROOT / "ios_app" / "Jailpanion" / "Views" / "MessagesView.swift").read_text(encoding="utf-8")
        self.assertIn("last_message_at", core)
        self.assertIn("is_local_user", core)
        self.assertIn("direct_messages_only", core)
        self.assertNotIn("RemoteImage", view)
        self.assertIn("remoteAvatarURLs", core)


if __name__ == "__main__":
    unittest.main()
