"""X-T20 2.11 facts the movie-encoder provider relies on, read from the stock image.

The provider replaces two BLs in movie_encoder_row_match and selects streams by
the encoder table's rate ids (include/target/fm_movie_encoder_ids.h). This
checks, without an emulator: the call-site words and their callees, the two
getters' entry words, and that the id ranges select exactly the 4K and 1080p
rows of the table and no other row.
"""
import json
import re
import struct
from pathlib import Path

import pytest

FIRMWARE = 'xt20-211'
HERE = Path(__file__).resolve().parents[1]
MODS = Path(__file__).resolve().parents[4]
TABLE, ROW, ROWS = 0x1a2842c, 0x38, 25
PIXEL_UHD, PIXEL_FHD = (6, 7), (5,)


@pytest.fixture(scope='module')
def image():
    try:
        from tools.sd_boot import xpp_mods
        return xpp_mods.stock_image(FIRMWARE)
    except Exception as error:   # noqa: BLE001 - firmware input not present
        pytest.skip(f'needs the {FIRMWARE} stock image: {error}')


def word(image, address):
    return struct.unpack_from('<I', image, address)[0]


def bl_target(address, value):
    assert value & 0xff000000 == 0xeb000000, f'{address:#x}: {value:#010x} is not an unconditional A32 BL'
    offset = value & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return address + 8 + offset * 4


def symbols():
    return {name: int(value, 16) for name, value in
            json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())['symbols'].items()}


def rate_ranges():
    text = (HERE / 'include/target/fm_movie_encoder_ids.h').read_text()
    step = int(re.search(r'RATE_ID_STEP (\w+)u', text).group(1), 0)
    pairs = [(int(a, 16), int(b, 16)) for a, b in re.findall(r'\{(0x[0-9a-f]+)u, (0x[0-9a-f]+)u\}', text)]
    assert len(pairs) == 2
    return step, pairs   # FULL_HD, UHD


def test_call_sites_call_the_getters(image):
    s = symbols()
    assert bl_target(s['movie_encoder_rate_call'], word(image, s['movie_encoder_rate_call'])) == s['cfgstore_get24']
    assert bl_target(s['movie_encoder_clip_limit_call'],
                     word(image, s['movie_encoder_clip_limit_call'])) == s['cfgstore_get16']
    # Both sites lie in the matcher, which has no other call to either getter.
    start = s['movie_encoder_row_match']
    calls = [a for a in range(start, start + 0x108, 4)
             if word(image, a) >> 24 == 0xeb and bl_target(a, word(image, a)) in (s['cfgstore_get16'], s['cfgstore_get24'])]
    assert calls == [s['movie_encoder_rate_call'], s['movie_encoder_clip_limit_call']]


REMAIN_TABLE, REMAIN_ROW = 0x192bb90, 0x28


def test_remaining_time_reads_the_same_clip_limit_ids(image):
    # The UI caps the remaining seconds it hands to the record start with the
    # clip limit; the provider must raise that read too.
    s = symbols()
    site = s['movie_remain_clip_limit_call']
    assert bl_target(site, word(image, site)) == s['cfgstore_get16']
    assert word(image, site - 4) == 0x05940010   # ldreq r0, [r4, #0x10]
    assert word(image, site - 8) == 0x15940014   # ldrne r0, [r4, #0x14]
    clip_ids = {word(image, TABLE + row * ROW + field) for row in range(ROWS) for field in (0x10, 0x14)}
    remain_ids = set()
    row = REMAIN_TABLE
    while image[row] != 0xff:
        remain_ids |= {word(image, row + 0x10), word(image, row + 0x14)}
        row += REMAIN_ROW
    # Every encoder clip-limit id is read here too; the remaining table adds
    # only ids of the same halfword block (more VGA rows).
    assert clip_ids <= remain_ids
    assert all(min(clip_ids) <= i <= max(clip_ids) and i % 2 == 0 for i in remain_ids)


def test_getters_are_the_config_readers(image):
    s = symbols()
    assert word(image, s['cfgstore_get16']) == 0xe92d4830
    assert word(image, s['cfgstore_get24']) == 0xe92d4830
    # get24 = get16(id) | get8(id + 2) << 16
    assert bl_target(s['cfgstore_get24'] + 0xc, word(image, s['cfgstore_get24'] + 0xc)) == s['cfgstore_get16']


def test_rate_ids_select_exactly_the_4k_and_1080p_rows(image):
    step, (fhd, uhd) = rate_ranges()

    def stream(identifier):
        for index, (first, last) in enumerate((fhd, uhd)):
            if first <= identifier <= last and (identifier - first) % step == 0:
                return index
        return None
    seen = {0: set(), 1: set()}
    for row in range(ROWS):
        at = TABLE + row * ROW
        pixel = image[at + 1]
        width, height = struct.unpack_from('<HH', image, at + 4)
        rate_id = word(image, at + 0xc)
        expected = 1 if pixel in PIXEL_UHD else 0 if pixel in PIXEL_FHD else None
        assert stream(rate_id) == expected, (row, pixel, width, height, hex(rate_id))
        if expected is not None:
            seen[expected].add(rate_id)
            assert (width, height) == ((3840, 2160) if expected else (1920, 1088))
    assert image[TABLE + ROWS * ROW] == 0xff
    # Every id in each range is used by some row, so the range names no other value.
    assert seen[0] == set(range(fhd[0], fhd[1] + 1, step))
    assert seen[1] == set(range(uhd[0], uhd[1] + 1, step))
