"""X-S10 3.11 facts VIDEO BITRATE builds on, read from the stock image.

Static checks, no build and no emulator:
- the MOVIE SETTING list that lib/menu-movie extends (recmenu_movie_table, its
  rows and resources, located from the X-T3 5.11 twin) is the table the
  UI_MENU_TBLID enum names UIMENUCOM_RECMENU_MOVIE_TBL, and its last row is
  MIC/REMOTE RELEASE (key 0x1eb), the row VIDEO BITRATE's rows follow;
- the movie position's menu has its own MOVIE SETTING list, the one the target declares as
  section_lists.movie_position: UIMENUCOM_MOVIEMENU_MOVIE_TBL under MOVIEMENU_TAB_TBL, 20 rows;
- the encoder table match scales the rate it reads at movie_encoder_rate_call
  and stores it at +0x608, and the recording setup copies +0x608 into
  movie_encoder_params +0x10 at five sites without narrowing it;
- the stock BIT RATE menu offers three keys, whose stored choices are 2, 1
  and 0, and the encoder table gives each choice one rate id.
"""
import json
import struct
from pathlib import Path

import pytest
from tools import firmware_registry, stock_facts

FIRMWARE = 'xs10-311'
ROOT = Path(__file__).resolve().parents[4]
TARGET = ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json'
FACTS = stock_facts.firmware_file(firmware_registry.load('xs10-311'), 'facts.json')
END_KEY = 0x7ffffffe
HEADER = struct.Struct('<HBBHHIIIIII')   # index, kind, flags, property, reserved, per page, 0, parent, rows,
                                          # resources, id (xp4_menu_tables)
TABLE = 'UI_MENU_TBLID_UIMENUCOM_'
# The X-S10 MOVIE SETTING list in stock order: key, child table, the child's setting.
MOVIE_ROWS = (
    (0x1e4, 'RECMENU_MOVIE_MOVIE_MODE_TBL', 'UI_SETP_MOVIE_MODE_MENU'),
    (0x1e5, 'RECMENU_MOVIE_MOVIE_FILE_FORMAT_TBL', 'UI_SETP_MOVIE_FILE_FORMAT'),
    (0x1e6, 'RECMENU_MOVIE_FHD_HIGHSPEED_MOVIE_TBL', 'UI_SETP_HS_MOVIE_MODE'),
    (0x1e8, 'RECMENU_MOVIE_BLURRING_MOVIE_TBL', 'UI_SETP_BLURRING_MOVIE'),
    (0x1e9, 'RECMENU_MOVIE_BLUR_CORRECTION_TBL', 'UI_SETP_BLUR_CORRECTION_MOVIE'),
    (0x1ea, 'RECMENU_AUDIO_TBL', 'UI_SETP_AUDIO_SETTING'),
    (0x1eb, 'RECMENU_MOVIE_MIC_REMOTE_TBL', 'UI_SETP_MIC_REMOTE'),
)

# The recording setup 0x022dee64 (it logs recmvfSetClibSessionParam).
SETUP, SETUP_END = 0x022dee64, 0x022df6e0
SETUP_NAME = 0x026992e8, b'recmvfSetClibSessionParam'
NAME_USE = 0x022def20          # after movw/movt r0 of the name at 0x022def18
LOAD_0x608 = 0xe5922608          # ldr r2,[r2,#0x608]; r2 = [ctx +0x6018]
LOADS = (0x022df284, 0x022df368, 0x022df3a0, 0x022df41c, 0x022df6ac)
# 0x022df41c's path converts the rate when [ctx +0x6018] +0x5f5 is 2 (cmp r12,#2 at 0x022df410).
CONVERT = {0x022df410: 0xe35c0002, 0x022df420: 0x01a01522, 0x022df424: 0x03a02ffa, 0x022df428: 0x00020192}
CLEAR_CALL, CLEAR = 0x022df650, 0x012a9340          # memset(params, 0, 0x3c)
PASS_CALL, PASS = 0x022df508, 0x011f745c            # hands params to the encoder driver

BPS_TABLE, SETP_MOVIE_BITRATE = 0x01552070, 0x3f9   # the stock BIT RATE list and its setting
ENCODER_TABLE, ENCODER_ROWS = 0x027a0dbc, 96        # the table movie_encoder_row_match walks


@pytest.fixture(scope='module')
def corpus():
    try:
        from tools.bringup.locators.corpus import Corpus
        corpus = Corpus(FIRMWARE)
        corpus.read(SETUP, 4)
        return corpus
    except Exception as error:   # noqa: BLE001 - firmware image not present
        pytest.skip(f'needs the {FIRMWARE} stock image: {error}')


