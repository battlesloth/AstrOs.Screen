"""Tests for scripts/version_gen.py.

Run from the repo root: python3 -m unittest discover -s scripts -p 'test_*.py' -v
"""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPTS))

import version_gen  # noqa: E402

VERSION_GEN = SCRIPTS / "version_gen.py"


def isolated_git_env(ceiling: Path) -> dict[str, str]:
    """An environment where git ignores the host's config and never searches above `ceiling`."""
    env = dict(os.environ)
    env.update(
        GIT_AUTHOR_NAME="test",
        GIT_AUTHOR_EMAIL="test@example.com",
        GIT_COMMITTER_NAME="test",
        GIT_COMMITTER_EMAIL="test@example.com",
        GIT_CONFIG_GLOBAL=os.devnull,
        GIT_CONFIG_NOSYSTEM="1",
        GIT_CEILING_DIRECTORIES=str(ceiling),
    )
    return env


class TempDir(unittest.TestCase):
    """Base: a temp directory with a VERSION file, optionally a git repo."""

    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name).resolve()
        self.dir = self.root / "project"
        self.dir.mkdir()
        self.env = isolated_git_env(self.root)
        (self.dir / "VERSION").write_text("1.0.0\n")

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def git(self, *args: str) -> str:
        return subprocess.run(
            ["git", "-C", str(self.dir), *args], env=self.env, check=True, capture_output=True, text=True
        ).stdout.strip()

    def make_repo(self, commits: int) -> None:
        self.git("init", "-q", "-b", "main")
        for i in range(commits):
            self.git("commit", "-q", "--allow-empty", "-m", f"commit {i}")

    def cli(self, *args: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, str(VERSION_GEN), "--repo", str(self.dir), *args],
            env=self.env,
            capture_output=True,
            text=True,
        )

    def deps(self) -> list[Path]:
        result = self.cli("--deps")
        self.assertEqual(result.returncode, 0, result.stderr)
        return [Path(line) for line in result.stdout.splitlines()]


class ResolveVersionTest(unittest.TestCase):
    def test_on_release_tag(self):
        self.assertEqual(version_gen.resolve_version("1.0.0", ["v1.0.0"], 5), "1.0.0")

    def test_on_rc_tag(self):
        self.assertEqual(version_gen.resolve_version("1.0.0", ["v1.0.0-RC.3"], 5), "1.0.0-RC.3")

    def test_release_beats_rc_on_same_commit(self):
        # A release branch cut at an RC-tagged commit: the release binary must say 1.0.0.
        self.assertEqual(version_gen.resolve_version("1.0.0", ["v1.0.0-RC.3", "v1.0.0"], 9), "1.0.0")

    def test_highest_rc_compared_numerically(self):
        self.assertEqual(version_gen.resolve_version("1.0.0", ["v1.0.0-RC.2", "v1.0.0-RC.10"], 9), "1.0.0-RC.10")

    def test_off_tag_counts_all_commits(self):
        self.assertEqual(version_gen.resolve_version("1.0.0", [], 42), "1.0.0-dev.42")

    def test_non_version_tags_ignored(self):
        self.assertEqual(version_gen.resolve_version("1.0.0", ["v.0.3.0", "test", "v1.0"], 7), "1.0.0-dev.7")

    def test_git_failed_falls_back_to_dev_0(self):
        self.assertEqual(version_gen.resolve_version("1.0.0", [], None), "1.0.0-dev.0")


class ValidateBaseVersionTest(unittest.TestCase):
    def test_x_y_z_accepted(self):
        for base in ("1.0.0", "10.20.30", "0.0.1"):
            with self.subTest(base=base):
                version_gen.validate_base_version(base)

    def test_anything_else_rejected(self):
        # T-002 tolerated an -RC.N suffix; next_tag.py rc never did, so a bad bump would surface only at the RC.
        for base in ("1.0", "1.1.0-RC.2", "1.1.0-rc.2", "", "v1.0.0", "1.0.0.0", "1.0.x", "\uff11.0.0"):
            with self.subTest(base=base), self.assertRaises(ValueError):
                version_gen.validate_base_version(base)

    def test_error_names_the_value(self):
        with self.assertRaises(ValueError) as caught:
            version_gen.validate_base_version("1.0")
        self.assertIn("'1.0'", str(caught.exception))


class ReadBaseVersionTest(TempDir):
    def test_crlf_and_whitespace_stripped(self):
        (self.dir / "VERSION").write_bytes(b" 1.0.0\r\n")
        self.assertEqual(version_gen.read_base_version(self.dir / "VERSION"), "1.0.0")

    def test_byte_order_mark_dropped(self):
        (self.dir / "VERSION").write_bytes(b"\xef\xbb\xbf1.0.0\r\n")
        self.assertEqual(version_gen.read_base_version(self.dir / "VERSION"), "1.0.0")


