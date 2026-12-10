#!/usr/bin/env bash
#
# Check the C/C++ files added, copied, modified or renamed between two refs against .clang-format.
# CI's format job and local runs use this same script.
#
#   scripts/check-format.sh <base-ref> <head-ref>
#   scripts/check-format.sh origin/develop HEAD
#   scripts/check-format.sh 4b825dc642cb6eb9a060e54bf8d69288fbee4904 HEAD   # empty tree: every file
#
# Files are read at <head-ref>, not from the working tree. Exclusions (same as the hook and CI):
# main/ui/ and .squareline/ (SquareLine output), components/ (vendor drivers).
# clang-format: $CLANG_FORMAT, else clang-format on PATH, else PlatformIO's copy. CI pins 18.1.8.

set -euo pipefail

if [ $# -ne 2 ]; then
    echo "usage: scripts/check-format.sh <base-ref> <head-ref>" >&2
    exit 2
fi
base=$1
head=$2

if [ -n "${CLANG_FORMAT:-}" ]; then
    cf=$CLANG_FORMAT
elif command -v clang-format > /dev/null; then
    cf=clang-format
elif [ -x "$HOME/.platformio/penv/bin/clang-format" ]; then
    cf=$HOME/.platformio/penv/bin/clang-format
else
    echo "check-format: clang-format not found; pip install 'clang-format==18.1.8' or set CLANG_FORMAT" >&2
    exit 2
fi

cd "$(git rev-parse --show-toplevel)"

for ref in "$base" "$head"; do
    if ! git rev-parse --verify --quiet "$ref^{tree}" > /dev/null; then
        echo "check-format: not a commit or tree: $ref" >&2
        exit 2
    fi
done

files=()
while IFS= read -r -d '' file; do
    case "$file" in
    main/ui/* | .squareline/* | components/*) continue ;;
    esac
    files+=("$file")
done < <(git diff -z --name-only --diff-filter=ACMR "$base" "$head" -- '*.c' '*.cpp' '*.h' '*.hpp')

if [ ${#files[@]} -eq 0 ]; then
    echo "No C/C++ files to check."
    exit 0
fi

echo "Checking ${#files[@]} file(s) with $("$cf" --version):"
status=0
for file in "${files[@]}"; do
    if git show "$head:$file" | "$cf" --dry-run --Werror --assume-filename="$file"; then
        echo "  ok    $file"
    else
        echo "  FAIL  $file"
        status=1
    fi
done

if [ $status -ne 0 ]; then
    echo "check-format: run clang-format -i on the FAIL files (the hook does it on commit: git config core.hooksPath .githooks)" >&2
fi
exit $status
