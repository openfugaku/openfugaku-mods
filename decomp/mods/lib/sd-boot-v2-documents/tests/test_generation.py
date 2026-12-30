"""The committed OTA document codecs match the schemas and generator."""
import subprocess
import sys
from pathlib import Path
import unittest


COMPONENT = Path(__file__).resolve().parents[1]


class GenerationTests(unittest.TestCase):
    def test_committed_codecs_are_current(self):
        result = subprocess.run(
            [sys.executable, str(COMPONENT / "generate.py"), "--check"],
            text=True, capture_output=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
