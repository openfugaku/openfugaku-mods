"""Host-C checks for shared osd-image painter dispatch and glyph geometry."""
from pathlib import Path
import shutil
import subprocess

import pytest

LIB = Path(__file__).resolve().parents[1]


def test_painter_dispatch_asset_geometry_and_native_defaults(tmp_path):
    compiler = shutil.which('cc')
    if compiler is None:
        pytest.skip('needs a host C compiler')
    executable = tmp_path / 'text-painter-test'
    subprocess.run([
        compiler, '-std=c11', '-Wall', '-Wextra', '-Werror',
        '-I', str(LIB.parents[1] / 'include'), '-I', str(LIB / 'include'),
        str(LIB / 'text.c'), str(LIB / 'glyph.c'), str(LIB / 'tests/text_painter_test.c'),
        '-o', str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)
