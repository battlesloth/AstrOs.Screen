#!/usr/bin/env bash
#
# Package a finished build into the release artifacts, in artifacts/. Runs inside the ESP-IDF image:
#
#   ./idf.sh build
#   ./idf.sh exec scripts/package.sh "$(python3 scripts/version_gen.py)" wz8048c050
#
# Writes (names pinned: OTA and download URLs are built from them):
#   astros-screen-<version>-<variant>-flash.bin   merged image, flash at 0x0
#   astros-screen-<version>-<variant>-app.bin     the app only
#   astros-screen-<version>-<variant>.elf         symbols
#
# Refuses, writing nothing, unless the build's embedded version (build/project_description.json)
# equals <version>: a file's name must never claim a version its binary doesn't carry.

set -euo pipefail

if [ $# -ne 2 ] || [ -z "$1" ] || [ -z "$2" ]; then
    echo "usage: scripts/package.sh <version> <variant>" >&2
    exit 2
fi
version=$1
variant=$2

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build=$root/build
desc=$build/project_description.json
if [ ! -f "$desc" ]; then
    echo "package: $desc not found; run ./idf.sh build first" >&2
    exit 1
fi

field() { python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))[sys.argv[2]])' "$desc" "$1"; }
built=$(field project_version)
if [ "$built" != "$version" ]; then
    echo "package: build/ embeds version $built, not $version; refusing to package it as $version" >&2
    echo "  (after a new tag, run ./idf.sh reconfigure build; CI builds clean)" >&2
    exit 1
fi

name=astros-screen-$version-$variant
out=$root/artifacts
mkdir -p "$out"
tmp=$(mktemp -d "$out/.package.XXXXXX")
trap 'rm -rf "$tmp"' EXIT

(cd "$build" && esptool.py --chip esp32s3 merge_bin -o "$tmp/$name-flash.bin" @flash_args) >&2
cp "$build/$(field app_bin)" "$tmp/$name-app.bin"
cp "$build/$(field app_elf)" "$tmp/$name.elf"
mv "$tmp/$name-flash.bin" "$tmp/$name-app.bin" "$tmp/$name.elf" "$out/"

ls -l "$out/$name"-flash.bin "$out/$name"-app.bin "$out/$name".elf
