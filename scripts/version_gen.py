#!/usr/bin/env python3
"""Resolve the firmware version from the VERSION file and git.

The root CMakeLists.txt runs this before project() and sets PROJECT_VER from its output, which
ESP-IDF embeds in esp_app_desc_t.version (the "App version:" boot line). Rules, from
.docs/tasks/T-002-versioning.md:

  - HEAD carries version tags (vX.Y.Z or vX.Y.Z-RC.N): the highest release tag wins, else the
    highest RC; the leading "v" is stripped.
  - Otherwise: <VERSION>-dev.<git rev-list --count HEAD>.
  - git unusable (not a repo, git missing, dubious ownership): <VERSION>-dev.0, exit status 3.
  - VERSION not X.Y.Z (T-013; whitespace and a UTF-8 byte-order mark are ignored): the reason on stderr,
    nothing on stdout, exit status 2, so CMake's configure fails and a bad bump fails its PR's build.

The dev number counts every commit, not commits since the last tag: RC tags sit on main's merge
commits, which develop never reaches, so a since-tag count would stay at 0 there.

    python3 scripts/version_gen.py [--repo PATH]          print the version
    python3 scripts/version_gen.py [--repo PATH] --deps   print the files whose change must re-run configure

Stdlib only, Python >= 3.8: it runs inside the ESP-IDF container.
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

VERSION_TAG_RE = re.compile(r"^v\d+\.\d+\.\d+(-RC\.\d+)?$", re.ASCII)
BASE_VERSION_RE = re.compile(r"^\d+\.\d+\.\d+$", re.ASCII)
EXIT_BAD_VERSION = 2
EXIT_GIT_FALLBACK = 3


def read_base_version(path: Path) -> str:
    """The VERSION file's contents with all whitespace (CRLF included) and any byte-order mark removed.

    Raises FileNotFoundError if it is missing, UnicodeDecodeError (a ValueError) if it isn't UTF-8.
    """
    return "".join(path.read_text(encoding="utf-8-sig").split())


def validate_base_version(base: str) -> None:
    """Raises ValueError unless base is X.Y.Z, in ASCII digits."""
    if not BASE_VERSION_RE.fullmatch(base):
        raise ValueError(f"VERSION must be X.Y.Z, got {base!r}")


def _tag_key(tag: str) -> tuple[int, ...]:
    return tuple(int(n) for n in re.findall(r"\d+", tag))


def resolve_version(base_version: str, head_tags: list[str], commit_count: int | None) -> str:
    """The version string for a build. commit_count None means git failed."""
    version_tags = [t for t in head_tags if VERSION_TAG_RE.fullmatch(t)]
    releases = [t for t in version_tags if "-RC." not in t]
    candidates = releases or version_tags
    if candidates:
        return max(candidates, key=_tag_key)[1:]
    return f"{base_version}-dev.{commit_count if commit_count is not None else 0}"


class GitError(Exception):
    pass


def _git(repo: Path, *args: str) -> str:
    try:
        result = subprocess.run(
            ["git", "-C", str(repo), *args],
            capture_output=True,
            encoding="utf-8",
            errors="replace",
        )
    except OSError as e:
        raise GitError(f"cannot run git: {e}") from e
    if result.returncode != 0:
        detail = result.stderr.strip().splitlines()
        raise GitError(detail[0] if detail else f"git {args[0]} exited {result.returncode}")
    return result.stdout.strip()


def _git_path(repo: Path, name: str) -> Path:
    """Where git keeps `name` (HEAD, refs/heads/x, packed-refs), worktree-aware."""
    return Path(os.path.normpath(os.path.join(str(repo), _git(repo, "rev-parse", "--git-path", name))))


def configure_deps(repo: Path) -> list[Path]:
    """Existing paths whose change must re-run CMake configure.

    Only existing paths: CMake gives a missing one a phony rule that is dirty on every build,
    which would re-run configure on every build.
    """
    deps = [repo / "VERSION"]
    try:
        deps.append(_git_path(repo, "HEAD"))
        try:
            ref = _git(repo, "symbolic-ref", "-q", "HEAD")
        except GitError:
            ref = ""  # detached HEAD: HEAD itself holds the commit
        if ref:
            loose = _git_path(repo, ref)
            if not loose.is_file():
                # Packed (after git gc): the next commit creates the loose ref without touching
                # packed-refs, but creating it changes the mtime of the directory it lands in.
                loose = loose.parent
                while not loose.is_dir():
                    loose = loose.parent
            deps.append(loose)
        deps.append(_git_path(repo, "packed-refs"))
    except GitError:
        pass
    return [p for p in deps if p.exists()]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--repo", type=Path, default=Path(__file__).resolve().parent.parent)
    parser.add_argument("--deps", action="store_true", help="print the files whose change must re-run configure")
    args = parser.parse_args(argv)
    repo = args.repo.resolve()

    if args.deps:
        for path in configure_deps(repo):
            print(path)
        return 0

    try:
        base = read_base_version(repo / "VERSION")
        validate_base_version(base)
    except FileNotFoundError:
        print(f"version_gen: {repo / 'VERSION'} not found; using 0.0.0", file=sys.stderr)
        base = "0.0.0"
    except ValueError as e:
        print(f"version_gen: {repo / 'VERSION'}: {e}", file=sys.stderr)
        return EXIT_BAD_VERSION

    try:
        head_tags = _git(repo, "tag", "--points-at", "HEAD").splitlines()
        commit_count: int | None = int(_git(repo, "rev-list", "--count", "HEAD"))
    except (GitError, ValueError) as e:
        print(f"version_gen: git unavailable ({e}); falling back to -dev.0", file=sys.stderr)
        print(resolve_version(base, [], None))
        return EXIT_GIT_FALLBACK

    print(resolve_version(base, head_tags, commit_count))
    return 0


if __name__ == "__main__":
    sys.exit(main())
