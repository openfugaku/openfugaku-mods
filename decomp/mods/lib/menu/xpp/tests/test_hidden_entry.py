"""HIDE FEATURES hides the XPP_MENU_ENTRY rows of the feature they belong to (host/hidden_entry_check.c)."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]
ROOT = XPP.parents[4]


def test_a_hidden_feature_hides_its_rows():
    check = HostObject(XPP / 'tests/host/hidden_entry_check.c',
                       ('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-DFM_FEATURE_KEY=42'),
                       (HostHeader('xpp_menu_header.h', ''), XPP / 'include'), optional_warnings=False)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink('xpp-menu-hidden-entry', (check,)))
    subprocess.run([executable], check=True, timeout=10)
