"""Host check of synchronous event delivery and subscriber attribution."""
from pathlib import Path
import subprocess

import pytest

from decomp.tools import mod
from decomp.tools.mod_package_layout import PublicHeaders

ROOT = Path(__file__).resolve().parents[5]
EVENT = ROOT / 'decomp/mods/lib/event'


def test_dispatch(tmp_path):
    binary = tmp_path / 'dispatch'
    subprocess.run(['cc', '-std=gnu11',
                    '-I', str(EVENT / 'include'), '-I', str(ROOT / 'decomp/mods/include'),
                    str(EVENT / 'dispatch.c'), str(EVENT / 'tests/dispatch_check.c'),
                    '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)


@pytest.mark.parametrize('architecture', ['arm32', 'aarch64'])
def test_events_bring_no_library_into_a_camera_build(architecture):
    # Library selection reads every public header, the host-test one included.
    sources = mod.load_lib('event')['sources']
    assert PublicHeaders(mod.LIBS).dependencies(EVENT, sources, architecture) == []
