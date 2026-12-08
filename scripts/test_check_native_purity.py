"""Tests for scripts/check-native-purity.sh: each runs a copy of the script against a temporary lib_native/.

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
CHECK_PURITY = SCRIPTS / "check-native-purity.sh"


class CheckNativePurityTest(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name).resolve()
        (self.root / "scripts").mkdir()
        shutil.copy(CHECK_PURITY, self.root / "scripts" / CHECK_PURITY.name)
        self.lib = self.root / "lib_native" / "AstrOsExample"
        self.write("include/example.hpp", "#pragma once\n#include <string>\n#include <cstdint>\n")

    def tearDown(self) -> None:
        for path in self.root.rglob("*"):
            path.chmod(0o755 if path.is_dir() else 0o644)
        self._tmp.cleanup()

    def write(self, rel: str, content: str) -> Path:
        path = self.lib / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)
        return path

    def check(self) -> subprocess.CompletedProcess:
        return subprocess.run(
            ["bash", str(self.root / "scripts" / CHECK_PURITY.name)], capture_output=True, text=True
        )

    def test_standard_headers_pass(self):
        result = self.check()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("lib_native purity OK", result.stdout)

    def test_esp_idf_headers_fail(self):
        for header in (
            "<freertos/FreeRTOS.h>",
            '"esp_log.h"',
            "<driver/gpio.h>",
            "<nvs_flash.h>",
            "<sdmmc_cmd.h>",
            '"lvgl.h"',
            '"cJSON.h"',
            "<sdkconfig.h>",
            '"sdkconfig.h"',
            "<soc/gpio_num.h>",
            "<hal/gpio_types.h>",
            "<lwip/sockets.h>",
            "<mbedtls/sha256.h>",
        ):
            with self.subTest(header=header):
                self.write("src/example.cpp", f"#include {header}\n")
                result = self.check()
                self.assertEqual(result.returncode, 1, result.stdout)
                self.assertIn("example.cpp:1:", result.stdout)

    def test_spaced_directive_fails(self):
        for line in ("# include <esp_log.h>", "  #  include <esp_log.h>", "\t#\tinclude\t<esp_log.h>"):
            with self.subTest(line=line):
                self.write("src/example.cpp", f"#if 1\n{line}\n#endif\n")
                result = self.check()
                self.assertEqual(result.returncode, 1, result.stdout)
                self.assertIn("example.cpp:2:", result.stdout)

    def test_names_that_only_contain_a_prefix_pass(self):
        self.write("include/more.hpp", '#include "my_esp_helpers.hpp"\n#include <halfway.hpp>\n// #include <esp_log.h>\n')
        result = self.check()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    @unittest.skipIf(hasattr(os, "geteuid") and os.geteuid() == 0, "root reads unreadable files")
    def test_unreadable_file_is_an_error_not_a_pass(self):
        self.write("src/secret.cpp", "#include <esp_log.h>\n").chmod(0)
        result = self.check()
        self.assertEqual(result.returncode, 2, result.stdout)
        self.assertNotIn("purity OK", result.stdout)
        self.assertIn("check-native-purity:", result.stderr)

    def test_missing_lib_native_is_an_error(self):
        shutil.rmtree(self.root / "lib_native")
        result = self.check()
        self.assertEqual(result.returncode, 2, result.stdout)


if __name__ == "__main__":
    unittest.main()
