"""build_identity.py writes the commit the tree is at, "+" after it when the sources have changes."""
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[5]
LIB = Path(__file__).resolve().parents[1]


def test_the_identity_names_the_commit(tmp_path):
    subprocess.run([sys.executable, str(LIB / "build_identity.py"), "--out", str(tmp_path)], check=True, cwd=LIB)
    text = (tmp_path / "fm_build_identity.c").read_text()
    match = re.search(r'const char FM_BuildIdentity_commit\[\] = "([0-9a-f]{7,})(\+?)";', text)
    assert match, text
    commit = subprocess.check_output(["git", "rev-parse", "--short=7", "HEAD"], cwd=ROOT, text=True).strip()
    assert match.group(1) == commit