class CliTest(TempDir):
    def test_counts_commits(self):
        self.make_repo(3)
        result = self.cli()
        self.assertEqual((result.returncode, result.stdout), (0, "1.0.0-dev.3\n"), result.stderr)

    def test_detached_head(self):
        self.make_repo(3)
        self.git("checkout", "-q", "--detach", "HEAD~1")
        self.assertEqual(self.cli().stdout, "1.0.0-dev.2\n")

    def test_on_annotated_rc_tag(self):
        self.make_repo(2)
        self.git("tag", "-a", "v1.0.0-RC.1", "-m", "RC build")
        self.assertEqual(self.cli().stdout, "1.0.0-RC.1\n")

    def test_not_a_repo_falls_back_with_exit_3(self):
        result = self.cli()
        self.assertEqual((result.returncode, result.stdout), (3, "1.0.0-dev.0\n"))
        self.assertIn("git", result.stderr)

    def test_malformed_version_exits_2(self):
        self.make_repo(1)
        (self.dir / "VERSION").write_text("1.0\n")
        result = self.cli()
        self.assertEqual((result.returncode, result.stdout), (2, ""))
        self.assertIn("'1.0'", result.stderr)

    def test_rc_suffix_in_version_exits_2(self):
        self.make_repo(1)
        (self.dir / "VERSION").write_text("1.1.0-RC.2\n")
        self.assertEqual(self.cli().returncode, 2)

    def test_malformed_version_without_git_exits_2_not_3(self):
        (self.dir / "VERSION").write_text("1.0\n")
        result = self.cli()
        self.assertEqual((result.returncode, result.stdout), (2, ""))

    def test_undecodable_version_exits_2(self):
        self.make_repo(1)
        (self.dir / "VERSION").write_bytes(b"\xff\xfe1.0.0\n")
        result = self.cli()
        self.assertEqual((result.returncode, result.stdout), (2, ""))
        self.assertIn("VERSION", result.stderr)

    def test_byte_order_mark_version(self):
        self.make_repo(1)
        (self.dir / "VERSION").write_bytes(b"\xef\xbb\xbf1.0.0\n")
        result = self.cli()
        self.assertEqual((result.returncode, result.stdout), (0, "1.0.0-dev.1\n"), result.stderr)

    def test_missing_version_file_counts_as_0_0_0(self):
        self.make_repo(1)
        (self.dir / "VERSION").unlink()
        result = self.cli()
        self.assertEqual((result.returncode, result.stdout), (0, "0.0.0-dev.1\n"))
        self.assertIn("VERSION", result.stderr)


class DepsTest(TempDir):
    def test_on_branch_lists_version_head_and_branch_ref(self):
        self.make_repo(1)
        git_dir = self.dir / ".git"
        self.assertEqual(
            set(self.deps()), {self.dir / "VERSION", git_dir / "HEAD", git_dir / "refs" / "heads" / "main"}
        )

    def test_after_pack_refs_lists_packed_refs_and_only_existing_paths(self):
        self.make_repo(1)
        self.git("pack-refs", "--all")
        deps = self.deps()
        self.assertIn(self.dir / ".git" / "packed-refs", deps)
        self.assertNotIn(self.dir / ".git" / "refs" / "heads" / "main", deps)
        for path in deps:
            self.assertTrue(path.exists(), path)

    def test_commit_after_pack_refs_touches_a_listed_path(self):
        # After `git gc`, the branch ref lives only in packed-refs. The next commit writes a new
        # loose ref and leaves packed-refs and HEAD alone; configure must still re-run, so some
        # listed path has to change. (Ninja compares each path's mtime with build.ninja's.)
        self.make_repo(1)
        self.git("pack-refs", "--all")
        before = {p: p.stat().st_mtime_ns for p in self.deps()}
        time.sleep(0.05)  # past the filesystem's timestamp granularity
        self.git("commit", "-q", "--allow-empty", "-m", "after gc")
        changed = [p for p, mtime in before.items() if p.stat().st_mtime_ns > mtime]
        self.assertTrue(changed, f"no listed path changed: {sorted(before)}")

    def test_detached_head_lists_head_and_no_branch_ref(self):
        self.make_repo(2)
        self.git("checkout", "-q", "--detach", "HEAD~1")
        deps = self.deps()
        self.assertIn(self.dir / ".git" / "HEAD", deps)
        self.assertFalse(any("refs/heads" in str(p) for p in deps), deps)

    def test_malformed_version_still_lists_deps(self):
        self.make_repo(1)
        (self.dir / "VERSION").write_text("1.0\n")
        self.assertIn(self.dir / "VERSION", self.deps())

    def test_not_a_repo_lists_only_version(self):
        self.assertEqual(self.deps(), [self.dir / "VERSION"])


if __name__ == "__main__":
    unittest.main()
