"""Tests for scripts/next_tag.py.

Run from the repo root: python3 -m unittest discover -s scripts -p 'test_*.py' -v
"""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPTS))

import next_tag  # noqa: E402

NEXT_TAG = SCRIPTS / "next_tag.py"


class NextRcTagTest(unittest.TestCase):
    def test_first_rc(self):
        self.assertEqual(next_tag.next_rc_tag("1.0.0", []), "v1.0.0-RC.1")

    def test_rc_numbers_compared_numerically(self):
        self.assertEqual(next_tag.next_rc_tag("1.0.0", ["v1.0.0-RC.9", "v1.0.0-RC.10"]), "v1.0.0-RC.11")

    def test_other_versions_and_releases_ignored(self):
        self.assertEqual(next_tag.next_rc_tag("1.0.0", ["v0.9.0-RC.4", "v0.9.0", "v1.1.0-RC.1"]), "v1.0.0-RC.1")

    def test_refused_once_version_is_released(self):
        # VERSION wasn't bumped after the release cut (CLAUDE.md § Release workflow, step 4).
        with self.assertRaises(ValueError) as caught:
            next_tag.next_rc_tag("1.0.0", ["v1.0.0-RC.3", "v1.0.0"])
        self.assertIn("v1.0.0", str(caught.exception))
        self.assertIn("VERSION", str(caught.exception))

    def test_malformed_base_versions_rejected(self):
        for base in ("1.0", "1.0.0-RC.1", ""):
            with self.subTest(base=base), self.assertRaises(ValueError):
                next_tag.next_rc_tag(base, [])


class NextReleaseTagTest(unittest.TestCase):
    def test_first_release_ignores_rcs(self):
        self.assertEqual(next_tag.next_release_tag("release/rel_1.0", "1.0.0", ["v1.0.0-RC.3"]), "v1.0.0")

    def test_patch_after_existing_releases(self):
        self.assertEqual(
            next_tag.next_release_tag("release/rel_1.0", "1.0.0", ["v1.0.0", "v1.0.1", "v1.0.0-RC.3"]), "v1.0.2"
        )

    def test_patch_numbers_compared_numerically(self):
        self.assertEqual(next_tag.next_release_tag("release/rel_1.0", "1.0.0", ["v1.0.9", "v1.0.10"]), "v1.0.11")

    def test_other_minor_versions_ignored(self):
        self.assertEqual(next_tag.next_release_tag("release/rel_1.1", "1.1.0", ["v1.10.0", "v1.0.4"]), "v1.1.0")

    def test_malformed_branches_rejected(self):
        for branch in ("release/rel_1.0.1", "release/rel_x", "main"):
            with self.subTest(branch=branch), self.assertRaises(ValueError):
                next_tag.next_release_tag(branch, "1.0.0", [])

    def test_branch_must_match_version(self):
        # A typo in the branch name must not publish a release VERSION never said.
        with self.assertRaises(ValueError) as caught:
            next_tag.next_release_tag("release/rel_1.1", "1.0.0", [])
        self.assertIn("release/rel_1.0", str(caught.exception))

    def test_only_major_and_minor_compared(self):
        self.assertEqual(next_tag.next_release_tag("release/rel_1.0", "1.0.3", ["v1.0.0"]), "v1.0.1")

    def test_malformed_versions_rejected(self):
        for base in ("1.0", "1.0.0-RC.1", ""):
            with self.subTest(base=base), self.assertRaises(ValueError):
                next_tag.next_release_tag("release/rel_1.0", base, [])


class CliTest(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name).resolve()
        self.dir = self.root / "repo"
        self.dir.mkdir()
        self.env = dict(os.environ)
        self.env.update(
            GIT_AUTHOR_NAME="test",
            GIT_AUTHOR_EMAIL="test@example.com",
            GIT_COMMITTER_NAME="test",
            GIT_COMMITTER_EMAIL="test@example.com",
            GIT_CONFIG_GLOBAL=os.devnull,
            GIT_CONFIG_NOSYSTEM="1",
            GIT_CEILING_DIRECTORIES=str(self.root),
        )
        (self.dir / "VERSION").write_text("1.0.0\n")
        for args in (["init", "-q", "-b", "main"], ["commit", "-q", "--allow-empty", "-m", "c"]):
            subprocess.run(["git", "-C", str(self.dir), *args], env=self.env, check=True, capture_output=True)

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def cli(self, *args: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, str(NEXT_TAG), "--repo", str(self.dir), *args],
            env=self.env,
            capture_output=True,
            text=True,
        )

    def test_rc_prints_first_tag(self):
        result = self.cli("rc")
        self.assertEqual((result.returncode, result.stdout), (0, "v1.0.0-RC.1\n"), result.stderr)

    def test_rc_counts_existing_tags(self):
        subprocess.run(["git", "-C", str(self.dir), "tag", "v1.0.0-RC.1"], env=self.env, check=True)
        self.assertEqual(self.cli("rc").stdout, "v1.0.0-RC.2\n")

    def test_rc_with_crlf_version(self):
        (self.dir / "VERSION").write_bytes(b"1.0.0\r\n")
        self.assertEqual(self.cli("rc").stdout, "v1.0.0-RC.1\n")

    def test_rc_with_byte_order_mark(self):
        (self.dir / "VERSION").write_bytes(b"\xef\xbb\xbf1.0.0\n")
        result = self.cli("rc")
        self.assertEqual((result.returncode, result.stdout), (0, "v1.0.0-RC.1\n"), result.stderr)

    def test_rc_after_release_exits_2(self):
        subprocess.run(["git", "-C", str(self.dir), "tag", "v1.0.0"], env=self.env, check=True)
        result = self.cli("rc")
        self.assertEqual((result.returncode, result.stdout), (2, ""))
        self.assertIn("v1.0.0", result.stderr)

    def test_release_prints_first_tag(self):
        result = self.cli("release", "release/rel_1.0")
        self.assertEqual((result.returncode, result.stdout), (0, "v1.0.0\n"), result.stderr)

    def test_release_branch_not_matching_version_exits_2(self):
        result = self.cli("release", "release/rel_1.1")
        self.assertEqual((result.returncode, result.stdout), (2, ""))
        self.assertIn("release/rel_1.0", result.stderr)

    def test_release_missing_version_exits_2(self):
        (self.dir / "VERSION").unlink()
        result = self.cli("release", "release/rel_1.0")
        self.assertEqual((result.returncode, result.stdout), (2, ""))
        self.assertIn("VERSION", result.stderr)

    def test_malformed_branch_exits_2(self):
        result = self.cli("release", "release/rel_x")
        self.assertEqual((result.returncode, result.stdout), (2, ""))
        self.assertIn("release/rel_x", result.stderr)

    def test_malformed_version_exits_2(self):
        (self.dir / "VERSION").write_text("1.0\n")
        result = self.cli("rc")
        self.assertEqual((result.returncode, result.stdout), (2, ""))
        self.assertIn("1.0", result.stderr)

    def test_missing_version_exits_2(self):
        (self.dir / "VERSION").unlink()
        result = self.cli("rc")
        self.assertEqual((result.returncode, result.stdout), (2, ""))
        self.assertIn("VERSION", result.stderr)


if __name__ == "__main__":
    unittest.main()
