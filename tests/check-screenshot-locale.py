#!/usr/bin/env python3
#
# Copyright (C) 2026 Omnipha
#
# SPDX-License-Identifier: GPL-3.0-or-later

"""Detect host locale availability for screenshot tests."""

import argparse
import locale
import sys
from typing import Iterable, Optional


def normalize_locale_name(name: str) -> str:
    """Normalize a locale string so glibc codeset spellings match."""
    raw = name.strip()
    if not raw:
        return ""

    base_and_codeset, sep_mod, modifier = raw.partition("@")
    lang, sep_cs, codeset = base_and_codeset.partition(".")
    if not sep_cs:
        return raw

    norm_codeset = codeset.lower().replace("-", "").replace("_", "")
    result = f"{lang}.{norm_codeset}"
    if sep_mod:
        result = f"{result}@{modifier}"
    return result


def locale_in_list(target: str, available: Iterable[str]) -> bool:
    """Return True if target matches any entry in available."""
    norm_target = normalize_locale_name(target)
    if not norm_target:
        return False

    for entry in available:
        item = entry.strip()
        if item == target or normalize_locale_name(item) == norm_target:
            return True
    return False


def is_locale_available(
    target: str, available: Optional[Iterable[str]] = None
) -> bool:
    """Return True when target is supported by the host C library."""
    if not target or not target.strip():
        return False

    if available is not None:
        return locale_in_list(target, available)

    prev = locale.setlocale(locale.LC_ALL)
    try:
        locale.setlocale(locale.LC_ALL, target)
        return True
    except locale.Error:
        return False
    finally:
        locale.setlocale(locale.LC_ALL, prev)


def main(argv: Optional[list[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument(
        "--check",
        metavar="LOCALE",
        help="exit 0 if LOCALE is available on the host, 1 otherwise",
    )
    group.add_argument(
        "--skip",
        metavar="LOCALE",
        help="report a skipped locale test and exit 77",
    )
    args = parser.parse_args(argv)

    if args.check is not None:
        return 0 if is_locale_available(args.check) else 1

    print(
        f"Skipping screenshots-{args.skip}: locale not generated on host",
        file=sys.stderr,
    )
    return 77


if __name__ == "__main__":
    sys.exit(main())
