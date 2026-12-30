"""X-T3 5.11 facts lib/movie-encoder/xp4 relies on, read from the stock image.

Resolves the firmware directory through tools.firmware_registry, reads declared
symbols from decomp/mods/targets/xt3-511.json, and checks without an emulator
or mod build:
- cfgstore_get24 (0x0111ed2c) composes cfgstore_get16 and read_cfgdata_byte;
- movie_encoder_rate_call (0x01f03c78) calls cfgstore_get24 and the clip-limit
  BL (0x01f03cc4) calls cfgstore_get16 inside movie_enc_table_apply (0x01f03b78),
  scaling through movie_fps_lookup;
- the 90-row encoder table at 0x02314ad8 uses the same four stock rate ids;
- unlike X-S10 and X-T4, X-T3 has no recmvJudgeMovieType* helpers and instead
  classifies byte +0xa00 of [movie_session_ctrl_ptr] inline as 4K {1, 2},
  Full HD {3}, and high-speed {5};
- the movie task compares [movie_session_ctrl_ptr] against the all-ones sentinel.
"""
import json
import struct
from pathlib import Path

import pytest

from tools import firmware_registry as registry
from tools.bringup.locators.corpus import Corpus

FIRMWARE = 'xt3-511'
MODS = Path(__file__).resolve().parents[4]
TARGET = json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())

CFGSTORE_GET24 = 0x0111ed2c
RATE_CALL = 0x01f03c78
CLIP_LIMIT_CALL = 0x01f03cc4
ROW_MATCH_CALL = 0x01efb084
ENCODER_TABLE = 0x02314ad8
ENCODER_ROWS = 90
ENCODER_ROW_BYTES = 0x40
RATE_IDS = {0x8e8f, 0x8e8c, 0x8e89, 0x8e86}
TYPE_OFFSET = 0xa00
UHD_TYPES = (1, 2)
FULL_HD_TYPE = 3
HS_TYPE = 5
INLINE_4K_CHECK = 0x01ef8d64
INLINE_4K_BRANCH_TARGET = 0x01ef8e4c
INLINE_FHD_HS_CHECK = 0x01ef8d9c
INLINE_FHD_HS_BRANCH_TARGET = 0x01ef8e54
FHD_OUTPUT_SETTING = 0x0114c1f4
INLINE_HS_READ = 0x01efb008
SENTINEL_CHECK = 0x01ef912c


def symbol(name):
    return int(TARGET['symbols'][name], 16)


@pytest.fixture(scope='module')
def corpus():
    try:
        image = Corpus(FIRMWARE)
        image.read(CFGSTORE_GET24, 4)
        return image
    except Exception as error:   # noqa: BLE001 - firmware image not present
        pytest.skip(f'needs the {FIRMWARE} stock image: {error}')


def word(corpus, at):
    return struct.unpack('<I', corpus.read(at, 4))[0]


def bl_target(at, value):
    assert value & 0xff000000 == 0xeb000000, f'{at:#x}: {value:#010x} is not an unconditional A32 BL'
    offset = value & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return at + 8 + offset * 4


def branch_target(at, value, opcode_prefix):
    assert value & 0xff000000 == opcode_prefix, f'{at:#x}: {value:#010x} unexpected branch opcode'
    offset = value & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return at + 8 + offset * 4


def movw_movt(corpus, at, register):
    """The constant a movw/movt pair at `at` materializes in `register`."""
    low, high = word(corpus, at), word(corpus, at + 4)
    assert low & 0xfff0f000 == 0xe3000000 | register << 12, f'{at:#x}: {low:#010x} is no movw r{register}'
    assert high & 0xfff0f000 == 0xe3400000 | register << 12, f'{at + 4:#x}: {high:#010x} is no movt r{register}'
    return ((high & 0xf0000) << 12 | (high & 0xfff) << 16) | (low & 0xf0000) >> 4 | low & 0xfff


def test_target_matches_registry_sha256():
    entry = registry.load(FIRMWARE)
    assert TARGET['firmware'] == FIRMWARE
    assert TARGET['firmware_sha256'] == entry['source']['sha256']


def test_cfgstore_get24_composes_get16_and_read_cfgdata_byte(corpus):
    assert word(corpus, CFGSTORE_GET24) == 0xe92d4830
    assert bl_target(CFGSTORE_GET24 + 0xc, word(corpus, CFGSTORE_GET24 + 0xc)) == symbol('cfgstore_get16')
    assert bl_target(CFGSTORE_GET24 + 0x18, word(corpus, CFGSTORE_GET24 + 0x18)) == symbol('read_cfgdata_byte')


