"""Allocated-message identity, explicit zero flags and delayed cancellation."""
import ctypes
from functools import partial
from pathlib import Path
import subprocess
from concurrent.futures import ThreadPoolExecutor

import pytest


class Tag(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint) for name in ('command', 'queue', 'flags', 'sequence')]


class Entry(ctypes.Structure):
    _fields_ = [('key', ctypes.c_size_t), ('tag', Tag)]


class Table(ctypes.Structure):
    _fields_ = [('entries', Entry * 128), ('busy', ctypes.c_uint),
                ('busy_refusals', ctypes.c_uint), ('full_refusals', ctypes.c_uint)]


class Tags:
    """The library's calls on one caller-owned table."""

    def __init__(self, library):
        self.table = Table()
        for name in ('FM_queue_tag_put', 'FM_queue_tag_take', 'FM_queue_tag_cancel', 'FM_queue_tags_clear'):
            setattr(self, name, partial(getattr(library, name), ctypes.byref(self.table)))


@pytest.fixture
def tags(tmp_path):
    root = Path(__file__).resolve().parents[1]
    path = tmp_path / 'tags.so'
    subprocess.run(['cc', '-shared', '-fPIC', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-I' + str(root / 'include'), str(root / 'tags.c'), '-o', str(path)], check=True)
    library = ctypes.CDLL(str(path))
    for name in ('put', 'take'):
        getattr(library, 'FM_queue_tag_' + name).argtypes = (ctypes.POINTER(Table), ctypes.c_size_t, ctypes.POINTER(Tag))
    library.FM_queue_tag_cancel.argtypes = (ctypes.POINTER(Table), ctypes.c_size_t, ctypes.c_uint)
    library.FM_queue_tags_clear.argtypes = (ctypes.POINTER(Table),)
    return Tags(library)


def test_reordered_messages_retain_their_own_selection_including_zero(tags):
    for key, flags in ((0x1000, 0x100), (0x2000, 0), (0x3000, 0x200)):
        assert tags.FM_queue_tag_put(key, Tag(1, 2, flags, key)) == 1
    for key, flags in ((0x3000, 0x200), (0x1000, 0x100), (0x2000, 0)):
        out = Tag()
        assert tags.FM_queue_tag_take(key, out) == 1
        assert tuple(getattr(out, name) for name, _ in Tag._fields_) == (1, 2, flags, key)
        assert tags.FM_queue_tag_take(key, out) == 0


def test_pool_bounds_and_missing_metadata_leave_output_untouched(tags):
    assert tags.FM_queue_tag_put(0, Tag()) == 0
    assert tags.FM_queue_tag_put(4, None) == 0
    for key in range(1, 129):
        assert tags.FM_queue_tag_put(key, Tag(1, 2, key, key)) == 1
    assert tags.FM_queue_tag_put(129, Tag()) == 0
    assert tags.table.full_refusals == 1
    out = Tag(11, 12, 13, 14)
    assert tags.FM_queue_tag_take(129, out) == 0
    assert bytes(out) == bytes(Tag(11, 12, 13, 14))
    assert tags.FM_queue_tag_take(1, out) == 1
    assert tags.FM_queue_tag_put(129, Tag()) == 1


def test_old_failure_cannot_cancel_reused_message_buffer(tags):
    assert tags.FM_queue_tag_put(0x1000, Tag(1, 2, 0x100, 1)) == 1
    assert tags.FM_queue_tag_put(0x1000, Tag(1, 2, 0, 2)) == 1
    assert tags.FM_queue_tag_cancel(0x1000, 1) == 0
    out = Tag()
    assert tags.FM_queue_tag_take(0x1000, out) == 1
    assert out.flags == 0 and out.sequence == 2
    assert tags.FM_queue_tag_put(0x1000, Tag(1, 2, 0x100, 3)) == 1
    assert tags.FM_queue_tag_cancel(0x1000, 3) == 1
    assert tags.FM_queue_tag_take(0x1000, out) == 0


def test_concurrent_callers_never_mix_metadata(tags):
    def worker(number):
        key = (number + 1) * 4096
        for sequence in range(500):
            tag = Tag(number, key, sequence & 1, sequence)
            for _ in range(10000):
                if tags.FM_queue_tag_put(key, tag):
                    break
            else:
                raise AssertionError('Producer did not acquire bounded metadata store')
            out = Tag()
            for _ in range(10000):
                if tags.FM_queue_tag_take(key, out):
                    break
            else:
                raise AssertionError('Consumer did not acquire bounded metadata store')
            assert bytes(out) == bytes(tag)
    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(worker, range(4)))


def test_lifecycle_clear_discards_pending_metadata(tags):
    assert tags.FM_queue_tag_put(0x1000, Tag(1, 2, 0x100, 1)) == 1
    assert tags.FM_queue_tags_clear() == 1
    out = Tag(11, 12, 13, 14)
    assert tags.FM_queue_tag_take(0x1000, out) == 0
    assert bytes(out) == bytes(Tag(11, 12, 13, 14))
    assert tags.FM_queue_tag_put(0x1000, Tag(1, 2, 0, 2)) == 1
    assert tags.FM_queue_tag_cancel(0x1000, 1) == 0
    assert tags.FM_queue_tag_take(0x1000, out) == 1
    assert out.sequence == 2 and out.flags == 0
