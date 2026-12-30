"""X-S10 3.11 facts lib/movie-encoder/xp4 relies on, read from the stock image.

The provider replaces the BL at movie_encoder_rate_call and picks the stream from the movie type byte of the record
settings. The target names that byte and the types of each stream (FM_MOVIE_ENCODER_XP4_* defines). This checks,
without an emulator:
- the hooked call site calls cfgstore_get24, inside movie_encoder_row_match;
- the stock movie task reads the type byte at FM_MOVIE_ENCODER_XP4_TYPE_OFFSET of [movie_record_settings_pointer]
  and passes it to the two judges the strings recmvJudgeMovieType4kMovie and recmvJudgeMovieTypeFhdMovie name;
- the 4K judge accepts exactly FM_MOVIE_ENCODER_XP4_UHD_FIRST_TYPE..UHD_LAST_TYPE and the Full HD judge exactly
  FM_MOVIE_ENCODER_XP4_FULL_HD_TYPE.
"""
import json
import struct
from pathlib import Path

import pytest

FIRMWARE = 'xs10-311'
MODS = Path(__file__).resolve().parents[4]
TARGET = json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())
# The movie task's type read: movw/movt r3 to the record settings slot - 4, ldr r3,[r3,#4], ldrb r0,[r3,#offset],
# then a BL to the 4K judge.
TYPE_READ = 0x022d624c
JUDGE_4K, JUDGE_4K_NAME = 0x022d1674, (0x022d16b8, b'recmvJudgeMovieType4kMovie')
JUDGE_FHD, JUDGE_FHD_NAME = 0x022d16d4, (0x022d1700, b'recmvJudgeMovieTypeFhdMovie')
RETURN_0, RETURN_1 = (0xe3a00000, 0xe12fff1e), (0xe3a00001, 0xe12fff1e)   # mov r0,#0 or #1; bx lr


@pytest.fixture(scope='module')
def corpus():
    try:
        from tools.bringup.locators.corpus import Corpus
        corpus = Corpus(FIRMWARE)
        corpus.read(JUDGE_4K, 4)
        return corpus
    except Exception as error:   # noqa: BLE001 - firmware image not present
        pytest.skip(f'needs the {FIRMWARE} stock image: {error}')


def define(name):
    return int(TARGET['defines'][name], 0)


def symbol(name):
    return int(TARGET['symbols'][name], 16)


def word(corpus, address):
    return struct.unpack('<I', corpus.read(address, 4))[0]


def bl_target(address, value):
    assert value & 0xff000000 == 0xeb000000, f'{address:#x}: {value:#010x} is not an unconditional A32 BL'
    offset = value & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return address + 8 + offset * 4


def movw_movt(corpus, address, register):
    """The constant a movw/movt pair at `address` materializes in `register`."""
    low, high = word(corpus, address), word(corpus, address + 4)
    assert low & 0xfff0f000 == 0xe3000000 | register << 12, f'{address:#x}: {low:#010x} is no movw r{register}'
    assert high & 0xfff0f000 == 0xe3400000 | register << 12, f'{address + 4:#x}: {high:#010x} is no movt r{register}'
    return ((high & 0xf0000) << 12 | (high & 0xfff) << 16) | (low & 0xf0000) >> 4 | low & 0xfff


def returns(corpus, address):
    pair = (word(corpus, address), word(corpus, address + 4))
    assert pair in (RETURN_0, RETURN_1), f'{address:#x}: no constant return'
    return pair == RETURN_1


def test_the_rate_call_reads_the_config_store_rate_inside_the_row_match(corpus):
    call = symbol('movie_encoder_rate_call')
    assert bl_target(call, word(corpus, call)) == symbol('cfgstore_get24')
    start = symbol('movie_encoder_row_match')
    assert start < call < start + 0x200


def test_the_movie_task_reads_the_type_byte_of_the_record_settings(corpus):
    offset = define('FM_MOVIE_ENCODER_XP4_TYPE_OFFSET')
    assert movw_movt(corpus, TYPE_READ, 3) + 4 == symbol('movie_record_settings_pointer')
    assert word(corpus, TYPE_READ + 8) == 0xe5933004                  # ldr r3,[r3,#4]
    assert word(corpus, TYPE_READ + 12) == 0xe5d30000 | offset         # ldrb r0,[r3,#offset]
    assert bl_target(TYPE_READ + 16, word(corpus, TYPE_READ + 16)) == JUDGE_4K


@pytest.mark.parametrize('judge, name', [(JUDGE_4K, JUDGE_4K_NAME), (JUDGE_FHD, JUDGE_FHD_NAME)])
def test_the_judges_are_the_named_ones(corpus, judge, name):
    use, text = name
    address = movw_movt(corpus, use, 0)
    assert corpus.read(address, len(text) + 1) == text + b'\0'


def test_the_4k_judge_accepts_exactly_the_target_uhd_types(corpus):
    # sub r0,r0,#1; cmp r0,#6; ldrls pc,[pc,r0,lsl #2]; b <log>; then one case word for each type 1..7.
    assert [word(corpus, JUDGE_4K + 4 * n) for n in range(3)] == [0xe2400001, 0xe3500006, 0x979ff100]
    accepted = {kind for kind in range(1, 8) if returns(corpus, word(corpus, JUDGE_4K + 0x10 + 4 * (kind - 1)))}
    first, last = define('FM_MOVIE_ENCODER_XP4_UHD_FIRST_TYPE'), define('FM_MOVIE_ENCODER_XP4_UHD_LAST_TYPE')
    assert accepted == set(range(first, last + 1))


def test_the_full_hd_judge_accepts_exactly_the_target_full_hd_type(corpus):
    # cmp r0,#1; beq <return 1>; bcc <log>; cmp r0,#7; bhi <log>; then return 0 for 2..7.
    assert word(corpus, JUDGE_FHD) == 0xe3500000 | define('FM_MOVIE_ENCODER_XP4_FULL_HD_TYPE')
    beq = word(corpus, JUDGE_FHD + 4)
    assert beq & 0xff000000 == 0x0a000000
    assert returns(corpus, JUDGE_FHD + 4 + 8 + (beq & 0xffffff) * 4)
    assert word(corpus, JUDGE_FHD + 8) & 0xff000000 == 0x3a000000      # bcc: type 0 is no movie type
    assert word(corpus, JUDGE_FHD + 12) == 0xe3500007
    assert word(corpus, JUDGE_FHD + 16) & 0xff000000 == 0x8a000000     # bhi: past 7 neither
    assert not returns(corpus, JUDGE_FHD + 20)
