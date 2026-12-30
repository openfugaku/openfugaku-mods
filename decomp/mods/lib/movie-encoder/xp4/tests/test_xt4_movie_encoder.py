"""X-T4 2.12 facts lib/movie-encoder/xp4 relies on, read from the stock image.

Resolves the firmware directory through tools.firmware_registry and checks,
without an emulator or mod build:
- mod-stock-addresses.json matches the registry SHA-256 and carries the five
  symbols required by lib/movie-encoder/xp4;
- movie_encoder_rate_call calls cfgstore_get24 and the clip-limit BL calls
  cfgstore_get16, both inside movie_encoder_row_match (called at 0x02242f48);
- cfgstore_get24 composes cfgstore_get16;
- the 96-row encoder table at 0x026fde5c uses exactly the four stock rate ids;
- the movie task reads the type byte at 0xa8c of [movie_record_settings_pointer]
  and passes it to recmvJudgeMovieType4kMovie;
- the three named judges accept exactly {4..7} (4K), {1} (FHD), and {2, 3} (HS).
"""
import json
import struct
from pathlib import Path

import pytest

from tools import firmware_registry as registry
from tools import stock_facts
from tools.bringup.locators.corpus import Corpus

FIRMWARE = 'xt4-212'
TYPE_OFFSET = 0xa8c
FULL_HD_TYPE = 1
UHD_FIRST_TYPE = 4
UHD_LAST_TYPE = 7
HS_TYPES = {2, 3}
TYPE_READ = 0x0224281c
ROW_MATCH_CALL = 0x02242f48
CLIP_LIMIT_CALL = 0x0224dc64
ENCODER_TABLE = 0x026fde5c
ENCODER_ROWS = 96
ENCODER_ROW_BYTES = 0x40
RATE_IDS = {0x8e8f, 0x8e8c, 0x8e89, 0x8e86}
JUDGE_4K, JUDGE_4K_NAME = 0x0223dc04, (0x0223dc48, b'recmvJudgeMovieType4kMovie')
JUDGE_FHD, JUDGE_FHD_NAME = 0x0223dc64, (0x0223dc90, b'recmvJudgeMovieTypeFhdMovie')
JUDGE_HS, JUDGE_HS_NAME = 0x0223dcac, (0x0223dcf0, b'recmvJudgeMovieTypeHSMovie')
RETURN_0, RETURN_1 = (0xe3a00000, 0xe12fff1e), (0xe3a00001, 0xe12fff1e)   # mov r0,#0 or #1; bx lr

EXPECTED_ADDRESSES = {
    'cfgstore_get16': 0x01263bf4,
    'cfgstore_get24': 0x01263c1c,
    'movie_encoder_row_match': 0x0224db10,
    'movie_encoder_rate_call': 0x0224dc18,
    'movie_record_settings_pointer': 0x02e57934,
}


def stock_manifest():
    entry = registry.load(FIRMWARE)
    path = stock_facts.firmware_file(entry, 'mod-stock-addresses.json')
    return entry, json.loads(path.read_text())


def address(name):
    _, manifest = stock_manifest()
    return int(manifest['addresses'][name], 16)


@pytest.fixture(scope='module')
def corpus():
    try:
        image = Corpus(FIRMWARE)
        image.read(JUDGE_4K, 4)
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


def returns(corpus, at):
    pair = (word(corpus, at), word(corpus, at + 4))
    assert pair in (RETURN_0, RETURN_1), f'{at:#x}: no constant return'
    return pair == RETURN_1


def test_mod_stock_addresses_match_registry_and_required_symbols():
    entry, manifest = stock_manifest()
    assert manifest['firmware'] == FIRMWARE
    assert manifest['firmware_sha256'] == entry['source']['sha256']
    for name, expected in EXPECTED_ADDRESSES.items():
        assert int(manifest['addresses'][name], 16) == expected, name


