"""wordmark.generated.h matches a fresh gen_wordmark.py run."""
from pathlib import Path
import subprocess
import sys

GENERATOR = Path(__file__).resolve().parents[1] / 'gen_wordmark.py'


def test_generated_header_is_current():
    subprocess.run([sys.executable, str(GENERATOR), '--check'], check=True)