def word(corpus, address):
    return corpus.words(address, 1)[0]


def symbol(name):
    return int(json.loads(TARGET.read_text())['symbols'][name], 16)


def located(name):
    """An address the sibling locator published in the body's facts document."""
    return json.loads(FACTS.read_text())['facts']['mod_symbols']['value']['symbols'][name]['address']


def bl_target(address, value):
    assert value & 0xff000000 == 0xeb000000, f'{address:#x}: {value:#010x} is not an unconditional A32 BL'
    offset = value & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return address + 8 + offset * 4


def materialized(corpus, address, register, back=8):
    """The movw/movt value written to `register` within `back` words before `address`."""
    low = high = None
    for at in range(address - 4 * back, address, 4):
        value = word(corpus, at)
        if (value >> 12) & 0xf != register or value >> 28 != 0xe:
            continue
        immediate = ((value >> 4) & 0xf000) | (value & 0xfff)
        if value & 0x0ff00000 == 0x03000000:
            low, high = immediate, None
        elif value & 0x0ff00000 == 0x03400000 and low is not None:
            high = immediate
    assert low is not None and high is not None, f'no movw/movt of r{register} before {address:#x}'
    return high << 16 | low


def table_names(corpus):
    from tools.bringup.locators import xp4_menu_tables
    return xp4_menu_tables.table_ids(corpus)


def test_movie_table_is_the_named_recmenu_movie_table(corpus):
    ids = table_names(corpus)
    layout = json.loads(TARGET.read_text())['menu_layout']
    array = int(layout['table_array'], 16)
    table = located('recmenu_movie_table')
    index, kind, flags, _, reserved, per_page, _, parent, rows, resources, ident = HEADER.unpack(
        corpus.read(table, HEADER.size))
    assert ident == index == ids[TABLE + 'RECMENU_MOVIE_TBL']
    assert word(corpus, array + 4 * ident) == table
    assert word(corpus, array + 4 * ids[TABLE + 'RECMENU_TAB_TBL']) == parent
    assert (kind, flags, reserved, per_page) == (0, 0, 0, 8)
    assert (rows, resources) == (located('recmenu_movie_rows'), located('recmenu_movie_resources'))
    assert layout['list_heads']['movie'] == 'recmenu_movie_table'


def test_movie_rows_end_with_mic_remote_release(corpus):
    from tools.bringup.locators import menu_data
    names = {value: name for name, value in table_names(corpus).items()}
    settings = {value: name for name, value in menu_data.setting_names(corpus).items()}
    array = int(json.loads(TARGET.read_text())['menu_layout']['table_array'], 16)
    base, found = located('recmenu_movie_rows'), []
    for index in range(16):
        key, child = struct.unpack('<II', corpus.read(base + 8 * index, 8))
        if key == END_KEY:
            break
        header = HEADER.unpack(corpus.read(child, HEADER.size))
        assert word(corpus, array + 4 * header[10]) == child
        found.append((key, names[header[10]].removeprefix(TABLE), settings[header[3]]))
    else:
        pytest.fail('the movie rows have no end key')
    assert tuple(found) == MOVIE_ROWS
    # One 12-word resource record a row, sharing the first word as every stock list does.
    records = corpus.words(located('recmenu_movie_resources'), 12 * len(found))
    assert len({records[12 * row] for row in range(len(found))}) == 1


def test_the_movie_position_list_is_the_movie_menus_movie_setting(corpus):
    ids = table_names(corpus)
    target = json.loads(TARGET.read_text())
    layout = target['menu_layout']
    declared = layout['section_lists']['movie_position']
    assert declared['table'] == 'UIMENUCOM_MOVIEMENU_MOVIE_TBL' and target['defines']['XPP_MENU_MOVIE_POSITION'] == '0x1'
    array = int(layout['table_array'], 16)
    table = word(corpus, array + 4 * ids[TABLE + 'MOVIEMENU_MOVIE_TBL'])
    index, kind, flags, prop, reserved, per_page, _, parent, rows, resources, ident = HEADER.unpack(
        corpus.read(table, HEADER.size))
    assert ident == index == ids[TABLE + 'MOVIEMENU_MOVIE_TBL']
    assert parent == word(corpus, array + 4 * ids[TABLE + 'MOVIEMENU_TAB_TBL'])
    # The same screen kind and property as the still menu's list, whose rows it repeats.
    still = HEADER.unpack(corpus.read(located('recmenu_movie_table'), HEADER.size))
    assert (kind, flags, prop, reserved, per_page) == still[1:6]
    keys = []
    while (key := word(corpus, rows + 8 * len(keys))) != END_KEY:
        keys.append(key)
        assert len(keys) < 32, 'the rows have no end key'
    assert len(keys) == 20
    # One 12-word record a row; the caption, different in every row, is in the declared word.
    records = [corpus.words(resources + 48 * row, 12) for row in range(len(keys))]
    assert len({record[0] for record in records}) == 1
    assert len({record[declared['label_word']] for record in records}) == len(keys)


