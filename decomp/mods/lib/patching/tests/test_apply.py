"""Checked hook application; denied camera PAR never permits a dereference."""
import ctypes as ct
from pathlib import Path

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[5]
LIB = Path(__file__).resolve().parents[1]
FLAGS = ('-std=c11', '-Wall', '-Wextra', '-Werror', '-fPIC')
INCLUDES = tuple((base / 'include').relative_to(ROOT) for base in (LIB, LIB.parent / 'caches'))


class Hook(ct.Structure):
    _fields_ = [('site', ct.c_ulong), ('target', ct.c_ulong),
                ('old', ct.c_uint), ('link', ct.c_uint)]


class Word(ct.Structure):
    _fields_ = [('site', ct.c_ulong), ('expected', ct.c_uint), ('expected_mask', ct.c_uint),
                ('value', ct.c_uint), ('value_mask', ct.c_uint)]


class Result(ct.Structure):
    _fields_ = [('result', ct.c_uint), ('word', ct.c_uint), ('par', ct.c_ulong)]


@pytest.fixture
def apply():
    objects = tuple(HostObject(source.relative_to(ROOT), FLAGS, INCLUDES)
                    for source in (LIB / 'xp5/apply.c', LIB / 'tests/platform.c'))
    out = HostBuilder(ROOT, cc='cc').build_library(HostLink('patching-apply', objects))
    native = ct.CDLL(str(out))
    native.FM_LateHook_apply.argtypes = [ct.POINTER(Hook), ct.POINTER(Result)]
    native.FM_LateHook_applyWord.argtypes = [ct.POINTER(Word), ct.POINTER(Result)]
    native.FM_LateHook_restore.argtypes = [ct.POINTER(Hook), ct.POINTER(Result)]
    native.FM_LateHook_restoreAll.argtypes = [ct.POINTER(Hook), ct.c_uint]
    native.FM_LateHook_restoreWord.argtypes = [ct.POINTER(Word), ct.POINTER(Result)]
    # macOS can hand back an image an earlier test loaded; start each test clean.
    ct.c_ulong.in_dll(native, 'fake_par').value = 0
    ct.c_uint.in_dll(native, 'synchronized').value = 0
    return native


def test_denied_camera_translation_never_dereferences(apply):
    # Physical run 719005421014474966: both sites returned PAR 0x80d.
    ct.c_ulong.in_dll(apply, 'fake_par').value = 0x80d
    for site in (0x05a3e320, 0x05a3e4b8):
        result = Result()
        apply.FM_LateHook_apply(ct.byref(Hook(site, 0x02d4a000, 0, 1)), ct.byref(result))
        assert (result.result, result.word, result.par) == (2, 0, 0x80d)
    assert ct.c_uint.in_dll(apply, 'synchronized').value == 0


@pytest.mark.parametrize('case', ['branch', 'link', 'unexpected', 'range', 'alignment', 'alias'])
def test_checked_word_and_idempotent_application(apply, case):
    word = ct.c_uint(0xA9BF7BFD)
    site = ct.addressof(word)
    hook = Hook(site, site + 64, word.value, case == 'link')
    par = site & ~4095
    expected = 1
    if case == 'unexpected':
        hook.old ^= 1; expected = 3
    elif case == 'range':
        hook.target = site + (1 << 27); expected = 4
    elif case == 'alignment':
        hook.target += 1; expected = 4
    elif case == 'alias':
        par += 4096; expected = 2
    ct.c_ulong.in_dll(apply, 'fake_par').value = par
    result = Result()
    apply.FM_LateHook_apply(ct.byref(hook), ct.byref(result))
    assert result.result == expected
    if expected == 1:
        assert word.value == (0x94000000 if hook.link else 0x14000000) | 16
        apply.FM_LateHook_apply(ct.byref(hook), ct.byref(result))
        assert result.result == 5 and result.word == word.value
        assert ct.c_uint.in_dll(apply, 'synchronized').value == 1
    else:
        assert word.value == 0xA9BF7BFD
        assert ct.c_uint.in_dll(apply, 'synchronized').value == 0


MOVZ_IMMEDIATE = 0x1FFFE0


