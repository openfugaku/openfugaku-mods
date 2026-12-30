"""Static evidence for X-T4 2.12 movie-encoder / video-bitrate stock symbols.

Mirrors the X-S10 3.11 checks against X-T4 2.12 firmware bytes:
- cfgstore_get24 (0x01263c1c) matches the X-S10 3.11 body;
- movie_encoder_rate_call (0x0224dc18) is a BL to cfgstore_get24 inside
  movie_encoder_row_match (0x0224db10);
- recmvJudgeMovieType4kMovie (0x0223dc04) accepts exactly types {4, 5, 6, 7};
- recmvJudgeMovieTypeFhdMovie (0x0223dc64) accepts exactly type {1};
- the movie task loads the type byte from [movie_record_settings_pointer] + 0xa8c.
"""
import json
from pathlib import Path
import struct

import pytest

from tools import firmware_registry as registry
from tools.bringup.locators.corpus import Corpus
from tools import firmware_registry, stock_facts

ROOT = Path(__file__).resolve().parents[4]
ADDRESSES = stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'mod-stock-addresses.json')
JUDGE_4K = 0x0223dc04
JUDGE_4K_STR_USE, JUDGE_4K_NAME = 0x0223dc48, b'recmvJudgeMovieType4kMovie'
JUDGE_FHD = 0x0223dc64
JUDGE_FHD_STR_USE, JUDGE_FHD_NAME = 0x0223dc90, b'recmvJudgeMovieTypeFhdMovie'
TYPE_READ = 0x02242508
TYPE_OFFSET = 0x0a8c
RETURN_0, RETURN_1 = (0xe3a00000, 0xe12fff1e), (0xe3a00001, 0xe12fff1e)


def _corpus():
    try:
        return Corpus('xt4-212')
    except (registry.RegistryError, FileNotFoundError, ValueError) as error:
        pytest.skip(f'xt4-212 mapped bytes are not materialized: {error}')


def _word(corpus, address):
    return struct.unpack('<I', corpus.read(address, 4))[0]


def _bl_target(address, value):
    assert value & 0xff000000 == 0xeb000000, f'{address:#x}: {value:#010x} is not A32 BL'
    offset = value & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return address + 8 + offset * 4


def _beq_target(address, value):
    assert value & 0xff000000 == 0x0a000000, f'{address:#x}: {value:#010x} is not A32 BEQ'
    offset = value & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return address + 8 + offset * 4


def _movw_movt(corpus, address, register):
    low, high = _word(corpus, address), _word(corpus, address + 4)
    assert low & 0xfff0f000 == 0xe3000000 | register << 12
    assert high & 0xfff0f000 == 0xe3400000 | register << 12
    return ((high & 0xf0000) << 12 | (high & 0xfff) << 16) | (low & 0xf0000) >> 4 | low & 0xfff


def _returns(corpus, address):
    pair = (_word(corpus, address), _word(corpus, address + 4))
    assert pair in (RETURN_0, RETURN_1), f'{address:#x}: expected constant return'
    return pair == RETURN_1


def test_xt4_rate_call_and_row_match_call_cfgstore_get24():
    corpus = _corpus()
    symbols = json.loads(ADDRESSES.read_text())['addresses']
    cfg24 = int(symbols['cfgstore_get24'], 0)
    row_match = int(symbols['movie_encoder_row_match'], 0)
    rate_call = int(symbols['movie_encoder_rate_call'], 0)

    assert cfg24 == 0x01263c1c
    assert row_match == 0x0224db10
    assert rate_call == 0x0224dc18

    assert _word(corpus, cfg24) == 0xe92d4830       # push {r4, r5, fp, lr}
    assert _word(corpus, cfg24 + 0x1c) == 0xe1840800  # orr r0, r4, r0, lsl #16
    assert _word(corpus, row_match) == 0xe92d48f0   # push {r4, r5, r6, r7, fp, lr}
    assert row_match < rate_call < row_match + 0x200
    assert _word(corpus, rate_call - 4) == 0xe5950008  # ldr r0, [r5, #8]
    assert _bl_target(rate_call, _word(corpus, rate_call)) == cfg24


def test_xt4_movie_type_judges_and_record_settings_pointer():
    corpus = _corpus()
    symbols = json.loads(ADDRESSES.read_text())['addresses']
    settings_ptr = int(symbols['movie_record_settings_pointer'], 0)
    assert settings_ptr == 0x02e57934

    # Named judges
    for use, text in ((JUDGE_4K_STR_USE, JUDGE_4K_NAME), (JUDGE_FHD_STR_USE, JUDGE_FHD_NAME)):
        str_addr = _movw_movt(corpus, use, 0)
        assert corpus.read(str_addr, len(text) + 1) == text + b'\0'

    # 4K judge: sub r0,r0,#1; cmp r0,#6; ldrls pc,[pc,r0,lsl #2]; accepts original types 4..7
    assert [_word(corpus, JUDGE_4K + 4 * i) for i in range(3)] == [0xe2400001, 0xe3500006, 0x979ff100]
    accepted_4k = {
        idx + 1 for idx in range(7) if _returns(corpus, _word(corpus, JUDGE_4K + 0x10 + 4 * idx))
    }
    assert accepted_4k == {4, 5, 6, 7}

    # FHD judge: cmp r0,#1; beq returns_1; ...; accepts 1 and rejects 2..7
    assert _word(corpus, JUDGE_FHD) == 0xe3500001
    assert _beq_target(JUDGE_FHD + 4, _word(corpus, JUDGE_FHD + 4)) == JUDGE_FHD + 0x40
    assert _word(corpus, JUDGE_FHD + 0x0c) == 0xe3500007
    assert _word(corpus, JUDGE_FHD + 0x14) == 0xe3a00000
    assert _word(corpus, JUDGE_FHD + 0x40) == 0xe3a00001

    # Movie task reads [movie_record_settings_pointer] + 0xa8c and passes to JUDGE_4K
    assert _movw_movt(corpus, TYPE_READ, 3) + 4 == settings_ptr
    assert _word(corpus, TYPE_READ + 8) == 0xe5933004
    assert _word(corpus, TYPE_READ + 12) == 0xe5d30000 | TYPE_OFFSET
    assert _bl_target(TYPE_READ + 16, _word(corpus, TYPE_READ + 16)) == JUDGE_4K
