"""Copy the selected XP4 DCF path without accepting an unterminated record."""
import ctypes
import shutil
import subprocess
from pathlib import Path

import pytest

XP4 = Path(__file__).resolve().parents[1]
pytestmark = pytest.mark.skipif(shutil.which('gcc') is None, reason='needs a host C compiler')


@pytest.fixture()
def cursor(tmp_path):
    stock = tmp_path / 'stock.c'
    stock.write_text('#include "fm_playback_cursor.h"\n'
                     'volatile char playback_current_path[FM_PLAYBACK_PATH_SIZE];\n')
    target = tmp_path / 'cursor.so'
    subprocess.run(['gcc', '-std=gnu11', '-shared', '-fPIC', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-I', str(XP4.parent / 'include'), str(XP4 / 'path.c'), str(stock), '-o', str(target)], check=True)
    lib = ctypes.CDLL(str(target))
    lib.FM_PlaybackCursor_path.argtypes = [ctypes.c_void_p]
    return lib


def test_copy_returns_the_current_complete_path_with_its_terminator(cursor):
    record = (ctypes.c_char * 30).in_dll(cursor, 'playback_current_path')
    output = ctypes.create_string_buffer(30)
    for path in (b'A:/DCIM/100_FUJI/DSCF0001.JPG', b'A:/DCIM/101_FUJI/DSCF1234.JPG'):
        record.raw = path.ljust(30, b'\0')
        output.raw = b'x' * 30
        assert cursor.FM_PlaybackCursor_path(output) == 1
        assert output.value == path
        assert output.raw == record.raw


def test_an_unterminated_stock_record_is_not_a_path(cursor):
    record = (ctypes.c_char * 30).in_dll(cursor, 'playback_current_path')
    record.raw = b'x' * 30
    output = ctypes.create_string_buffer(30)
    assert cursor.FM_PlaybackCursor_path(output) == 0
