#!/usr/bin/env python3
"""Compute the next RC or release tag for CI (rc-build.yml, release-build.yml).

    python3 scripts/next_tag.py rc                         v<VERSION>-RC.<highest N + 1>
    python3 scripts/next_tag.py release release/rel_1.0    v1.0.0, then v1.0.1, ...

Reads VERSION and `git tag -l`, prints the tag. Malformed input (VERSION not X.Y.Z, a branch
not release/rel_X.Y) prints the reason on stderr and exits 2: never a garbage tag.

Stdlib only, Python >= 3.8.
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

from version_gen import VERSION_TAG_RE, read_base_version

BASE_VERSION_RE = re.compile(r"^\d+\.\d+\.\d+$", re.ASCII)
RELEASE_BRANCH_RE = re.compile(r"^release/rel_(\d+)\.(\d+)$", re.ASCII)


def _parse(tag: str) -> tuple[int, int, int, int | None] | None:
    """(major, minor, patch, rc or None) for a version tag, else None."""
    if not VERSION_TAG_RE.fullmatch(tag):
        return None
    major, minor, patch, *rc = (int(n) for n in re.findall(r"\d+", tag))
    return major, minor, patch, rc[0] if rc else None


def next_rc_tag(base_version: str, tags: list[str]) -> str:
    if not BASE_VERSION_RE.fullmatch(base_version):
        raise ValueError(f"VERSION must be X.Y.Z, got {base_version!r}")
    base = tuple(int(n) for n in base_version.split("."))
    rcs = [p[3] for p in map(_parse, tags) if p and p[:3] == base and p[3] is not None]
    return f"v{base_version}-RC.{max(rcs, default=0) + 1}"


def next_release_tag(branch: str, tags: list[str]) -> str:
    match = RELEASE_BRANCH_RE.fullmatch(branch)
    if not match:
        raise ValueError(f"release branch must be release/rel_X.Y, got {branch!r}")
    major, minor = int(match.group(1)), int(match.group(2))
    patches = [p[2] for p in map(_parse, tags) if p and p[:2] == (major, minor) and p[3] is None]
    return f"v{major}.{minor}.{max(patches) + 1 if patches else 0}"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--repo", type=Path, default=Path(__file__).resolve().parent.parent)
    sub = parser.add_subparsers(dest="kind", required=True)
    sub.add_parser("rc", help="next RC tag for VERSION")
    release = sub.add_parser("release", help="next release tag for a release/rel_X.Y branch")
    release.add_argument("branch")
    args = parser.parse_args(argv)

    try:
        tags = subprocess.run(
            ["git", "-C", str(args.repo), "tag", "-l"], capture_output=True, encoding="utf-8", check=True
        ).stdout.splitlines()
    except (OSError, subprocess.CalledProcessError) as e:
        detail = getattr(e, "stderr", None) or str(e)
        print(f"next_tag: git tag -l failed: {detail.strip()}", file=sys.stderr)
        return 1

    try:
        if args.kind == "rc":
            tag = next_rc_tag(read_base_version(args.repo / "VERSION"), tags)
        else:
            tag = next_release_tag(args.branch, tags)
    except FileNotFoundError as e:
        print(f"next_tag: {e.filename} not found", file=sys.stderr)
        return 2
    except ValueError as e:
        print(f"next_tag: {e}", file=sys.stderr)
        return 2

    print(tag)
    return 0


if __name__ == "__main__":
    sys.exit(main())
