#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The automatic test's sums (app/fork/src, Seen.java), and what its two sides say to each other."""

import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "app/fork/src/dev/idroid/panel"

MAIN = """package dev.idroid.panel;
import java.util.*;
class Main {
    static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); }
    public static void main(String[] a) {
        long ms = 1_000_000;
        Seen s = Seen.of(100 * ms, Arrays.asList(120 * ms, 128 * ms, 136 * ms, 180 * ms, 188 * ms));
        check(s.count == 5 && s.first == 20 && s.span == 68 && s.longest == 44 && s.slow == 1, s.words("first"));
        check(Seen.of(0, new ArrayList<Long>()).words("first").equals("no picture"), "none");
        Seen one = Seen.of(0, Arrays.asList(5 * ms));
        check(one.first == 5 && one.span == 0 && one.slow == 0, "one");
        List<Double> v = new ArrayList<>();
        check(Seen.part(v, 0.9) == 0, "empty");
        for (int i = 10; i > 0; i--) v.add((double) i);
        check(Seen.part(v, 0.5) == 6 && Seen.part(v, 0.9) == 10 && v.get(0) == 10, "part");
    }
}
"""


class AutoTest(unittest.TestCase):
    @unittest.skipUnless(shutil.which("javac"), "no javac")
    def test_sums(self):
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "Main.java").write_text(MAIN, encoding="utf-8")
            subprocess.run(["javac", "-d", d, str(SRC / "Seen.java"), f"{d}/Main.java"], check=True, capture_output=True)
            subprocess.run(["java", "-cp", d, "dev.idroid.panel.Main"], check=True, capture_output=True)

    def test_both_sides_agree(self):
        app = (SRC / "AutoTest.java").read_text(encoding="utf-8")
        guest = (ROOT / "guest/installer/auto_test.m").read_text(encoding="utf-8")
        daemon = (ROOT / "guest/installer/idroid-installd.m").read_text(encoding="utf-8")
        for name in (".auto-test", ".auto-test-answer"):
            self.assertIn(f'"{name}"', app)
            self.assertIn(f'@"{name}"', guest)
        self.assertIn("(byte) 'T'", app)
        self.assertEqual(1, len(re.findall(r"command\s*==\s*'T'", daemon)))
        for word in ("missing",):
            self.assertIn(f'"{word}"', app)
            self.assertIn(f'@"{word}"', guest)

    def test_in_every_build(self):
        with tempfile.TemporaryDirectory() as d:
            subprocess.run(["python3", str(ROOT / "scripts/stage-fork.py"), f"{d}/app"], check=True, timeout=60)
            java = Path(d) / "app/src/dev/idroid/panel"
            for name in ("MainActivity", "SettingsActivity", "LogShare"):
                self.assertIn("AutoTest.", (java / f"{name}.java").read_text(encoding="utf-8"))

    def test_the_last_graphics_log_stays(self):
        with tempfile.TemporaryDirectory() as d:
            subprocess.run(["python3", str(ROOT / "scripts/stage-fork.py"), f"{d}/app"], check=True, timeout=60)
            java = Path(d) / "app/src/dev/idroid/panel"
            for name in ("Gpu", "LogShare"):
                self.assertIn('"gpu-host.previous.log"', (java / f"{name}.java").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
