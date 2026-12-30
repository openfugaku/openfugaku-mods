"""The checked-in report codecs and font match their generator. Needs no mod build, so every CI run checks it."""
from pathlib import Path
import subprocess
import sys

MOD = Path(__file__).resolve().parents[1]


def test_generated_code_is_reproducible():
    result = subprocess.run([sys.executable, str(MOD / 'generate.py'), '--check'], capture_output=True, text=True)
    assert result.returncode == 0, result.stderr
