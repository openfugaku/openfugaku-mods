"""X-S10 3.11 facts SUNSET FLASH builds on, read from the stock image.

Static checks, no build and no emulator:
- the hooked call hands stock's conversion the shooting side's own copy of the settings, not $INPUT;
- the setters of $INPUT store the bytes the target declares, at the same offsets the conversion reads;
- stock's flash mode mapping refuses every flash kind lib/exposure/xp4/flash-background does not know.
"""
import json
import struct
from functools import cache
from pathlib import Path

import pytest

FIRMWARE = 'xs10-311'
ROOT = Path(__file__).resolve().parents[4]
INPUT, COPY = 0x01b880a0, 0x02925b7c
INPUT_COPIER = 0x0222baf0
# define suffix: the $INPUT setter that stores the byte
SETTERS = {'FLASH_KIND': 0x0115a044, 'FLASH_WIRELESS': 0x0115a1dc, 'FLASH_PATTERN': 0x0115a264,
           'FLASH_COMPENSATION': 0x0115a2ec, 'FLASH_TTL_MODE': 0x0115a66c, 'COMPENSATION': 0x011551d0,
           'SHUTTER_TYPE': 0x011555e4, 'ISO': 0x01154a04, 'SLOWEST_SHUTTER': 0x01154b34, 'FOCUS_MODE': 0x011535bc,
           'EYES': 0x01155430, 'SINGLE_AF_PRIORITY': 0x0115381c, 'CONTINUOUS_AF_PRIORITY': 0x011538b4}
FACE_CHOICE_SETTER, FACE_CHOICE = 0x01155398, 0x40b
NAMES = 0x0144221c                           # MODE_SHUTTER_SPEED_1_4, then the others in the order of their values
FACE_COPIES = 0x02197dbc, 0x02197f20         # stock's two hand-overs: ldrb, strb


@cache
def target():
    return json.loads((ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json').read_text())


@pytest.fixture(scope='module')
def corpus():
    try:
        from tools.bringup.locators.corpus import Corpus
        corpus = Corpus(FIRMWARE)
        corpus.read(INPUT_COPIER, 4)
        return corpus
    except Exception as error:   # noqa: BLE001 - firmware image not present
        pytest.skip(f'needs the {FIRMWARE} stock image: {error}')


def word(corpus, address):
    return corpus.words(address, 1)[0]


def symbol(name):
    return int(target()['symbols'][name], 16)


def offset(name):
    return int(target()['defines'][f'FM_EXPOSURE_XP4_{name}'], 16)


def immediate(value):
    return ((value >> 4) & 0xf000) | (value & 0xfff)


def bl_target(corpus, address):
    value = word(corpus, address)
    assert value >> 24 == 0xeb, f'{address:#x} holds {value:#010x}, not an unconditional BL'
    return address + 8 + 4 * ((value & 0xffffff) - ((value & 0x800000) << 1))


def test_the_hooked_call_converts_the_shooting_sides_copy(corpus):
    call = symbol('shooting_settings_convert_call')
    assert bl_target(corpus, call) == symbol('shooting_settings_convert')
    low, high = corpus.words(call - 12, 2)
    assert low & 0x0ff0f000 == 0x03001000 and high & 0x0ff0f000 == 0x03401000   # movw/movt r1
    assert immediate(high) << 16 | immediate(low) == COPY != INPUT


def test_the_conversion_reads_nine_stack_words_at_most(corpus):
    """FM_ExposureXp4_convert passes nine on. The entry keeps its frame at fp = sp + 0x20 after nine pushes."""
    entry = symbol('shooting_settings_convert')
    assert list(corpus.words(entry, 2)) == [0xe92d4ff0, 0xe28db020]
    end = entry + 4
    while word(corpus, end) != 0xe92d4ff0 and end < entry + 0x2000:
        end += 4
    reads = [value & 0xfff for value in corpus.words(entry, (end - entry) // 4)
             if value & 0x0f3f0000 == 0x051b0000 and value & 0x00800000]        # ldr/ldrb rX, [fp, #+n]
    assert reads and max(reads) <= 4 + 4 * 8, [hex(at) for at in reads]


@pytest.mark.parametrize('name', SETTERS)
def test_input_setters_store_at_the_declared_offsets(corpus, name):
    entry = SETTERS[name]
    body = list(corpus.words(entry, 40))
    base = [immediate(low) | immediate(high) << 16 for low, high in zip(body, body[1:])
            if low & 0x0ff00000 == 0x03000000 and high & 0x0ff00000 == 0x03400000
            and (low >> 12) & 15 == (high >> 12) & 15]
    assert INPUT in base, [hex(value) for value in base]
    stores = [value & 0xfff for value in body if value & 0x0ffff000 == 0x05c34000]   # strb r4, [r3, #offset]
    assert stores[0] == offset(name), [hex(at) for at in stores]


def test_stock_refuses_a_flash_mode_for_no_flash(corpus):
    """0x012cc9c0 answers 6 (no flash) for a flash kind other than 1, 2 and 3."""
    start = 0x012cc9c0
    assert word(corpus, start + 12) == 0xe3500002    # cmp r0, #2
    assert word(corpus, start + 20) == 0xe3500003    # cmp r0, #3
    assert word(corpus, start + 28) == 0xe3500001    # cmp r0, #1
    assert word(corpus, start + 32) == 0x13a00006    # movne r0, #6


def test_stock_hands_the_face_detection_choice_to_the_byte_the_conversion_reads(corpus):
    faces = offset('FACES')
    assert faces == FACE_CHOICE - 1
    assert 0xe5c34000 | FACE_CHOICE in list(corpus.words(FACE_CHOICE_SETTER, 40))   # strb r4, [r3, #0x40b]
    for at in FACE_COPIES:
        assert list(corpus.words(at, 2)) == [0xe5d32000 | FACE_CHOICE, 0xe5c32000 | faces]
    assert word(corpus, 0x012cee68) == 0xe5d50000 | faces   # ldrb r0, [r5, #0x40a]


def test_the_slowest_shutter_speeds_are_stocks(corpus):
    """lib/exposure/xp4/flash-background lists 15 speeds by value; stock's names for the values are 1_4 to 1_500, then AUTO."""
    source = (ROOT / 'decomp/mods/lib/exposure/xp4/flash-background/flash_background.c').read_text()
    speeds = source.split('slowest_shutters[] = {')[1].split('}')[0].split(', ')
    names, at = [], NAMES
    while len(names) < 16:
        text = corpus.read(at, 32).split(b'\0')[0].decode('ascii')
        names.append(text)
        at += (len(text) + 4) & ~3
    assert names == [f'MODE_SHUTTER_SPEED_1_{speed}' for speed in speeds] + ['MODE_SHUTTER_SPEED_AUTO']
