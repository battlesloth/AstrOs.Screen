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
# Refuses, writing nothing, unless both build/project_description.json and the app binary itself
# carry <version>: a file's name must never claim a version its binary doesn't carry.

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

# The JSON is written at configure time; a reconfigure without a build pairs it with an older app.
# So also read the version the app binary itself carries: esp_app_desc_t starts at 0x20 (after the
# image and first segment headers), and its version[32] field at 0x30.
app_bin=$build/$(field app_bin)
embedded=$(python3 - "$app_bin" <<'PY'
import sys
head = open(sys.argv[1], "rb").read(0x50)
if len(head) < 0x50 or int.from_bytes(head[0x20:0x24], "little") != 0xABCD5432:
    sys.exit(f"package: no app descriptor at 0x20 in {sys.argv[1]}")
print(head[0x30:0x50].split(b"\0")[0].decode("utf-8", "replace"))
PY
)
if [ "$embedded" != "$version" ]; then
    echo "package: $app_bin embeds version $embedded, not $version (configured but not rebuilt?); run ./idf.sh build" >&2
    exit 1
fi

name=astros-screen-$version-$variant
out=$root/artifacts
mkdir -p "$out"
tmp=$(mktemp -d "$out/.package.XXXXXX")
trap 'rm -rf "$tmp"' EXIT

(cd "$build" && esptool.py --chip esp32s3 merge_bin -o "$tmp/$name-flash.bin" @flash_args) >&2
cp "$app_bin" "$tmp/$name-app.bin"
cp "$build/$(field app_elf)" "$tmp/$name.elf"
mv "$tmp/$name-flash.bin" "$tmp/$name-app.bin" "$tmp/$name.elf" "$out/"

ls -l "$out/$name"-flash.bin "$out/$name"-app.bin "$out/$name".elf