def test_row_match_stores_the_scaled_rate_at_0x608(corpus):
    call = symbol('movie_encoder_rate_call')
    assert bl_target(call, word(corpus, call)) == symbol('cfgstore_get24')
    # rate * fps(+0x5c7) / fps(+0x5c6) << 10, all 32-bit, into [ctx +0x6018] +0x608.
    fps = bl_target(call + 0xc, word(corpus, call + 0xc))
    assert bl_target(call + 0x18, word(corpus, call + 0x18)) == fps
    assert [word(corpus, call + offset) for offset in (0x10, 0x1c, 0x24, 0x28)] == [
        0xe0060096,   # mul r6,r6,r0
        0xe733f016,   # udiv r3,r6,r0
        0xe1a03503,   # mov r3,r3,lsl #10
        0xe5823608,   # str r3,[r2,#0x608]
    ]


def test_recording_setup_passes_0x608_to_the_encoder_params(corpus):
    params = symbol('movie_encoder_params')
    assert corpus.read(SETUP_NAME[0], len(SETUP_NAME[1]) + 1) == SETUP_NAME[1] + b'\0'
    assert materialized(corpus, NAME_USE, 0, back=2) == SETUP_NAME[0]
    sites = [at for at in range(SETUP, SETUP_END, 4)
             if word(corpus, at) & 0x0ff00fff == 0x05900608 and word(corpus, at) >> 28 == 0xe]
    assert sites == list(LOADS)
    for site in LOADS:
        assert word(corpus, site) == LOAD_0x608
        store = site + (0x10 if site == 0x022df41c else 4)
        value = word(corpus, store)
        assert value & 0xfff0ffff == 0xe5802010, f'{store:#x}: {value:#010x} is not str r2,[rN,#0x10]'
        assert materialized(corpus, site, (value >> 16) & 0xf) == params
    for address, value in CONVERT.items():
        assert word(corpus, address) == value
    assert bl_target(CLEAR_CALL, word(corpus, CLEAR_CALL)) == CLEAR
    assert materialized(corpus, CLEAR_CALL, 0, back=2) == params
    assert word(corpus, CLEAR_CALL - 0x10) == 0xe3a0203c   # mov r2,#0x3c
    assert bl_target(PASS_CALL, word(corpus, PASS_CALL)) == PASS
    assert materialized(corpus, PASS_CALL, 0, back=2) == params


def test_stock_bit_rate_menu_offers_choices_2_1_and_0(corpus):
    """The menu's keys, through stock's own setting conversion, to the encoder table's rate ids."""
    header = HEADER.unpack(corpus.read(BPS_TABLE, HEADER.size))
    assert header[3] == SETP_MOVIE_BITRATE
    assert table_names(corpus)[TABLE + 'RECMENU_MOVIE_MOVIE_MODE_BPS_TBL'] == header[10]
    keys = []
    while word(corpus, header[8] + 8 * len(keys)) != END_KEY:
        keys.append(word(corpus, header[8] + 8 * len(keys)))
    rows = corpus.words(word(corpus, symbol('setp_conv_tables') + 4 * SETP_MOVIE_BITRATE), 16)
    # A conversion row is (key, any, stored choice, any).
    assert set(rows[1::2]) == {END_KEY}
    stored = dict(zip(rows[0::4], rows[2::4]))
    assert {key: stored[key] for key in keys} == {1: 2, 2: 1, 3: 0}
    rate_ids = {}
    for index in range(ENCODER_ROWS):
        row = corpus.read(ENCODER_TABLE + 0x40 * index, 0x40)
        rate_ids.setdefault(row[4], set()).add(struct.unpack_from('<I', row, 8)[0])
    assert corpus.read(ENCODER_TABLE + 0x40 * ENCODER_ROWS, 1) == b'\xff'
    assert rate_ids == {0: {0x8e8f}, 1: {0x8e8c}, 2: {0x8e89}, 3: {0x8e86}}
