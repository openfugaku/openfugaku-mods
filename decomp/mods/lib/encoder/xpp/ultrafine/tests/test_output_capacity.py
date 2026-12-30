"""Host C checks of live XPP owner records and the shared extent policy.

Hook relocation and actual encoder programming are checked separately by the
XPP build and graph tests. This harness supplies records, stock size results,
and selection explicitly; it executes no firmware.
"""
import ctypes
from pathlib import Path
import shutil
import struct
import subprocess

import pytest

PROVIDER = Path(__file__).resolve().parents[1]
BUDGET = 33786368


def build_output(tmp_path_factory, *, xe3=False):
    compiler = shutil.which('cc')
    if compiler is None:
        pytest.skip('needs a host C compiler')
    root = tmp_path_factory.mktemp('jpeg-output-host')
    (root / 'x70mod.h').write_text('#define X70_SHARED\n#define FM_HOOK_BL(...)\n')
    source = root / 'output_test.c'
    source.write_text(f'''#include "{PROVIDER / 'output.c'}"
jpeg_output_record_view record_group_object_records[512] = {{0}};
int selected;
bool FM_StillJpeg_ultrafineSelected(void) {{ return selected; }}
#ifdef XPP_JPEG_MAX_XE3
int lock_result, lock_takes, lock_releases;
int jpeg_output_record_take(unsigned int resource, int timeout) {{
    if (resource != 0x78 || timeout != 0) return -1;
    ++lock_takes;
    return lock_result;
}}
int jpeg_output_record_release(unsigned int resource) {{
    if (resource != 0x78) return -1;
    ++lock_releases;
    return 0;
}}
#endif
unsigned int record_background_operation_memory_size(void *c, unsigned int op, int v) {{
    (void)c; (void)op; return v == 99 ? 0 : 18350080;
}}
unsigned int conversion_lookup_buffer_size(int k, int f, int a) {{
    (void)f; (void)a; return k == 99 ? 0 : 18350080;
}}
unsigned int records_capacity(const void *records, unsigned int destination) {{
    return jpeg_output_records_capacity(records, destination);
}}
unsigned int extent(unsigned int d, unsigned int b, unsigned int n, unsigned int end) {{
    return jpeg_output_extent_capacity(d, b, n, JPEG_ULTRA_FINE_FILE_BYTES, end);
}}
''')
    library = root / 'output.so'
    target = ['-DXPP_JPEG_MAX_XE3=1'] if xe3 else []
    subprocess.run([compiler, '-std=c11', '-shared', '-fPIC', '-O2', *target, '-I', str(root),
                    str(source), '-o', str(library)], check=True, capture_output=True)
    result = ctypes.CDLL(str(library))
    result.records_capacity.argtypes = [ctypes.c_void_p, ctypes.c_uint]
    result.records_capacity.restype = ctypes.c_uint
    result.extent.argtypes = [ctypes.c_uint] * 4
    result.extent.restype = ctypes.c_uint
    result.jpeg_output_allocation.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int]
    result.jpeg_current_output_allocation.argtypes = [ctypes.c_int] * 3
    result.jpeg_owned_output_capacity.argtypes = [ctypes.c_uint]
    result.jpeg_owned_output_capacity.restype = ctypes.c_uint
    return result


@pytest.fixture(scope='module')
def output(tmp_path_factory):
    return build_output(tmp_path_factory)


@pytest.fixture(scope='module')
def xe3_output(tmp_path_factory):
    return build_output(tmp_path_factory, xe3=True)


def record(*, frame=1, group=0x27, mode=8, code=125, kind=1,
           base=0xbed74000, size=0x1180000, flags=1 << 24):
    return struct.pack('<hBBhH7I', frame, group, mode, code, 0,
                       kind, base, size, 0, 0, 0, flags)


def capacity(output, records, destination=0xbed86f00):
    data = b''.join(records)
    assert len(data) <= 512 * 36
    buffer = ctypes.create_string_buffer(data.ljust(512 * 36, b'\0'))
    return output.records_capacity(buffer, destination)


