# SPDX-License-Identifier: GPL-3.0-or-later
"""The fork's version, and how the app it stages orders a beta and its release."""
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
MAIN = """package dev.idroid.panel;
final class Main {
    public static void main(String[] a) {
        for (int i = 0; i < a.length; i += 2)
            System.out.println(Integer.signum(UpdateVersion.compare(a[i], a[i + 1])) + " "
                    + Integer.signum(UpdateVersion.compareBuild(a[i], a[i + 1])));
    }
}
"""


class ForkVersion(unittest.TestCase):
    def test_fork_json(self):
        fork = json.loads((ROOT / "app/fork/fork.json").read_text(encoding="utf-8"))
        self.assertRegex(fork["version"], re.compile(r"\A[0-9]+\.[0-9]+\.[0-9]+\Z"))
        self.assertIsInstance(fork["beta"], int)
        self.assertGreater(fork["beta"], 0)

    @unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "needs a JDK")
    def test_order(self):
        # Each pair's first is the later one in both of the app's orders.
        later = [("2.0.0", "2.0.0-beta.9"), ("2.0.0-beta.10", "2.0.0-beta.9"), ("2.0.0-beta.1", "1.0.0"),
                 ("2.0.0-beta.1", "1.0.0-19-g634b9221"), ("2.0.1-beta.1", "2.0.0"), ("2.0.0-3-gabc1234", "2.0.0-beta.9"),
                 ("2.0.0", "2.0.0-beta.9-autotest"), ("2.0.0-beta.10-autotest", "2.0.0-beta.9")]
        same = [("2.0.0-beta.9-autotest", "2.0.0-beta.9"), ("2.0.0-beta.9", "2.0.0-beta.9"), ("2.0.0", "2.0")]
        with tempfile.TemporaryDirectory() as directory:
            d = Path(directory)
            subprocess.run(["python3", str(ROOT / "scripts/stage-fork.py"), str(d / "app")], check=True, timeout=60)
            (d / "Main.java").write_text(MAIN, encoding="utf-8")
            subprocess.run(["javac", "-d", str(d), str(d / "Main.java"),
                            str(d / "app/src/dev/idroid/panel/UpdateVersion.java")], check=True, timeout=120)
            done = subprocess.run(["java", "-cp", str(d), "dev.idroid.panel.Main",
                                   *(v for pair in later + same for v in pair)],
                                  check=True, capture_output=True, text=True, timeout=60)
        self.assertEqual(done.stdout.split("\n")[:-1], ["1 1"] * len(later) + ["0 0"] * len(same))


if __name__ == "__main__":
    unittest.main()
