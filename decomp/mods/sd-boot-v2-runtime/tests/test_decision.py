"""Host cases for the pure runtime confirmation decision."""
import os
from pathlib import Path
import subprocess
import unittest


MOD = Path(__file__).resolve().parents[1]
LIBS = MOD.parent / "lib"
OUT = MOD / "out/tests/host"


class Decision(unittest.TestCase):
    def test_host_cases(self):
        compiler = os.environ.get("CC", "cc")
        OUT.mkdir(parents=True, exist_ok=True)
        executable = OUT / "decision"
        command = [compiler, "-std=gnu99", "-O2", "-Wall", "-Wextra", "-Werror",
                   "-I", str(MOD),
                   "-I", str(LIBS / "sd-boot-v2-stage2-record/include"),
                   "-I", str(LIBS / "sd-boot-v2-stage2-record/exr2/include"),
                   str(MOD / "decision.c"),
                   str(LIBS / "sd-boot-v2-stage2-record/stage2_record.c"),
                   str(MOD / "tests/decision_host.c"),
                   "-o", str(executable)]
        built = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        run = subprocess.run([str(executable)], capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == "__main__":
    unittest.main()
