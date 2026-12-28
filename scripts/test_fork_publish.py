# SPDX-License-Identifier: GPL-3.0-or-later
"""What the APK workflow puts on GitHub, by branch and version, with a `gh` that only writes down."""
import os
from pathlib import Path
import re
import subprocess
import tempfile
import textwrap
import unittest

ROOT = Path(__file__).resolve().parent.parent
WORKFLOW = (ROOT / ".github/workflows/apk.yml").read_text(encoding="utf-8")
JOB = WORKFLOW[WORKFLOW.index("\n  tangelo:\n"):WORKFLOW.index("\n  beta:\n")]
SCRIPT = textwrap.dedent(JOB[JOB.index("        run: |\n") + len("        run: |\n"):].split("\n  # A build of main as the beta")[0])
GH = """#!/bin/bash
echo "$*" >> "$GH_LOG"
case "$1 $2 $3" in "release view tangelo-beta") exit 0;; "release view "*) exit 1;; esac
"""


class ForkPublish(unittest.TestCase):
    def publish(self, version, ref, event="workflow_dispatch", signed="true"):
        with tempfile.TemporaryDirectory() as directory:
            d = Path(directory)
            for name in ("bin", "out", "app/fork"):
                (d / name).mkdir(parents=True)
            (d / "bin/gh").write_text(GH, encoding="utf-8")
            (d / "bin/gh").chmod(0o755)
            (d / "out/Tangelo-x.apk").write_bytes(b"apk")
            (d / "app/fork/release-notes.md").write_text("Tangelo 2.0.0\n", encoding="utf-8")
            (d / "app/fork/beta-notes.md").write_text("New in 2.0.0-beta.16: faster\n", encoding="utf-8")
            (d / "log").touch()
            done = subprocess.run(["bash", "-c", SCRIPT], cwd=d, capture_output=True, text=True, timeout=30, env={
                "PATH": f"{d}/bin:{os.environ['PATH']}", "GH_LOG": str(d / "log"), "GH_REPO": "a/b", "GITHUB_SHA": "a" * 40,
                "GITHUB_REF": ref, "GITHUB_EVENT_NAME": event, "VERSION": version, "SIGNED": signed})
            notes = d / "notes.md"
            return done.returncode, (d / "log").read_text(encoding="utf-8"), \
                notes.read_text(encoding="utf-8") if notes.exists() else ""

    def test_branch_beta_is_a_prerelease(self):
        code, calls, notes = self.publish("2.0.0-beta.16", "refs/heads/work")
        self.assertEqual(code, 0)
        self.assertIn("release upload tangelo-beta", calls)
        self.assertIn("release edit tangelo-beta --prerelease --latest=false --title Tangelo beta 2.0.0-beta.16", calls)
        self.assertNotIn("release create", calls)
        self.assertTrue(notes.startswith("New in 2.0.0-beta.16: faster\n"))
        self.assertNotIn("New in", self.publish("2.0.0-beta.17", "refs/heads/work")[2])

    def test_branch_never_releases(self):
        for version, signed in (("2.0.0", "true"), ("1.0.0-19-g634b9221", "true"), ("2.0.0-beta.16", "false")):
            self.assertEqual(self.publish(version, "refs/heads/work", signed=signed)[:2], (1, ""), version)

    def test_main_is_as_before(self):
        self.assertIn("release create 2.0.0 ", self.publish("2.0.0", "refs/heads/main", "push")[1])
        self.assertEqual(self.publish("1.0.0-19-g634b9221", "refs/heads/main", "push")[:2], (0, ""))

    def test_branch_has_to_ask(self):
        condition = re.search(r"    if: >-\n((?:      .*\n)+)", JOB)[1]
        self.assertIn("(github.event_name == 'workflow_dispatch' && inputs.publish_beta)", condition)
        self.assertRegex(WORKFLOW, r"publish_beta:\n\s+description: .*\n\s+type: boolean\n\s+default: false\n")


if __name__ == "__main__":
    unittest.main()
