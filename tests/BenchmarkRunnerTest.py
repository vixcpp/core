"""Check explicit native benchmark-directory selection without benchmarking."""

import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
RUNNER = ROOT / "scripts/run_core_benchmarks.sh"


class BenchmarkRunner(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="native benchmark runner Ω ")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.environment = {name: value for name, value in os.environ.items()
                            if not name.startswith(("VIX_BENCH_", "VIX_CORE_BENCH_"))}
        self.environment["VIX_BENCH_OUT_DIR"] = str(self.root / "unselected output")

    def run_runner(self, *arguments, expected=0):
        result = subprocess.run([shutil.which("bash"), str(RUNNER), *map(str, arguments)], cwd=self.root,
                                env=self.environment, text=True, capture_output=True, timeout=15)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        return result.stdout + result.stderr

    def test_no_implicit_old_build_directory_is_selected(self):
        (self.root / "build/release").mkdir(parents=True)
        text = self.run_runner(expected=1)
        self.assertIn("select the native Release artifact directory", text)
        self.assertFalse((self.root / "unselected output").exists())

    def test_missing_explicit_directory_is_rejected_before_publication(self):
        text = self.run_runner("--bin-dir", self.root / "missing", expected=1)
        self.assertIn("binary directory does not exist", text)
        self.assertFalse((self.root / "unselected output").exists())

    def test_explicit_unicode_directory_and_failure_aggregation(self):
        binaries = self.root / "native Release Ω"
        binaries.mkdir()
        names = re.findall(r"^  (core_[a-z_]+_bench)$", RUNNER.read_text(), re.M)
        self.assertEqual(len(names), 14)
        for name in names:
            program = binaries / name
            program.write_text('#!/bin/sh\nprintf \'{"fixture":true}\\n\' > "$1"\n', encoding="utf-8")
            program.chmod(0o755)
        output = self.root / "explicit results Ω"
        self.run_runner("--bin-dir", binaries, "--out-dir", output)
        self.assertEqual({path.stem for path in output.glob("*.json")}, set(names))
        (binaries / names[0]).write_text("#!/bin/sh\nexit 17\n")
        self.assertIn("one or more benchmarks failed", self.run_runner("--bin-dir", binaries, "--out-dir", output, expected=1))


if __name__ == "__main__":
    unittest.main()