@pytest.mark.parametrize('register', [0, 2, 21])
@pytest.mark.parametrize('case', ['edit', 'unexpected', 'denied', 'alignment', 'outside_mask'])
def test_word_edit_keeps_unmasked_bits_and_is_idempotent(apply, register, case):
    # movz x<register>, #0x1448 becomes movz x<register>, #0x1469.
    word = ct.c_uint(0xD2800000 | 0x1448 << 5 | register)
    site = ct.addressof(word)
    edit = Word(site, 0xD2800000 | 0x1448 << 5, 0xFFFFFFE0, 0x1469 << 5, MOVZ_IMMEDIATE)
    ct.c_ulong.in_dll(apply, 'fake_par').value = site & ~4095
    expected = 1
    if case == 'unexpected':
        word.value ^= 1 << 31; expected = 3
    elif case == 'denied':
        ct.c_ulong.in_dll(apply, 'fake_par').value = 0x80d; expected = 2
    elif case == 'alignment':
        edit.site += 1; expected = 4
    elif case == 'outside_mask':
        edit.value |= 1; expected = 4
    before = word.value
    result = Result()
    apply.FM_LateHook_applyWord(ct.byref(edit), ct.byref(result))
    assert result.result == expected
    if expected == 1:
        assert word.value == 0xD2800000 | 0x1469 << 5 | register
        apply.FM_LateHook_applyWord(ct.byref(edit), ct.byref(result))
        assert result.result == 5 and result.word == word.value
        assert ct.c_uint.in_dll(apply, 'synchronized').value == 1
    else:
        assert word.value == before
        assert ct.c_uint.in_dll(apply, 'synchronized').value == 0


@pytest.mark.parametrize('case', ['branch', 'stock', 'foreign', 'denied'])
def test_restore_puts_back_only_the_record_branch(apply, case):
    word = ct.c_uint(0xA9BF7BFD)
    site = ct.addressof(word)
    hook = Hook(site, site + 64, word.value, 0)
    ct.c_ulong.in_dll(apply, 'fake_par').value = site & ~4095
    result = Result()
    if case != 'stock':
        apply.FM_LateHook_apply(ct.byref(hook), ct.byref(result))
        assert result.result == 1
    if case == 'foreign':
        word.value = 0x14000001
    elif case == 'denied':
        ct.c_ulong.in_dll(apply, 'fake_par').value = 0x80d
    before = word.value
    ct.c_uint.in_dll(apply, 'synchronized').value = 0
    apply.FM_LateHook_restore(ct.byref(hook), ct.byref(result))
    expected = {'branch': 1, 'stock': 5, 'foreign': 3, 'denied': 2}[case]
    assert result.result == expected
    if case == 'branch':
        assert word.value == 0xA9BF7BFD
        assert ct.c_uint.in_dll(apply, 'synchronized').value == 1
        apply.FM_LateHook_restore(ct.byref(hook), ct.byref(result))
        assert result.result == 5
    else:
        assert word.value == before
        assert ct.c_uint.in_dll(apply, 'synchronized').value == 0


@pytest.mark.parametrize('register', [0, 21])
@pytest.mark.parametrize('case', ['widened', 'stock', 'foreign_immediate', 'foreign_opcode'])
def test_word_restore_puts_back_the_stock_immediate_and_keeps_the_register(apply, register, case):
    word = ct.c_uint(0xD2800000 | 0x1448 << 5 | register)
    site = ct.addressof(word)
    edit = Word(site, 0xD2800000 | 0x1448 << 5, 0xFFFFFFE0, 0x1469 << 5, MOVZ_IMMEDIATE)
    ct.c_ulong.in_dll(apply, 'fake_par').value = site & ~4095
    result = Result()
    if case != 'stock':
        apply.FM_LateHook_applyWord(ct.byref(edit), ct.byref(result))
        assert result.result == 1
    if case == 'foreign_immediate':
        word.value = 0xD2800000 | 0x1500 << 5 | register
    elif case == 'foreign_opcode':
        word.value ^= 1 << 31
    before = word.value
    ct.c_uint.in_dll(apply, 'synchronized').value = 0
    apply.FM_LateHook_restoreWord(ct.byref(edit), ct.byref(result))
    expected = {'widened': 1, 'stock': 5, 'foreign_immediate': 3, 'foreign_opcode': 3}[case]
    assert result.result == expected
    if case == 'widened':
        assert word.value == 0xD2800000 | 0x1448 << 5 | register
        assert ct.c_uint.in_dll(apply, 'synchronized').value == 1
    else:
        assert word.value == before


def test_restore_all_reports_a_site_it_could_not_write(apply):
    words = (ct.c_uint * 3)(0xAA0003E1, 0xA9BE7BFD, 0x14000001)
    first = ct.addressof(words)
    hooks = (Hook * 3)(*(Hook(first + 4 * at, first + 64, word, at % 2) for at, word in enumerate((0xAA0003E1, 0xA9BE7BFD, 0xD503201F))))
    par = ct.c_ulong.in_dll(apply, 'fake_par')
    par.value = first & ~4095
    result = Result()
    for hook in hooks[:2]:
        apply.FM_LateHook_apply(ct.byref(hook), ct.byref(result))
        assert result.result == 1
    par.value = 0x80d
    assert apply.FM_LateHook_restoreAll(hooks, 3) == 0
    par.value = first & ~4095
    # The third site never held the record's branch: left alone, and no reason to wait.
    assert apply.FM_LateHook_restoreAll(hooks, 3) == 1
    assert list(words) == [0xAA0003E1, 0xA9BE7BFD, 0x14000001]
    assert apply.FM_LateHook_restoreAll(hooks, 3) == 1
