"""Foreground visibility remains a host observation root in every image."""
from pathlib import Path
import re

import pytest

MENU = Path(__file__).resolve().parents[1] / 'menu'


@pytest.mark.parametrize('source', ['arch/arm32/overlay.c', 'screen-overlays/registry.c'])
def test_foreground_visibility_declares_an_unconditional_retained_root(source):
    depth = 0
    roots = []
    for line in (MENU / source).read_text().splitlines():
        if re.match(r'^\s*#\s*(if|ifdef|ifndef)\b', line):
            depth += 1
        elif re.match(r'^\s*#\s*endif\b', line):
            depth -= 1
        if re.fullmatch(r'\s*X70_TOOL_ENTRY\(FM_ScreenOverlay_foregroundVisible\);\s*', line):
            roots.append(depth)
    # Neither a debug build nor a particular mod selection may gate the root.
    assert roots == [0], (source, roots)
