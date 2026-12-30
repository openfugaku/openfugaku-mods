"""Touch contacts: every stock kind normalizes to one finger lifecycle."""
import subprocess
from pathlib import Path

from tools.ctest.ninja import HostBuilder
from tools.focalized_ui.host_recipes import contacts_check

ROOT = Path(__file__).resolve().parents[5]


def test_touch_contact_lifecycle():
    executable = HostBuilder(ROOT).build_check(contacts_check(ROOT))
    subprocess.run([executable], check=True, timeout=5)
