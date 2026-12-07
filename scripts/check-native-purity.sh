#!/usr/bin/env bash
#
# Fail if anything under lib_native/ includes ESP-IDF, FreeRTOS, driver, LVGL or cJSON headers. Every lib there is
# PURE: the native tests build it for the host (lib_native/README.md). CI's native-tests job and local runs use this
# same script. Works from any directory.
#
#   scripts/check-native-purity.sh

set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
pattern='#include[[:space:]]*[<"](freertos/|esp_|driver/|nvs_|sdmmc_|lvgl|cJSON)'

if [ ! -d "$root/lib_native" ]; then
    echo "check-native-purity: $root/lib_native not found" >&2
    exit 2
fi

if grep -rEn "$pattern" "$root/lib_native"; then
    echo "check-native-purity: lib_native/ must stay PURE (standard C++ only); move ESP-IDF code out (lines above)" >&2
    exit 1
fi
echo "lib_native purity OK"
