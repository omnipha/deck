#!/usr/bin/env python3
#
# Copyright (C) 2026 Omnipha
#
# SPDX-License-Identifier: GPL-3.0-or-later

"""Host tests for check-screenshot-locale.py."""

import importlib.util
import pathlib
import subprocess
import sys
import unittest

SCRIPT_PATH = pathlib.Path(__file__).with_name("check-screenshot-locale.py")

spec = importlib.util.spec_from_file_location(
    "check_screenshot_locale", SCRIPT_PATH
)
assert spec is not None and spec.loader is not None
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)


class TestScreenshotLocaleCheck(unittest.TestCase):
    def test_normalize_locale_name(self) -> None:
        self.assertEqual(mod.normalize_locale_name("de_DE.UTF-8"), "de_DE.utf8")
        self.assertEqual(mod.normalize_locale_name("de_DE.utf8"), "de_DE.utf8")
        self.assertEqual(
            mod.normalize_locale_name("de_DE.ISO-8859-1@euro"),
            "de_DE.iso88591@euro",
        )
        self.assertEqual(mod.normalize_locale_name("C"), "C")
        self.assertEqual(mod.normalize_locale_name(""), "")

    def test_locale_in_list(self) -> None:
        host_locales = ["C", "C.utf8", "de_DE.utf8", "ja_JP.utf8", "POSIX"]
        self.assertTrue(mod.locale_in_list("C", host_locales))
        self.assertTrue(mod.locale_in_list("C.UTF-8", host_locales))
        self.assertTrue(mod.locale_in_list("de_DE.UTF-8", host_locales))
        self.assertTrue(mod.locale_in_list("ja_JP.UTF-8", host_locales))
        self.assertFalse(mod.locale_in_list("ar_AE.UTF-8", host_locales))
        self.assertFalse(mod.locale_in_list("uk_UA.UTF-8", host_locales))
        self.assertFalse(mod.locale_in_list("de_DE.ISO-8859-1", host_locales))
        self.assertFalse(mod.locale_in_list("", host_locales))

    def test_is_locale_available_with_synthetic_list(self) -> None:
        self.assertTrue(mod.is_locale_available("uk_UA.UTF-8", ["uk_UA.utf8"]))
        self.assertFalse(mod.is_locale_available("uk_UA.UTF-8", ["C", "POSIX"]))
        self.assertFalse(mod.is_locale_available("", ["C"]))

    def test_is_locale_available_on_host(self) -> None:
        self.assertTrue(mod.is_locale_available("C"))
        self.assertFalse(mod.is_locale_available("zz_ZZ.UTF-8"))

    def test_cli_exit_codes(self) -> None:
        ok = subprocess.run(
            [sys.executable, str(SCRIPT_PATH), "--check", "C"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(ok.returncode, 0)

        missing = subprocess.run(
            [sys.executable, str(SCRIPT_PATH), "--check", "zz_ZZ.UTF-8"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(missing.returncode, 1)

        skipped = subprocess.run(
            [sys.executable, str(SCRIPT_PATH), "--skip", "zz_ZZ.UTF-8"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(skipped.returncode, 77)
        self.assertIn("screenshots-zz_ZZ.UTF-8", skipped.stderr)


if __name__ == "__main__":
    unittest.main()
