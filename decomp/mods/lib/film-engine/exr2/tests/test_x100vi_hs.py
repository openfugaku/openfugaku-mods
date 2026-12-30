"""X100VI 1.31 highlight/shadow rows on this body's gain table (hs_tables, hs_scale.c).

"""
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest

from decomp.mods.lib.films import generate  # noqa: E402
from decomp.mods.lib.films.generate import HS_ENTRIES, HS_SLOT_OFFSET, X100VI_ENUMS, hs_tables  # noqa: E402
from tools.extract_x100vi_film_engine import recover, x100vi_source  # noqa: E402
from tools.extract_x100vi_film_params import FILM_MAP  # noqa: E402
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs  # noqa: E402

LIB = Path(__file__).resolve().parents[1]
INCLUDES = [f'-I{LIB / folder}' for folder in ('include', '../include', '../../event/include', '../../still-passes/include')]
# X70 1.10 stock H/S records: u32 id, 22 u16, stride 48; family 1 id = 20*rank(H) + 4*rank(S) + slot.
BANK, COUNT, STRIDE = 0xb5f89c, 236, 48
RANK = {0: 0, -2: 2, 2: 4}


class X100VIRows(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image = x100vi_source()[0]
        cls.rows, cls.film_rows, cls.ratio, cls.split, cls.strong = hs_tables(
            cls.image, [FILM_MAP.get(e, 0) for e in X100VI_ENUMS] + [generate.HS_STOCK_COLOR, generate.HS_STOCK_MONO])

    def test_film_rows(self):
        # ETERNA and BLEACH BYPASS share row 3; CLASSIC Neg. and every ACROS row 4.
        self.assertEqual(self.rows, [1, 2, 3, 4, 17, 22])
        self.assertEqual([self.rows[i] for i in self.film_rows], [3, 4, 3, 17, 22, 4, 4, 4, 4, 2, 1])
        self.assertEqual(self.split, [15, 12, 9, 6])

    def test_x70_family_1_is_x100vi_row_2_at_the_shared_points(self):
        """Every knot (b = 0, 64 ... 4096) and controls 3..15 of the 36 X70 DR-slot/H/S cells
        equal X100VI row 2 at HS_ENTRIES: the entry map and the slot offset."""
        u32, cfg = self.image.u32, self.image.cfg_value
        records = {}
        for i in range(u32(generate.HS_RECORD_COUNT)):
            raw = self.image.read(generate.HS_RECORDS + i*0x54, 0x54)
            records[struct.unpack_from('<I', raw)[0]] = struct.unpack_from('<40H', raw, 4)
        raw = StockInputs('x70-110').read(BANK, COUNT*STRIDE)
        x70 = {struct.unpack_from('<I', raw, i*STRIDE)[0]: struct.unpack_from('<22H', raw, i*STRIDE + 4)
               for i in range(COUNT)}

        def record(tone, slot):
            selector = cfg(u32(generate.HS_SELECTORS + (4 + generate.HS_ANCHOR_BANDS[tone])*4))  # row 2
            return records[cfg(u32(generate.HS_RECORD_IDS + ((selector-1)*7 + slot + HS_SLOT_OFFSET)*4))]
        shared = [0, *range(3, 16), 18, 21]
        for slot in range(4):
            split = cfg(u32(generate.HS_SPLIT + (7 + slot + HS_SLOT_OFFSET)*4))  # row 2
            for h in RANK:
                for s in RANK:
                    x100vi = [record(s, slot)[i] if i < split else record(h, slot)[i] for i in range(40)]
                    cell = x70[20*RANK[h] + 4*RANK[s] + slot]
                    self.assertEqual([cell[j] for j in shared], [x100vi[HS_ENTRIES[j]] for j in shared],
                                     (slot, h, s))


    def test_each_row_s_base_is_its_neutral_record_over_provia_s(self):
        """x100vi-stage-audit 3a: the port's H/S 0 table is PROVIA's; ratio[3] gives each film its own row's neutral
        record (row 4 for CLASSIC Neg. and ACROS, 3 ETERNA, 17 NOSTALGIC Neg., 22 REALA ACE), 1 for PROVIA's row."""
        u32, cfg = self.image.u32, self.image.cfg_value
        records = {}
        for i in range(u32(generate.HS_RECORD_COUNT)):
            raw = self.image.read(generate.HS_RECORDS + i*0x54, 0x54)
            records[struct.unpack_from('<I', raw)[0]] = struct.unpack_from('<40H', raw, 4)

        def neutral(row, slot):
            selector = cfg(u32(generate.HS_SELECTORS + ((row-1)*4 + generate.HS_ANCHOR_BANDS[0])*4))
            return records[cfg(u32(generate.HS_RECORD_IDS + ((selector-1)*7 + slot + HS_SLOT_OFFSET)*4))]
        for n, row in enumerate(self.rows):
            for slot in range(4):
                want = [round(1024*neutral(row, slot)[i]/neutral(1, slot)[i]) for i in HS_ENTRIES]
                self.assertEqual(self.ratio[n][slot][3], want, (row, slot))
        self.assertEqual({tuple(self.ratio[self.rows.index(1)][slot][3]) for slot in range(4)}, {(1024,)*22})
        acros = self.ratio[self.rows.index(4)][1][3]
        self.assertNotEqual(acros, [1024]*22)

    def test_strong_on_each_ported_row_is_the_x100vi_strong_record(self):
        """D RANGE PRIORITY STRONG on a ported film (film_export_value: x100vi_hs at -2/-2, then
        film_hs_strong_scale) lands on the row's own X100VI STRONG record, DR400 code 0 (band 3's B record),
        from PROVIA's DR400 neutral record standing for this body's neutral table (13-bit cap)."""
        u32, cfg = self.image.u32, self.image.cfg_value
        records = {}
        for i in range(u32(generate.HS_RECORD_COUNT)):
            raw = self.image.read(generate.HS_RECORDS + i*0x54, 0x54)
            records[struct.unpack_from('<I', raw)[0]] = struct.unpack_from('<40H', raw, 4)

        def record(row, band, pair, slot=generate.HS_DR400_SLOT):
            selector = cfg(u32(generate.HS_SELECTORS + ((row-1)*4 + band)*4 + pair*0x1f0))
            return records[cfg(u32(generate.HS_RECORD_IDS + ((selector-1)*7 + slot + HS_SLOT_OFFSET)*4))]
        slot = generate.HS_DR400_SLOT
        neutral = [record(1, generate.HS_ANCHOR_BANDS[0], 0)[i] for i in HS_ENTRIES]
        ported = sorted({self.film_rows[n] for n in range(len(X100VI_ENUMS))})
        table = lambda rows: ','.join('{' + ','.join(map(str, r)) + '}' for r in rows)
        with tempfile.TemporaryDirectory() as d:
            driver = Path(d)/'driver.c'
            driver.write_text(f'''#include <stdio.h>
#include "{LIB}/hs_scale.c"
static const unsigned short ratio[{len(ported)}][4][22] = {{{",".join("{" + table(self.ratio[n][slot]) + "}" for n in ported)}}};
static const unsigned short strong[{len(ported)}][22] = {{{table(self.strong[n] for n in ported)}}};
int main(void) {{
    unsigned int n, i;
    for (n = 0; n != {len(ported)}; ++n) {{
        unsigned short out[22] = {{{",".join(map(str, neutral))}}};
        film_hs_base(out, ratio[n]);
        film_hs_scale(out, -4, -4, ratio[n], {self.split[slot]});
        film_hs_strong_scale(out, strong[n]);
        for (i = 0; i != 22; ++i) printf("%u ", out[i]);
        printf("\\n");
    }}
    return 0;
}}''')
            exe = Path(d)/'driver'
            subprocess.run([os.environ.get('CC') or shutil.which('cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                            *INCLUDES, str(driver), '-o', str(exe)], check=True)
            lines = subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout.splitlines()
        for n, line in zip(ported, lines):
            row = self.rows[n]
            want = [min(0x1fff, record(row, generate.HS_STRONG_BAND, 1)[i]) for i in HS_ENTRIES]
            got = list(map(int, line.split()))
            for j, (g, w) in enumerate(zip(got, want)):
                self.assertLessEqual(abs(g - w), max(2, w // 200), (row, j, got, want))

    def test_half_steps_past_plus_2_are_the_firmware_blend(self):
        """+2.5, +3 and +3.5 (codes 13..15) have no records: 0x31388f8 blends band 0's A (+4) and B records,
        B being band 1's A (+2), by the byte weights at 0x365f250 (96, 64, 32), run here as stock A64.
        film_hs_extend from the +2 controls lands on its output for every ported row and DR slot."""
        from fujimod.emulator.aarch64_harness import Aarch64Image, Aarch64Inputs
        from fujimod.emulator.driver_harness import DriverHarness
        u32, cfg = self.image.u32, self.image.cfg_value
        records = {}
        for i in range(u32(generate.HS_RECORD_COUNT)):
            raw = self.image.read(generate.HS_RECORDS + i*0x54, 0x54)
            records[struct.unpack_from('<I', raw)[0]] = struct.unpack_from('<40H', raw, 4)

        def record(row, band, pair, slot):
            selector = cfg(u32(generate.HS_SELECTORS + ((row-1)*4 + band)*4 + pair*0x1f0))
            return records[cfg(u32(generate.HS_RECORD_IDS + ((selector-1)*7 + slot + HS_SLOT_OFFSET)*4))]
        blend, weights = 0x31388f8, 0x365f250
        inputs = Aarch64Inputs(images=(Aarch64Image('blend', blend, self.image.read(blend, 0xc0)),
                                       Aarch64Image('weights', weights, self.image.read(weights, 0x20), executable=False)),
                               stack=(0x300000, 0x304000), stack_pointer=0x303000, return_address=0x310000,
                               scratch=(0x320000, 0x330000))
        ported = sorted({self.film_rows[n] for n in range(len(X100VI_ENUMS))})
        cases, want = [], []
        for n in ported:
            row = self.rows[n]
            for slot in range(4):
                plus4, plus2 = record(row, 0, 0, slot), record(row, 0, 1, slot)
                self.assertEqual(plus2, record(row, 1, 0, slot), (row, slot))
                neutral, minus2 = record(row, 2, 0, slot), record(row, 2, 1, slot)
                split = generate.HS_ENTRIES[self.split[slot]]
                for code in (13, 14, 15):
                    for s, h in ((code, 8), (8, code)):
                        pairs = [(plus4, plus2) if c == code else (neutral, minus2) for c in (s, h)]
                        with DriverHarness(inputs, ram_fixture=()) as harness:
                            args = [harness.alloc(struct.pack('<40H', *r)) for pair in pairs for r in pair]
                            out = harness.alloc(80)
                            result = harness.call(blend, args=(s, h, *args, split, out), max_instructions=5000)
                            self.assertTrue(result['failure'] is None and result['returned'], result)
                            firmware = struct.unpack('<40H', harness.read(out, 80))
                        # Half units are code - 8; the side left at H/S 0 stays at +2 for film_hs_extend.
                        cases.append((n, slot, max(4, h - 8), max(4, s - 8), [plus2[i] for i in HS_ENTRIES]))
                        want.append([firmware[i] if (i < split) == (s == code) else plus2[i] for i in HS_ENTRIES])
        table = lambda rows: ','.join('{' + ','.join(map(str, r)) + '}' for r in rows)
        with tempfile.TemporaryDirectory() as d:
            driver = Path(d)/'driver.c'
            driver.write_text(f'''#include <stdio.h>
#include "{LIB}/hs_scale.c"
static const unsigned short ratio[{len(self.rows)}][4][4][22] = {{{",".join("{" + ",".join("{" + table(s) + "}" for s in r) + "}" for r in self.ratio)}}};
static const unsigned short split[4] = {{{",".join(map(str, self.split))}}};
static const int cases[{len(cases)}][4] = {{{table(c[:4] for c in cases)}}};
static const unsigned short plus2[{len(cases)}][22] = {{{table(c[4] for c in cases)}}};
int main(void) {{
    unsigned int n, i;
    for (n = 0; n != {len(cases)}; ++n) {{
        unsigned short out[22];
        for (i = 0; i != 22; ++i) out[i] = plus2[n][i];
        film_hs_extend(out, cases[n][2], cases[n][3], ratio[cases[n][0]][cases[n][1]], split[cases[n][1]]);
        for (i = 0; i != 22; ++i) printf("%u ", out[i]);
        printf("\\n");
    }}
    return 0;
}}''')
            exe = Path(d)/'driver'
            subprocess.run([os.environ.get('CC') or shutil.which('cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                            *INCLUDES, str(driver), '-o', str(exe)], check=True)
            lines = subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout.splitlines()
        for case, line, firmware in zip(cases, lines, want):
            got = list(map(int, line.split()))
            for j, (g, w) in enumerate(zip(got, firmware)):
                self.assertLessEqual(abs(g - w), max(1, w // 400), (case[:4], j, got, firmware))

    def test_gain_mode_is_1_for_monochrome_and_2_for_color(self):
        u32, cfg = self.image.u32, self.image.cfg_value
        modes = {e: cfg(u32(generate.GAIN_MODE + FILM_MAP.get(e, 0)*4)) for e in X100VI_ENUMS}
        names = dict(zip(X100VI_ENUMS, generate.X100VI_SLUGS))
        self.assertEqual({names[e]: m for e, m in modes.items() if m != 2}, {s: 1 for s in generate.X100VI_SLUGS if s.startswith('acros')})


class Scale(unittest.TestCase):
    def test_scale_and_extend_are_the_anchor_blends(self):
        ratio = [[600 + 37*j for j in range(22)], [1100 + 91*j for j in range(22)], [900 + 23*j for j in range(22)],
                 [800 + 29*j for j in range(22)]]
        base = [500 + 300*j for j in range(22)]
        rows = ','.join('{' + ','.join(map(str, r)) + '}' for r in ratio)
        with tempfile.TemporaryDirectory() as d:
            driver = Path(d)/'driver.c'
            driver.write_text(f'''#include <stdio.h>
#include "{LIB}/hs_scale.c"
int main(void) {{
    static const unsigned short ratio[4][22] = {{{rows}}};
    int h, s, split, i, extend;
    {{
        unsigned short out[22] = {{{",".join(map(str, base))}}};
        film_hs_base(out, ratio);
        printf("base"); for (i = 0; i < 22; i++) printf(" %u", out[i]); printf("\\n");
    }}
    for (extend = 0; extend < 2; extend++)
    for (split = 6; split <= 15; split += 9) for (h = -4; h <= 8; h++) for (s = -4; s <= 8; s++) {{
        unsigned short out[22] = {{{",".join(map(str, base))}}};
        (extend ? film_hs_extend : film_hs_scale)(out, h, s, ratio, split);
        printf("%d %d %d %d", extend, split, h, s); for (i = 0; i < 22; i++) printf(" %u", out[i]); printf("\\n");
    }}
    return 0;
}}''')
            exe = Path(d)/'driver'
            subprocess.run([os.environ.get('CC') or shutil.which('cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                            *INCLUDES, str(driver), '-o', str(exe)], check=True)
            lines = subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout.splitlines()
        step = lambda v, r, n: min(0x1fff, (v*(4096 + (r - 1024)*n) + 2048) >> 12)
        self.assertEqual(lines[0].split()[1:], [str(step(v, r, 4)) for v, r in zip(base, ratio[3])])
        lines = lines[1:]
        self.assertEqual(len(lines), 2*2*13*13)
        for line in lines:
            extend, split, h, s, *out = map(int, line.split())
            for j, value in enumerate(out):
                t, v = (s if j < split else h), base[j]
                if extend:
                    expected = step(v, ratio[2][j], t - 4) if t > 4 else v
                else:
                    expected = (step(step(v, ratio[1][j], 4), ratio[2][j], t - 4) if t > 4 else
                                step(v, ratio[t > 0][j], abs(t)) if t else v)
                self.assertEqual(value, expected, (extend, split, h, s, j))


class UnmeteredBodyToe(unittest.TestCase):
    def test_a_body_without_a_metered_calibration_keeps_the_sampled_rows(self):
        self.assertIsNone(generate.hs_toe('fixture-unmetered', image=None, engine=None))


class MeteredBodyToe(unittest.TestCase):
    """generate.hs_toe on the X-E2S 1.11."""

    @classmethod
    def setUpClass(cls):
        cls.image = x100vi_source()[0]
        indices = [FILM_MAP.get(e, 0) for e in X100VI_ENUMS] + [generate.HS_STOCK_COLOR, generate.HS_STOCK_MONO]
        cls.toe = generate.hs_toe('xe2s-111', cls.image, recover(cls.image))
        cls.sampled = hs_tables(cls.image, indices)
        cls.fitted = hs_tables(cls.image, indices, cls.toe)

    def test_only_the_inner_toe_controls_of_ported_rows_move_and_strong_keeps_its_record(self):
        rows, _, sampled, split, strong = self.sampled
        _, _, fitted, _, fitted_strong = self.fitted
        self.assertEqual(self.fitted[0], rows)
        self.assertEqual(self.fitted[3], split)
        moved = set()
        for n, row in enumerate(rows):
            for slot in range(4):
                for k in range(4):
                    for j in range(22):
                        if fitted[n][slot][k][j] != sampled[n][slot][k][j]:
                            self.assertIn(j, generate.HS_TOE_CONTROLS, (row, slot, k))
                            moved.add(row)
        self.assertEqual(moved, {3, 4, 17, 22}, 'rows 1 and 2 extend the stock tones and stay sampled')
        # STRONG on the -2/-2 table still lands on the record (13-bit cap), through the moved -2 controls.
        neutral = self.toe['tables'][generate.HS_DR400_SLOT]
        step = lambda out, ratio: min(0x1fff, (out*(4096 + (ratio - 1024)*4) + 2048) >> 12)
        for n in range(len(rows)):
            for j in generate.HS_TOE_CONTROLS:
                ends = [step(step(step(neutral[j], t[n][generate.HS_DR400_SLOT][3][j]),
                                  t[n][generate.HS_DR400_SLOT][0][j]), s[n][j])
                        for t, s in ((sampled, strong), (fitted, fitted_strong))]
                self.assertLessEqual(abs(ends[0] - ends[1]), max(4, ends[0]//200), (rows[n], j))

    def test_the_fitted_toe_reaches_the_x100vi_curve_input(self):
        """A metered gray x below b = 128: the X100VI curve input the transferred curve reads from this body's
        table (transfer's map of x table(b)/512) against the X100VI's own, e x row(e x)/512. Every ported row,
        DR slot and H/S anchor is at least as near with the fitted controls, weighted as the fit is, and REALA
        ACE and NOSTALGIC Neg. at DR100, H/S 0 at least three times nearer."""
        import numpy as np
        u32, cfg = self.image.u32, self.image.cfg_value
        records = {}
        for i in range(u32(generate.HS_RECORD_COUNT)):
            raw = self.image.read(generate.HS_RECORDS + i*0x54, 0x54)
            records[struct.unpack_from('<I', raw)[0]] = struct.unpack_from('<40H', raw, 4)

        def record(row, tone, slot):
            selector = cfg(u32(generate.HS_SELECTORS + ((row-1)*4 + generate.HS_ANCHOR_BANDS[tone])*4))
            return records[cfg(u32(generate.HS_RECORD_IDS + ((selector-1)*7 + slot + HS_SLOT_OFFSET)*4))]
        toe, rows = self.toe, self.sampled[0]
        b = np.arange(8, generate.HS_TOE)
        x = b/4095
        body, source = generate.bezier_basis(generate.HS_BODY_WIDTHS)[b], generate.bezier_basis(generate.HS_X100VI_WIDTHS)
        level = lambda s: np.interp(s, toe['body_input'], toe['level'])

        def error(ratio, row, slot, tone):
            table = np.array(toe['tables'][slot], float)*np.array(ratio[3])/1024
            for k in {-2: (0,), 0: (), 2: (1,), 4: (1, 2)}[tone]:
                table = np.minimum(0x1fff, table*np.array(ratio[k])/1024)
            reached = np.interp(x*(body @ table)/512, toe['body_input'], toe['x100vi_input'])
            want = toe['exposure']*x*np.interp(toe['exposure']*b, np.arange(4096),
                                               source @ np.array(record(row, tone, slot), float))/512
            stage = np.interp(want, toe['x100vi_input'], toe['body_input'])
            weight = (level(stage*1.01) - level(stage/1.01))/0.02/64 + 0.05
            return float(np.sqrt(np.mean((weight*(reached/want - 1))**2)))
        for n, row in enumerate(rows):
            if row in (1, 2):
                continue
            for slot in range(4):
                for tone in (-2, 0, 2, 4):
                    before = error(self.sampled[2][n][slot], row, slot, tone)
                    after = error(self.fitted[2][n][slot], row, slot, tone)
                    self.assertLessEqual(after, before + 0.004, (row, slot, tone))
                    if row in (17, 22) and (slot, tone) == (generate.HS_DR100_SLOT, 0):
                        self.assertLess(3*after, before, row)


if __name__ == '__main__':
    unittest.main()