def test_live_extent_subtracts_prefix_and_alignment_reserve(output):
    assert capacity(output, [record()]) == 18272448
    assert capacity(output, [record(base=0xbdd74000, size=BUDGET)],
                    destination=0xbdd86f00) == 33708736
    assert capacity(output, [record(mode=9)]) == 18272448


@pytest.mark.parametrize('change', [dict(frame=-1), dict(code=0), dict(group=0x22),
    dict(mode=10), dict(kind=0), dict(flags=1 << 21), dict(size=BUDGET + 1),
    dict(base=0x7fffffff), dict(base=0xbff00000), dict(base=0xffff0000)])
def test_unrelated_or_invalid_records_cannot_authorize_all_ones(output, change):
    assert capacity(output, [record(**change)]) == 0


def test_ambiguous_released_and_reused_allocations(output):
    assert capacity(output, [record(), record(frame=2)]) == 0
    assert capacity(output, []) == 0
    assert capacity(output, [record(base=0xbad74000)]) == 0
    assert capacity(output, [record(frame=0), record()]) == 0


def test_xe3_preview_and_stock_reservation_cannot_authorize_all_ones(xe3_output):
    base, destination = 0xbdd74000, 0xbdd86f40
    main = record(group=0x26, base=base, size=BUDGET)
    queued = record(group=0x26, base=base, size=BUDGET, mode=9)
    preview = record(group=0x26, base=base, size=1310720, mode=10)
    assert capacity(xe3_output, [main], destination) == 33708672
    assert capacity(xe3_output, [queued], destination) == 33708672
    assert capacity(xe3_output, [preview], destination) == 0
    assert capacity(xe3_output, [main, preview], destination) == 0
    assert capacity(xe3_output, [main, queued], destination) == 0
    assert capacity(xe3_output, [record(group=0x26, base=base)], destination) == 0
    assert capacity(xe3_output, [main], destination + 1) == 0


def test_xe3_busy_owner_table_keeps_stock_without_releasing(xe3_output):
    lock_result = ctypes.c_int.in_dll(xe3_output, 'lock_result')
    takes = ctypes.c_int.in_dll(xe3_output, 'lock_takes')
    releases = ctypes.c_int.in_dll(xe3_output, 'lock_releases')
    lock_result.value = -50
    assert xe3_output.jpeg_owned_output_capacity(0xbd000000) == 0
    assert (takes.value, releases.value) == (1, 0)
    lock_result.value = 0
    assert xe3_output.jpeg_owned_output_capacity(0xbd000000) == 0
    assert (takes.value, releases.value) == (2, 1)


@pytest.mark.parametrize('destination,base,size,end,expected', [
    (0x1000, 0x1000, 64, 0x2000, 0),
    (0x1000, 0x1000, 65, 0x2000, 0),
    (0x1000, 0x1000, 72, 0x2000, 8),
    (0x0fff, 0x1000, 72, 0x2000, 0),
    (0x1048, 0x1000, 72, 0x2000, 0),
    (0xffffff00, 0xffffff00, 512, 0xffffffff, 0),
    (0x1000, 0x1000, 4096, 0x2000, 4032),
])
def test_extent_edges_and_overflow(output, destination, base, size, end, expected):
    assert output.extent(destination, base, size, end) == expected


def test_allocation_budget_keeps_disabled_and_preview_paths(output):
    selected = ctypes.c_int.in_dll(output, 'selected')
    for enabled in (0, 1):
        selected.value = enabled
        for operation, mode in ((0x27, 8), (0x27, 9), (0x27, 10), (0x28, 8)):
            expected = BUDGET if enabled and operation == 0x27 and mode in (8, 9) else 18350080
            assert output.jpeg_output_allocation(None, operation, mode) == expected
        assert output.jpeg_output_allocation(None, 0x27, 99) == 0
        assert output.jpeg_current_output_allocation(0, 1, 1) == (BUDGET if enabled else 18350080)
        assert output.jpeg_current_output_allocation(99, 1, 1) == 0