def test_the_rate_and_clip_calls_read_cfgstore_inside_row_match(corpus):
    start = address('movie_encoder_row_match')
    rate_call = address('movie_encoder_rate_call')
    get16 = address('cfgstore_get16')
    get24 = address('cfgstore_get24')

    assert start < rate_call < start + 0x200
    assert bl_target(rate_call, word(corpus, rate_call)) == get24
    assert start < CLIP_LIMIT_CALL < start + 0x200
    assert bl_target(CLIP_LIMIT_CALL, word(corpus, CLIP_LIMIT_CALL)) == get16
    assert word(corpus, get24) == 0xe92d4830
    assert bl_target(get24 + 0xc, word(corpus, get24 + 0xc)) == get16
    assert bl_target(ROW_MATCH_CALL, word(corpus, ROW_MATCH_CALL)) == start


def test_the_encoder_table_uses_the_four_stock_rate_ids(corpus):
    seen_rate_ids = set()
    for row in range(ENCODER_ROWS):
        entry = corpus.read(ENCODER_TABLE + row * ENCODER_ROW_BYTES, ENCODER_ROW_BYTES)
        assert entry[0] != 0xff, f'row {row} terminated early'
        seen_rate_ids.add(struct.unpack_from('<I', entry, 8)[0])
    assert corpus.read(ENCODER_TABLE + ENCODER_ROWS * ENCODER_ROW_BYTES, 1) == b'\xff'
    assert seen_rate_ids == RATE_IDS


def test_the_movie_task_reads_the_type_byte_of_the_record_settings(corpus):
    assert movw_movt(corpus, TYPE_READ, 3) + 4 == address('movie_record_settings_pointer')
    assert word(corpus, TYPE_READ + 8) == 0xe5933004                  # ldr r3,[r3,#4]
    assert word(corpus, TYPE_READ + 12) == 0xe5d30000 | TYPE_OFFSET   # ldrb r0,[r3,#0xa8c]
    assert bl_target(TYPE_READ + 16, word(corpus, TYPE_READ + 16)) == JUDGE_4K


@pytest.mark.parametrize('judge, name', [
    (JUDGE_4K, JUDGE_4K_NAME),
    (JUDGE_FHD, JUDGE_FHD_NAME),
    (JUDGE_HS, JUDGE_HS_NAME),
])
def test_the_judges_are_the_named_ones(corpus, judge, name):
    use, text = name
    assert judge < use < judge + 0x60
    at = movw_movt(corpus, use, 0)
    assert corpus.read(at, len(text) + 1) == text + b'\0'


def test_the_4k_judge_accepts_exactly_the_uhd_types(corpus):
    # sub r0,r0,#1; cmp r0,#6; ldrls pc,[pc,r0,lsl #2]; b <log>; then one case word for each type 1..7.
    assert [word(corpus, JUDGE_4K + 4 * n) for n in range(3)] == [0xe2400001, 0xe3500006, 0x979ff100]
    accepted = {kind for kind in range(1, 8) if returns(corpus, word(corpus, JUDGE_4K + 0x10 + 4 * (kind - 1)))}
    assert accepted == set(range(UHD_FIRST_TYPE, UHD_LAST_TYPE + 1))


def test_the_full_hd_judge_accepts_exactly_the_full_hd_type(corpus):
    # cmp r0,#1; beq <return 1>; blo <log>; cmp r0,#7; bhi <log>; then return 0 for 2..7.
    assert word(corpus, JUDGE_FHD) == 0xe3500000 | FULL_HD_TYPE
    assert returns(corpus, branch_target(JUDGE_FHD + 4, word(corpus, JUDGE_FHD + 4), 0x0a000000))
    assert word(corpus, JUDGE_FHD + 8) & 0xff000000 == 0x3a000000      # blo: type 0 is no movie type
    assert word(corpus, JUDGE_FHD + 12) == 0xe3500007
    assert word(corpus, JUDGE_FHD + 16) & 0xff000000 == 0x8a000000     # bhi: past 7 neither
    assert not returns(corpus, JUDGE_FHD + 20)


def test_the_high_speed_judge_accepts_exactly_types_2_and_3(corpus):
    # sub r0,r0,#1; cmp r0,#6; ldrls pc,[pc,r0,lsl #2]; b <log>; then one case word for each type 1..7.
    assert [word(corpus, JUDGE_HS + 4 * n) for n in range(3)] == [0xe2400001, 0xe3500006, 0x979ff100]
    accepted = {kind for kind in range(1, 8) if returns(corpus, word(corpus, JUDGE_HS + 0x10 + 4 * (kind - 1)))}
    assert accepted == HS_TYPES
