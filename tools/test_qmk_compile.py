"""Check the QMK wrapper without invoking firmware tools or touching a keyboard."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest


WRAPPER = Path(__file__).resolve().parents[1] / "bin" / "qmk"
KEYBOARD = "bastardkb/charybdis/4x6/splinktegrated_rev1"
BUILD = ["compile", "-kb", KEYBOARD, "-km", "ddyo"]


class CompileTests(unittest.TestCase):
    def assert_flags(self, args, expected=None, *, processors="12", **environment):
        with tempfile.TemporaryDirectory() as directory:
            fake = Path(directory) / "qmk"
            fake.write_text(
                '#!/bin/sh\nprintf "%s\\n" "${MAKEFLAGS-UNSET}" "$@"\n', encoding="utf-8"
            )
            fake.chmod(0o700)
            probe = Path(directory) / "getconf"
            probe.write_text('#!/bin/sh\necho "$PROCESSORS"\n', encoding="utf-8")
            probe.chmod(0o700)
            env = {
                "PATH": directory + os.pathsep + os.defpath,
                "QMK_REAL_BIN": str(fake),
                "PROCESSORS": processors,
                **environment,
            }
            result = subprocess.run(
                [str(WRAPPER), *args], env=env, text=True, capture_output=True, check=True
            )
            self.assertEqual(result.stdout.splitlines(), [expected or "UNSET", *args])

    def test_bounded_parallelism(self):
        self.assert_flags(BUILD, "-j6")
        self.assert_flags(["compile", "--keymap=ddyo", "--keyboard=" + KEYBOARD], "-j6")
        self.assert_flags(["compile", "--keyboard", KEYBOARD, "--keymap", "ddyo"], "-j6")
        self.assert_flags(BUILD + ["-e", "FLAG=data with spaces"], "-j3", processors="3")
        for count in ("0", "1", "unknown", ""):
            self.assert_flags(BUILD, processors=count)

    def test_make_and_qmk_overrides(self):
        self.assert_flags(BUILD, "-j2", MAKEFLAGS="-j2")
        self.assert_flags(BUILD, GNUMAKEFLAGS="--jobs=2")
        self.assert_flags(BUILD, MFLAGS="-j2")
        for options in (["-j", "1"], ["-j4"], ["--parallel", "2"], ["--parallel=8"],
                        ["-e", "MAKEFLAGS=-j3"], ["--help"], ["--dry-run"]):
            self.assert_flags(BUILD + options)

    def test_unrelated_commands_and_targets(self):
        self.assert_flags(["compile"])
        self.assert_flags(["compile", "-kb", "sofle/rev1", "-km", "ddyo"])
        self.assert_flags(["compile", "-kb", KEYBOARD, "-km", "all"])
        self.assert_flags(["flash", "-kb", "sofle/rev1", "-km", "ddyo"])
        self.assert_flags(["config", "user.keyboard"])


if __name__ == "__main__":
    unittest.main()
