"""Run the XPP image constructor against native-call stubs with its 32-bit ABI."""
from pathlib import Path
import platform
import signal
import shutil
import subprocess
import sys

import pytest

LIB = Path(__file__).resolve().parents[2]


def test_native_and_canvas_image_object_construction(tmp_path):
    if sys.platform != 'linux' or platform.machine() not in ('x86_64', 'i386', 'i686'):
        pytest.skip('the constructor harness needs a Linux x86 host with 32-bit execution')
    compiler = shutil.which('cc')
    if compiler is None:
        pytest.skip('needs a host C compiler')
    executable = tmp_path / 'osd-image-object-test'
    subprocess.run([
        compiler, '-m32', '-std=c11', '-Wall', '-Wextra', '-Werror',
        '-nostdlib', '-static', '-fno-pie', '-fno-stack-protector',
        '-Wl,-e,_start',
        '-I', str(LIB.parents[1] / 'include'), '-I', str(LIB / 'include'),
        str(LIB / 'xpp/osd_image.c'),
        str(Path(__file__).with_name('osd_image_object_test.c')),
        '-o', str(executable),
    ], check=True)
    result = subprocess.run([str(executable)])
    if result.returncode == -signal.SIGSYS:
        pytest.skip('sandbox blocks the 32-bit host syscall used to exit the constructor harness')
    assert result.returncode == 0
