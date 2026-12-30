"""COLOR CHROME skips an ACROS still only when that still was not toned: lib/films latches MONOCHROMATIC COLOR's
tone with each development, so a toned shot whose encode comes after an untoned development still runs the pass. Asked of the pass's own idle test (its lib/still-passes registration)."""
from pathlib import Path
import unittest

from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest  # noqa: E402
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture  # noqa: E402
from decomp.mods.lib.films.native_records import record

SPECS = ('color-chrome', 'monochromatic-color', 'film-sims', 'film-editor')
pytestmark = modtest.declared(SPECS, 'image', in_place=False)
ACROS = 20                           # lib/films identity
UI_MODE, SHOOTING = 0xcbd3e0, 3     # current UI mode byte: MONOCHROMATIC COLOR's shooting values apply


class AcrosTone(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.request_build(SPECS, 'image', in_place=False)
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def setUp(self):
        self.f = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'))
        self.f.h.stub(self.symbols['record_import_scan_stage_configuration'], 0,
                      label='Stock import: the test fills the options')

    def decode(self, decoder, text):
        data = text.encode()
        address = self.f.h.alloc(len(data) + 1, data=data + b'\0')
        self.assertEqual(self.f.call(self.symbols[decoder], (address, len(data)), max_instructions=40_000_000), 1)

    def tone(self, warm_cool):
        self.decode('monochromatic_decode', f'{{"warm_cool":{warm_cool}}}' if warm_cool else '{}')

    def develop(self, stage, options):
        """One still development: film_still_import names its stage, then the options are latched."""
        self.f.call(self.symbols['film_still_import'], (stage, options, 0, 0, 0))
        self.f.call(self.symbols['film_still_latch'], (options,))

    def test_a_toned_shot_encoded_after_an_untoned_development_runs_the_pass(self):
        s, h = self.symbols, self.f.h
        development = h.alloc(0x400)
        self.f.call(s['film_translate_filter'], (development + 0x114, ACROS))
        for offset, value in ((0x104, 1), (0xf4, 1), (0x198, 2)):
            self.f.put(development + offset, value)
        self.f.h.write(UI_MODE, bytes([SHOOTING]))
        self.decode('chrome_decode', '{"effect":"strong"}')
        self.tone(3)
        shots = h.alloc(0x4000), h.alloc(0x4000)
        self.develop(shots[0], development)                   # shot 1, toned
        self.tone(0)
        self.develop(shots[1], development)                   # shot 2, untoned, before shot 1 encodes
        toned = []
        for stage in shots:
            filed = self.f.call(s['film_still_encode'], (stage,))
            self.assertNotEqual(filed, 0)
            toned.append(record(h, filed)['toned'])
        self.assertEqual(toned, [1, 0], 'shot 1 (toned) runs COLOR CHROME, shot 2 (gray ACROS) skips it')


if __name__ == '__main__':
    unittest.main()