def test_rate_and_clip_calls_inside_movie_enc_table_apply(corpus):
    start = symbol('movie_enc_table_apply')
    fps_lookup = symbol('movie_fps_lookup')

    assert start < RATE_CALL < start + 0x200
    assert bl_target(RATE_CALL, word(corpus, RATE_CALL)) == CFGSTORE_GET24
    assert bl_target(0x01f03c84, word(corpus, 0x01f03c84)) == fps_lookup
    assert bl_target(0x01f03c90, word(corpus, 0x01f03c90)) == fps_lookup

    assert start < CLIP_LIMIT_CALL < start + 0x200
    assert bl_target(CLIP_LIMIT_CALL, word(corpus, CLIP_LIMIT_CALL)) == symbol('cfgstore_get16')
    assert bl_target(ROW_MATCH_CALL, word(corpus, ROW_MATCH_CALL)) == start


def test_encoder_table_uses_the_four_stock_rate_ids(corpus):
    seen_rate_ids = set()
    for row in range(ENCODER_ROWS):
        entry = corpus.read(ENCODER_TABLE + row * ENCODER_ROW_BYTES, ENCODER_ROW_BYTES)
        assert entry[0] != 0xff, f'row {row} terminated early'
        seen_rate_ids.add(struct.unpack_from('<I', entry, 8)[0])
    assert corpus.read(ENCODER_TABLE + ENCODER_ROWS * ENCODER_ROW_BYTES, 1) == b'\xff'
    assert seen_rate_ids == RATE_IDS


def test_xt3_inlines_movie_type_classification_without_named_judges(corpus):
    assert corpus.strings('recmvJudgeMovieType4kMovie') == []
    assert corpus.strings('recmvJudgeMovieTypeFhdMovie') == []


def test_movie_type_offset_and_inline_4k_fhd_hs_classification(corpus):
    # Inline 4K check: (type - 1) <= 1 (types 1 and 2) -> bl movie_4k_output_setting.
    assert word(corpus, INLINE_4K_CHECK) == 0xe5d33000 | TYPE_OFFSET
    assert word(corpus, INLINE_4K_CHECK + 4) == 0xe2433000 | UHD_TYPES[0]
    assert word(corpus, INLINE_4K_CHECK + 8) == 0xe6ef3073
    assert word(corpus, INLINE_4K_CHECK + 12) == 0xe3530000 | (UHD_TYPES[1] - UHD_TYPES[0])
    assert branch_target(INLINE_4K_CHECK + 20, word(corpus, INLINE_4K_CHECK + 20), 0x9a000000) == INLINE_4K_BRANCH_TARGET
    assert bl_target(INLINE_4K_BRANCH_TARGET, word(corpus, INLINE_4K_BRANCH_TARGET)) == symbol('movie_4k_output_setting')

    # Inline FHD/HS check: ((type - 3) & 0xfd) == 0 (types 3 and 5) -> bl FHD output setting.
    assert word(corpus, INLINE_FHD_HS_CHECK) == 0xe5d33000 | TYPE_OFFSET
    assert word(corpus, INLINE_FHD_HS_CHECK + 4) == 0xe2433000 | FULL_HD_TYPE
    assert word(corpus, INLINE_FHD_HS_CHECK + 8) == 0xe3130000 | (0xff ^ (HS_TYPE - FULL_HD_TYPE))
    assert branch_target(INLINE_FHD_HS_CHECK + 16, word(corpus, INLINE_FHD_HS_CHECK + 16), 0x0a000000) == INLINE_FHD_HS_BRANCH_TARGET
    assert bl_target(INLINE_FHD_HS_BRANCH_TARGET, word(corpus, INLINE_FHD_HS_BRANCH_TARGET)) == FHD_OUTPUT_SETTING

    # Inline HS check before movie_enc_table_apply: type 5 sets +0x5a5 = 1, leaving type 3 as FHD.
    assert movw_movt(corpus, INLINE_HS_READ, 3) + 4 == symbol('movie_session_ctrl_ptr')
    assert word(corpus, INLINE_HS_READ + 8) == 0xe5933004
    assert word(corpus, INLINE_HS_READ + 12) == 0xe5d33000 | TYPE_OFFSET
    assert word(corpus, INLINE_HS_READ + 16) == 0xe3530000 | HS_TYPE


def test_record_settings_pointer_uses_all_ones_sentinel(corpus):
    assert movw_movt(corpus, SENTINEL_CHECK, 3) + 4 == symbol('movie_session_ctrl_ptr')
    assert word(corpus, SENTINEL_CHECK + 8) == 0xe5933004
    assert word(corpus, SENTINEL_CHECK + 12) == 0xe3730001   # cmn r3, #1
