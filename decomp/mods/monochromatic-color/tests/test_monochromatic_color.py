"""monochromatic-color: the stock X70 region serializer and packer, run with the mod linked.

A toned monochrome still must get exactly stock SEPIA's hue-stage words except for bank 0's
vector. Stock ARM runs in FirmwareHarness (lib/tests/native_ui_fixture.py); the X-E2S build is
checked for the same hook instruction.
"""
import json
import struct
import subprocess
import sys
from pathlib import Path

MOD = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest  # noqa: E402
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture  # noqa: E402

SERIALIZE, PACK = 0x1095288, 0x9383d8          # scan_serialize_configuration, hw_image_extended_config_pack
REGION = 0xf24                                  # region block in the serializer record (FFF44500..578)
LUMA_FILTER_MODE = 0x40                         # option word gating the hooked call
LUMA_BANDS_MODE = 0x3c                          # option word gating the luma-band call (+0x270)
BANDS = slice(0x60 // 4, 0x78 // 4)             # FFF44560..74: luma bounds and five bands
HUE_MODE = 0x44                                 # template mode 17: stock sets it for SEPIA only
PROVIA, MONOCHROME, SEPIA = 0, 2, 3             # processing film indices (scan option +0x108)
ACROS = 20                                      # native value of the first ACROS film (+0x114)
STAGE = 0x1000                                  # FFF44500 bit 12
TINT = json.loads((MOD / 'tint.json').read_text())
UI_MODE, SHOOTING, PLAYBACK = 0xcbd3e0, 3, 4   # X70 current UI mode byte (lib/resources/native-state)
MAKER_SETTING = 0x1f02


def symbol(build, name):
    from elftools.elf.elffile import ELFFile
    with (build / 'mods.elf').open('rb') as stream:
        return ELFFile(stream).get_section_by_name('.symtab').get_symbol_by_name(name)[0]['st_value']


def run(fixture, film, selected=0, mode=SHOOTING):
    """FFF44500..578 words after one serialization, in UI mode `mode`."""
    fixture.h.write(UI_MODE, bytes([mode]))
    fixture.h.write(fixture.dev, bytes(0x400))
    fixture.put(fixture.dev + LUMA_FILTER_MODE, 1)
    fixture.put(fixture.dev + LUMA_BANDS_MODE, 1)
    fixture.put(fixture.dev + HUE_MODE, int(film == SEPIA))
    fixture.put(fixture.dev + 0x108, film)
    fixture.put(fixture.dev + 0x114, selected)
    record, words = fixture.h.alloc(0x1100), fixture.h.alloc(0x80)
    fixture.h.write(record, bytes(0x1100))
    fixture.call(SERIALIZE, (fixture.dev, record))
    fixture.call(PACK, (record + REGION, words))
    return struct.unpack('<31I', fixture.h.read(words, 124))


def settings(fixture, build, text):
    data = text.encode()
    return fixture.call(symbol(build, 'monochromatic_decode'),
                        (fixture.h.alloc(len(data) + 1, data=data + b'\0'), len(data)), max_instructions=40_000_000)


def encoded(fixture, build):
    out = fixture.h.alloc(64)
    writer = fixture.h.alloc(36, data=struct.pack('<9I', out, 64, 0, 0, 0, 0, 0, 0, 0))
    status = fixture.call(symbol(build, 'monochromatic_encode'), (writer,))
    return status, fixture.h.read(out, struct.unpack('<I', fixture.h.read(writer + 8, 4))[0]).decode()


def vector(cr, cb):
    return (cr & 0x1fff) | (cb & 0x1fff) << 16


def tint(wc, mg):
    """tint.json's (Cr, Cb) for one setting: the two axes' rows added."""
    a, b = TINT['warm_cool'][wc + 9], TINT['magenta_green'][mg + 9]
    return a[0] + b[0], a[1] + b[1]


def test_generated_header_is_current():
    subprocess.run([sys.executable, str(MOD / 'generate.py'), '--check'], check=True)


def test_toned_monochrome_is_sepia_with_its_own_vector():
    build = modtest.runtime('monochromatic-color')
    stock, mod = NativeFixture(), NativeFixture(build, extra_sections=('overlay4a',))
    sepia = run(stock, SEPIA)
    assert sepia[0] & STAGE and sepia[0x4c // 4] == vector(136, -120), [hex(w) for w in sepia]

    # 0, 0 and color films run stock.
    for film, selected in ((MONOCHROME, 0), (PROVIA, 0), (SEPIA, 0)):
        assert run(mod, film, selected) == run(stock, film, selected)
    mono = run(stock, MONOCHROME)
    assert not mono[0] & STAGE
    # Stock zeroes MONOCHROME's luma bands, which scale the stage's chroma; SEPIA keeps them.
    assert not any(mono[BANDS]) and all(sepia[BANDS][1:]), [hex(w) for w in sepia[BANDS]]
    untoned = {(film, selected): run(mod, film, selected)
               for film, selected in ((MONOCHROME, 0), (MONOCHROME, 2), (PROVIA, ACROS), (PROVIA, ACROS + 3))}

    for wc, mg in ((9, 0), (-9, 0), (0, 9), (0, -9), (3, -7)):
        text = '{' + ','.join([f'"warm_cool":{wc}'] * bool(wc) + [f'"magenta_green":{mg}'] * bool(mg)) + '}'
        assert settings(mod, build, text) == 1 and encoded(mod, build) == (0, text)
        assert run(mod, PROVIA) == run(stock, PROVIA)
        for film, selected in ((MONOCHROME, 0), (MONOCHROME, 2), (PROVIA, ACROS), (PROVIA, ACROS + 3)):
            words = run(mod, film, selected)
            cr, cb = tint(wc, mg)
            assert words[0] == mono[0] | STAGE, hex(words[0])
            # SEPIA's stage words with the toning vector in bank 0.
            expected = list(sepia[0x44 // 4: 0x60 // 4])
            expected[2] = vector(cr, cb)
            assert list(words[0x44 // 4: 0x60 // 4]) == expected, [hex(w) for w in words[0x44 // 4: 0x60 // 4]]
            # Warm puts R over B (Cr up, Cb down); green puts G over R and B (both down).
            assert wc == 0 or (cr - cb > 0) == (wc > 0)
            assert mg == 0 or (cr + cb < 0) == (mg > 0)
            # MONOCHROME takes SEPIA's luma bands; ACROS develops as film 0 and keeps its own.
            bands = sepia if film == MONOCHROME else untoned[film, selected]
            assert words[BANDS] == bands[BANDS], [hex(w) for w in words[BANDS]]
            others = [i for i in range(31) if not (i == 0 or 0x44 // 4 <= i < 0x78 // 4)]
            assert [words[i] for i in others] == [mono[i] for i in others]


def test_out_of_range_and_unknown_settings_are_refused():
    build = modtest.runtime('monochromatic-color')
    mod = NativeFixture(build, extra_sections=('overlay4a',))
    assert settings(mod, build, '{"warm_cool":4}') == 1
    for text in ('{"warm_cool":10}', '{"magenta_green":-10}', '{"warm_cool":1,"tint":2}', '[]', '{"warm_cool":"1"}'):
        assert settings(mod, build, text) == 0xffffffea, text
    assert encoded(mod, build) == (0, '{"warm_cool":4}'), 'a refused section changes nothing'


def test_raw_conversion_develops_with_the_shots_values():
    build = modtest.runtime('monochromatic-color')
    stock, mod = NativeFixture(), NativeFixture(build, extra_sections=('overlay4a',))
    sepia, mono = run(stock, SEPIA), run(stock, MONOCHROME)
    assert settings(mod, build, '{"magenta_green":-2}') == 1
    wc, mg = -4, 7
    entry = struct.pack('<HHIHH', MAKER_SETTING, 3, 1, (wc + 9) | (mg + 9) << 8, 0)
    directory = mod.h.alloc(14, data=struct.pack('<H', 1) + entry)
    mod.call(symbol(build, 'read_setting'), (directory, 0, 0, 14))
    mod.call(symbol(build, 'raw_open'), (0,))
    # RAW CONVERSION (playback) uses the RAF's values; shooting keeps its own.
    words = run(mod, MONOCHROME, mode=PLAYBACK)
    expected = list(sepia[0x44 // 4: 0x60 // 4])
    expected[2] = vector(*tint(wc, mg))
    assert words[0] == mono[0] | STAGE and list(words[0x44 // 4: 0x60 // 4]) == expected
    assert run(mod, MONOCHROME)[0x4c // 4] == vector(*tint(0, -2))
    mod.h.write(UI_MODE, bytes([PLAYBACK]))
    assert mod.call(symbol(build, 'shot_setting')) == (wc + 9) | (mg + 9) << 8, 'the converted JPEG records them'
    # A RAF without the tag opens at 0, 0: untoned.
    empty = mod.h.alloc(2, data=struct.pack('<H', 0))
    mod.call(symbol(build, 'read_setting'), (empty, 0, 0, 2))
    mod.call(symbol(build, 'raw_open'), (0,))
    assert run(mod, MONOCHROME, mode=PLAYBACK) == mono


def test_xe2s_build_hooks_the_same_instruction():
    build = modtest.shared('xe2s-111-tests')
    hooks = [w for w in modtest.load_manifest(build)['words'] if w['old'] == '0xe1a01006']
    assert [h['address'] for h in hooks] == ['0x010b92fc']
