"""Tests for scripts/check-format.sh. Skipped when no clang-format is found.

Run from the repo root: python3 -m unittest discover -s scripts -p 'test_*.py' -v
"""

from __future__ import annotations

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parent
REPO = SCRIPTS.parent
CHECK_FORMAT = SCRIPTS / "check-format.sh"

CLEAN_CPP = "int add(int a, int b)\n{\n    return a + b;\n}\n"
MESSY_CPP = "int add(int a,int b){return a+b;}\n"


def find_clang_format() -> str | None:
    for candidate in (os.environ.get("CLANG_FORMAT"), shutil.which("clang-format")):
        if candidate:
            return candidate
    fallback = Path.home() / ".platformio" / "penv" / "bin" / "clang-format"
    return str(fallback) if os.access(fallback, os.X_OK) else None


CLANG_FORMAT = find_clang_format()


@unittest.skipIf(CLANG_FORMAT is None, "clang-format not found (set CLANG_FORMAT)")
class CheckFormatTest(unittest.TestCase):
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
            CLANG_FORMAT=CLANG_FORMAT,
        )
        self.git("init", "-q", "-b", "main")
        shutil.copy(REPO / ".clang-format", self.dir / ".clang-format")
        self.git("add", ".clang-format")
        self.git("commit", "-q", "-m", "base")
        self.base = self.git("rev-parse", "HEAD")

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def git(self, *args: str) -> str:
        return subprocess.run(
            ["git", "-C", str(self.dir), *args], env=self.env, check=True, capture_output=True, text=True
        ).stdout.strip()

    def commit_file(self, rel: str, content: str) -> str:
        path = self.dir / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)
        self.git("add", rel)
        self.git("commit", "-q", "-m", f"add {rel}")
        return self.git("rev-parse", "HEAD")

    def check(self, head: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            ["bash", str(CHECK_FORMAT), self.base, head], cwd=self.dir, env=self.env, capture_output=True, text=True
        )

    def test_no_cpp_changes_passes(self):
        result = self.check(self.commit_file("README.md", "# hello\n"))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("No C/C++ files to check.", result.stdout)

    def test_excluded_only_passes(self):
        result = self.check(self.commit_file("main/ui/x.c", MESSY_CPP))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("No C/C++ files to check.", result.stdout)

    def test_misformatted_fails(self):
        result = self.check(self.commit_file("main/x.cpp", MESSY_CPP))
        self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("main/x.cpp", result.stdout + result.stderr)

    def test_clean_passes(self):
        result = self.check(self.commit_file("main/x.cpp", CLEAN_CPP))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_file_name_with_space_is_checked(self):
        result = self.check(self.commit_file("main/my file.cpp", MESSY_CPP))
        self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("main/my file.cpp", result.stdout + result.stderr)

    def test_deleted_file_is_not_checked(self):
        self.commit_file("main/x.cpp", MESSY_CPP)
        self.base = self.git("rev-parse", "HEAD")
        self.git("rm", "-q", "main/x.cpp")
        self.git("commit", "-q", "-m", "delete")
        result = self.check(self.git("rev-parse", "HEAD"))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_missing_ref_fails(self):
        result = self.check("no-such-ref")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("no-such-ref", result.stderr)


if __name__ == "__main__":
    unittest.main()
