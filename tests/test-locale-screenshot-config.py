#!/usr/bin/env python3
#
# SPDX-License-Identifier: GPL-3.0-or-later

"""Verify configure-time locale availability filtering for screenshot tests."""

import json
import os
import pathlib
import shutil
import stat
import subprocess
import sys
import tempfile


ALL_LOCALES = [
    "ar_AE.UTF-8",
    "de_DE.UTF-8",
    "ja_JP.UTF-8",
    "uk_UA.UTF-8",
]


def find_compositor():
    for candidate in ("/usr/bin/keel", shutil.which("keel"), shutil.which("phoc")):
        if candidate and os.path.isfile(candidate) and os.access(candidate, os.X_OK):
            return candidate
    raise RuntimeError("No keel or phoc compositor found on host")


def configure_with_mock_locale(src_root, workdir, name, mock_script_body):
    mock_bin = workdir / f"bin-{name}"
    mock_bin.mkdir(parents=True, exist_ok=True)
    locale_sh = mock_bin / "locale"
    locale_sh.write_text(mock_script_body)
    locale_sh.chmod(locale_sh.stat().st_mode | stat.S_IXUSR)

    build_dir = workdir / f"build-{name}"
    env = os.environ.copy()
    env["PATH"] = f"{mock_bin}:{env.get('PATH', '')}"

    compositor = find_compositor()
    setup_cmd = [
        "meson",
        "setup",
        str(build_dir),
        str(src_root),
        "--wrap-mode=nodownload",
        "-Dtests=true",
        "-Dphoc_tests=enabled",
        f"-Dcompositor={compositor}",
        "-Dbindings-lib=false",
        "-Dgtk_doc=false",
        "-Dman=false",
    ]
    res = subprocess.run(
        setup_cmd, env=env, capture_output=True, text=True, check=False
    )
    if res.returncode != 0:
        raise AssertionError(
            f"meson setup failed ({name}):\n{res.stdout}\n{res.stderr}"
        )

    intro = subprocess.run(
        ["meson", "introspect", "--tests", str(build_dir)],
        env=env,
        capture_output=True,
        text=True,
        check=True,
    )
    tests = {entry["name"]: entry for entry in json.loads(intro.stdout)}
    return res.stdout, tests


def main():
    g_srcdir = os.environ.get("G_TEST_SRCDIR")
    if g_srcdir:
        src_root = pathlib.Path(g_srcdir).resolve().parent
    else:
        src_root = pathlib.Path(__file__).resolve().parent.parent

    with tempfile.TemporaryDirectory() as tmp:
        workdir = pathlib.Path(tmp)

        # Negative case: host only has C, C.utf8, POSIX
        neg_stdout, neg_tests = configure_with_mock_locale(
            src_root,
            workdir,
            "absent",
            '#!/bin/sh\nif [ "$1" = "-a" ]; then printf "C\\nC.utf8\\nPOSIX\\n"; fi\n',
        )
        for lang in ALL_LOCALES:
            tname = f"screenshots-{lang}"
            assert tname not in neg_tests, f"{tname} should not be registered"
            assert (
                f"Skipping {tname}" in neg_stdout
            ), f"Expected skip message for {tname}"
        for non_locale in (
            "screenshots-landscape",
            "screenshots-high-contrast",
            "screenshots-notch",
        ):
            assert non_locale in neg_tests, f"{non_locale} must remain registered"

        # Positive case: glibc-normalized .utf8 and exact .UTF-8 entries present
        _, pos_tests = configure_with_mock_locale(
            src_root,
            workdir,
            "present",
            "#!/bin/sh\n"
            'if [ "$1" = "-a" ]; then\n'
            '  printf "C\\nC.utf8\\nPOSIX\\nde_DE.utf8\\nja_JP.UTF-8\\n"\n'
            "fi\n",
        )
        for present in ("de_DE.UTF-8", "ja_JP.UTF-8"):
            tname = f"screenshots-{present}"
            assert tname in pos_tests, f"{tname} should be registered when present"
            assert "deck:screenshots" in pos_tests[tname]["suite"]
        for absent in ("ar_AE.UTF-8", "uk_UA.UTF-8"):
            tname = f"screenshots-{absent}"
            assert tname not in pos_tests, f"{tname} should not be registered"

        # Failing locale binary must not break configure
        _, fail_tests = configure_with_mock_locale(
            src_root,
            workdir,
            "error",
            "#!/bin/sh\nexit 1\n",
        )
        for lang in ALL_LOCALES:
            assert f"screenshots-{lang}" not in fail_tests

    print("PASS: configure-time locale screenshot filtering verified")
    return 0


if __name__ == "__main__":
    sys.exit(main())
