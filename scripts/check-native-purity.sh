#!/usr/bin/env bash
#
# Fail if anything under lib_native/ includes ESP-IDF, FreeRTOS, driver, LVGL or cJSON headers. Every lib there is
# PURE: the native tests build it for the host (lib_native/README.md). CI's native-tests job and local runs use this
# same script. Works from any directory.
#
#   scripts/check-native-purity.sh
#
# Exit 0: pure. 1: an impure include (listed). 2: the check itself couldn't run (no lib_native/, a grep error).

set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# A directive starts its line, and the preprocessor allows blanks around the '#'.
pattern='^[[:space:]]*#[[:space:]]*include[[:space:]]*[<"](freertos/|esp_|driver/|nvs_|sdmmc_|lvgl|cJSON|sdkconfig|soc/|hal/|lwip/|mbedtls/)'

if [ ! -d "$root/lib_native" ]; then
    echo "check-native-purity: $root/lib_native not found" >&2
    exit 2
fi

# grep exits 1 for no match and 2 for an error (an unreadable file): only 1 is a pass.
status=0
grep -rEn "$pattern" "$root/lib_native" || status=$?
case "$status" in
0)
    echo "check-native-purity: lib_native/ must stay PURE (standard C++ only); move ESP-IDF code out (lines above)" >&2
    exit 1
    ;;
1)
    echo "lib_native purity OK"
    ;;
*)
    echo "check-native-purity: grep failed (exit $status), so lib_native/ wasn't fully checked" >&2
    exit 2
    ;;
esac
