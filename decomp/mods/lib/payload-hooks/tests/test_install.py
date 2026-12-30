"""FM_PayloadHooks_install: check every word, then write veneers before branches, once."""
import ctypes as ct
from pathlib import Path

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[5]
LIB = Path(__file__).resolve().parents[1]
PATCHING = LIB.parent / "patching"
FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Werror", "-fPIC")
INCLUDES = tuple(path.relative_to(ROOT) for path in (LIB / "include", PATCHING / "include", LIB.parent / "caches/include"))
CAPACITY = 128


class Word(ct.Structure):
    _fields_ = [("address", ct.c_ulong), ("old", ct.c_uint), ("value", ct.c_uint)]


class Result(ct.Structure):
    _fields_ = [("status", ct.c_uint), ("index", ct.c_uint), ("word", ct.c_uint), ("written", ct.c_uint),
                ("par", ct.c_ulong)]


@pytest.fixture
def native():
    objects = tuple(HostObject(source.relative_to(ROOT), FLAGS, INCLUDES)
                    for source in (LIB / "install.c", LIB / "tests/platform.c"))
    out = HostBuilder(ROOT, cc="cc").build_library(HostLink("payload-hooks-install", objects))
    library = ct.CDLL(str(out))
    library.FM_PayloadHooks_install.argtypes = []
    library.FM_PayloadHooks_install.restype = ct.c_uint
    ct.c_ulong.in_dll(library, "deny_page").value = 0
    ct.c_uint.in_dll(library, "synchronized").value = 0
    return library


def load(library, memory, entries):
    """Point the table at memory words: entries are (index into memory, old, value)."""
    table = (Word * CAPACITY).in_dll(library, "fm_payload_hook_words")
    for slot, (index, old, value) in enumerate(entries):
        table[slot] = Word(ct.addressof(memory) + 4 * index, old, value)
    ct.c_uint.in_dll(library, "fm_payload_hook_words_count").value = len(entries)


def install(library):
    status = library.FM_PayloadHooks_install()
    result = Result.in_dll(library, "fm_payload_hooks_result")
    assert status == result.status
    return Result.from_buffer_copy(result)


def test_writes_every_word_in_table_order_once(native):
    memory = (ct.c_uint * 8)(0, 0, 0, 0, 0xA9BF7BFD, 0, 0, 0)
    entries = [(0, 0, 0x90000010), (1, 0, 0x91000210), (2, 0, 0xD61F0200), (4, 0xA9BF7BFD, 0x14000123)]
    load(native, memory, entries)
    first = install(native)
    assert (first.status, first.written) == (1, 4)
    assert list(memory[:5]) == [0x90000010, 0x91000210, 0xD61F0200, 0, 0x14000123]
    assert ct.c_uint.in_dll(native, "synchronized").value == 4
    again = install(native)
    assert (again.status, again.written) == (2, 0)
    assert ct.c_uint.in_dll(native, "synchronized").value == 4


def test_a_word_holding_something_else_refuses_before_any_write(native):
    memory = (ct.c_uint * 4)(0, 0, 0, 0xA9BF7BFD ^ 1)
    load(native, memory, [(0, 0, 0x90000010), (3, 0xA9BF7BFD, 0x14000123)])
    result = install(native)
    assert (result.status, result.index, result.word, result.written) == (4, 1, 0xA9BF7BFD ^ 1, 0)
    assert list(memory) == [0, 0, 0, 0xA9BF7BFD ^ 1]


def test_a_page_that_does_not_translate_to_itself_refuses_without_reading(native):
    memory = (ct.c_uint * 2)(0, 0)
    load(native, memory, [(0, 0, 0x90000010)])
    ct.c_ulong.in_dll(native, "deny_page").value = ct.addressof(memory) & ~4095
    result = install(native)
    assert (result.status, result.index, result.par, result.written) == (3, 0, 0x80D, 0)
    assert list(memory) == [0, 0]


def test_a_partly_written_table_completes_and_a_count_beyond_capacity_refuses(native):
    memory = (ct.c_uint * 2)(0x90000010, 0)
    load(native, memory, [(0, 0, 0x90000010), (1, 0, 0xD61F0200)])
    result = install(native)
    assert (result.status, result.written) == (1, 1) and list(memory) == [0x90000010, 0xD61F0200]
    ct.c_uint.in_dll(native, "fm_payload_hook_words_count").value = CAPACITY + 1
    assert install(native).status == 6
