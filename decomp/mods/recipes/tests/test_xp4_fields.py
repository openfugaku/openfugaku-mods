"""Host check of the X-T3 recipes value tables and setting application (xp4/fields.c):
film names, white balance codes, c3 search, clamping, WB/Kelvin/shift gating and the clarity and
FX Blue entries of the clarity and color-chrome mods.
No firmware is run."""
import ctypes
from pathlib import Path
import unittest

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]

from decomp.mods.recipes.tests.recipe_ids import GENERATOR, property_ids
from tools.ctest.ninja import HostBuilder, HostGenerator, HostLink, HostObject
from tools import stock_facts

FLAGS = ('-fPIC', '-std=c99', '-Wall', '-Wextra', '-Werror', '-DRECIPES_XP4_HOST')
NONE = 0x7ffffffe
WB = dict(AUTO=0, DAYLIGHT=1, SHADE=2, FLUORESCENT_1=3, FLUORESCENT_2=4, FLUORESCENT_3=5,
          INCANDESCENT=6, UNDERWATER=7, CUSTOM_1=8, CUSTOM_2=9, KELVIN=10,
          AUTO_WHITE_PRIORITY=11, AUTO_AMBIENCE_PRIORITY=12, CUSTOM_3=13)
PRESENT = dict(FILM=1 << 0, DR=1 << 1, WB=1 << 2, KELVIN=1 << 3, SHIFT=1 << 4, COLOR=1 << 5,
               HIGHLIGHT=1 << 6, SHADOW=1 << 7, SHARPNESS=1 << 8, NR=1 << 9, GRAIN=1 << 10,
               CHROME=1 << 11, CLARITY=1 << 12, CHROME_BLUE=1 << 13, HIGHLIGHT_TENTHS=1 << 14, SHADOW_TENTHS=1 << 15)
P_WB = 0x28e
P_KELVIN = 0x290
P_COLOR = 0x31a
P_SHIFT_R = 0x324
P_SHIFT_B = 0x33e
P_FILM = 0x2fc
P_DR = 0x30d
P_NR = 0x292
P_HIGHLIGHT = 0x31e
P_SHADOW = 0x320
P_SHARPNESS = 0x31c
P_GRAIN = 0x31
P_CHROME = 0x32

# The X-T3 5.11 FILM SIMULATION conversion table (setp_conv_tables[0x2fc], also 0x2fd and 0x2fe), {c0, c1, c2, c3}
# per row; c3 is the film code. test_xt3_film_rows_match_the_image checks it against the image when present.
XT3_FILM_ROWS = [(0x0, 0, 0, 0x1), (0x1, 0, 0, 0x3), (0x2, 0, 0, NONE), (0x3, 0, 0, 0x2), (0x4, 0, 0, NONE),
                 (0x5, 0, 0, 0xa), (0x6, 0, 0, NONE), (NONE, 0, 0, NONE), (0x7, 0, 0, 0x6), (0x8, 0, 0, 0x8),
                 (0x9, 0, 0, 0x7), (0xa, 0, 0, 0x9), (0xb, 0, 0, 0x5), (0xc, 0, 0, 0x4), (0xd, 0, 0, 0xb),
                 (0x12, 0, 0, 0x10), (NONE, 0, 0, NONE), (0xe, 0, 0, 0xc), (0xf, 0, 0, 0xe), (0x10, 0, 0, 0xd),
                 (0x11, 0, 0, 0xf)]
# The X-S10 3.11 table (setp_conv_tables[0x446]), the same way.
XS10_FILM_ROWS = [(0x1, 0, 0, 0x1), (0x2, 0, 0, 0x3), (0x3, 0, 0, NONE), (0x4, 0, 0, 0x2), (0x5, 0, 0, NONE),
                  (0x6, 0, 0, 0xa), (0x7, 0, 0, NONE), (NONE, 0, 0, NONE), (0x9, 0, 0, 0x6), (0xa, 0, 0, 0x8),
                  (0xb, 0, 0, 0x7), (0xc, 0, 0, 0x9), (0xd, 0, 0, 0x5), (0xe, 0, 0, 0x4), (0xf, 0, 0, 0xb),
                  (0x10, 0, 0, 0x11), (0x11, 0, 0, 0x10), (0x12, 0, 0, 0x12), (NONE, 0, 0, NONE), (0x14, 0, 0, 0xc),
                  (0x15, 0, 0, 0xe), (0x16, 0, 0, 0xd), (0x17, 0, 0, 0xf), (0x0, 0, 0, 0x8000)]
# The X-E4 2.01 table (setp_conv_tables[0x42d], also 0x42e and 0x42f): the X-S10's rows, with film code 0x13 in the
# last row where the X-S10 has 0x8000.
XE4_FILM_ROWS = XS10_FILM_ROWS[:-1] + [(0x0, 0, 0, 0x13)]
# The X-T4 2.12 table (setp_conv_tables[0x42e], also 0x42f and 0x430): the X-S10's order without its last row.
XT4_FILM_ROWS = [(0x0, 0, 0, 0x1), (0x1, 0, 0, 0x3), (0x2, 0, 0, NONE), (0x3, 0, 0, 0x2), (0x4, 0, 0, NONE),
                 (0x5, 0, 0, 0xa), (0x6, 0, 0, NONE), (NONE, 0, 0, NONE), (0x8, 0, 0, 0x6), (0x9, 0, 0, 0x8),
                 (0xa, 0, 0, 0x7), (0xb, 0, 0, 0x9), (0xc, 0, 0, 0x5), (0xd, 0, 0, 0x4), (0xe, 0, 0, 0xb),
                 (0xf, 0, 0, 0x11), (0x10, 0, 0, 0x10), (0x11, 0, 0, 0x12), (NONE, 0, 0, NONE), (0x13, 0, 0, 0xc),
                 (0x14, 0, 0, 0xe), (0x15, 0, 0, 0xd), (0x16, 0, 0, 0xf)]
# The film keys fields.c applied on the X-T3 before films became codes (main, 2026-12-21).
XT3_FILM_KEYS = {'Provia': 0x0, 'Velvia': 0x3, 'Astia': 0x1, 'Classic Chrome': 0xe, 'Pro Neg. Hi': 0xd,
                 'Pro Neg. Std': 0xc, 'Eterna': 0xf, 'Eterna Cinema': 0xf, 'Sepia': 0x5, 'Acros': 0x11,
                 'Acros+Ye': 0x13, 'Acros+R': 0x12, 'Acros+G': 0x14, 'Classic Negative': 0x20, 'Classic Neg': 0x20,
                 'Bleach Bypass': 0x21, 'Nostalgic Neg': 0x22, 'Nostalgic Negative': 0x22, 'Reala Ace': 0x23,
                 'Neutral': 0x24, 'Monochrome': 0x8, 'Monochrome+Ye': 0xa, 'Monochrome+R': 0x9, 'Monochrome+G': 0xb}


class Recipe(ctypes.Structure):
    _fields_ = [
        ('name', ctypes.c_char * 32),
        ('file', ctypes.c_char * 13),
        ('film_name', ctypes.c_char * 32),
        ('film_key', ctypes.c_short),
        ('dr', ctypes.c_short),
        ('wb', ctypes.c_ubyte),
        ('kelvin', ctypes.c_ushort),
        ('shift_r', ctypes.c_byte),
        ('shift_b', ctypes.c_byte),
        ('color', ctypes.c_byte),
        ('highlight', ctypes.c_byte),
        ('shadow', ctypes.c_byte),
        ('sharpness', ctypes.c_byte),
        ('nr', ctypes.c_byte),
        ('grain', ctypes.c_ubyte),
        ('grain_large', ctypes.c_ubyte),
        ('grain_size_unknown', ctypes.c_ubyte),
        ('highlight_tenths', ctypes.c_byte),
        ('shadow_tenths', ctypes.c_byte),
        ('chrome', ctypes.c_ubyte),
        ('chrome_blue', ctypes.c_ubyte),
        ('clarity', ctypes.c_byte),
        ('dr_priority', ctypes.c_ubyte),
        ('present', ctypes.c_uint),
        ('unread', ctypes.c_ushort * 4),
    ]


def load(with_effect_mods=False, ids='xt3-511'):
    """fields.c alone (the clarity and color-chrome entries are null), or with host stand-ins for both
    (`with_effect_mods`), with one body's ids (`ids`)."""
    codes = MOD.parent / 'lib/recipe-codes'
    objects = tuple(HostObject(source, FLAGS, (MOD / 'xp4', HostGenerator(GENERATOR, ids, (property_ids.HEADER,)), codes / 'include'), optional_warnings=False)
                    for source in (MOD / 'xp4/fields.c', codes / 'recipe_codes.c'))
    name = 'recipes_xp4_fields_' + ids.replace('-', '_')
    if with_effect_mods:
        objects += (HostObject(MOD / 'tests/xp4_effect_hooks.c', FLAGS),)
        name += '_effect_mods'
    lib = ctypes.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink(name, objects))))
    for name in ('NearestKey', 'Clamp', 'FilmProperty'):
        getattr(lib, f'RecipesXp4_fields{name}').restype = ctypes.c_int
    lib.FM_RecipeCode_film.restype = ctypes.c_int
    lib.FM_RecipeCode_film.argtypes = [ctypes.c_char_p]
    lib.RecipesXp4_apply.restype = ctypes.c_int
    lib.RecipesXp4_apply.argtypes = [ctypes.POINTER(Recipe)]
    lib.RecipesXp4_hostSetTable.argtypes = [ctypes.c_uint, ctypes.POINTER(ctypes.c_uint)]
    lib.RecipesXp4_hostSetWbKey.argtypes = [ctypes.c_uint]
    lib.RecipesXp4_hostSetFilmChoiceStatus.argtypes = [ctypes.c_int]
    lib.RecipesXp4_hostSetEffectiveKey.argtypes = [ctypes.c_uint, ctypes.c_uint]
    lib.RecipesXp4_loadedName.restype = ctypes.c_char_p
    lib.RecipesXp4_nameOfSettings.restype = ctypes.c_int
    lib.RecipesXp4_nameOfSettings.argtypes = [ctypes.POINTER(Recipe), ctypes.c_char_p, ctypes.POINTER(ctypes.c_int)]
    lib.FM_RecipeCode_filmName.restype = ctypes.c_char_p
    lib.FM_RecipeCode_filmName.argtypes = [ctypes.c_int]
    lib.RecipesXp4_readCurrent.restype = ctypes.c_uint
    lib.RecipesXp4_readCurrent.argtypes = [ctypes.POINTER(Recipe)]
    lib.RecipesXp4_hostSetUiMode.argtypes = [ctypes.c_ubyte]
    lib.RecipesXp4_hostCallCount.restype = ctypes.c_int
    lib.RecipesXp4_hostCallProp.restype = ctypes.c_uint
    lib.RecipesXp4_hostCallKey.restype = ctypes.c_int
    lib.RecipesXp4_hostCallHooked.restype = ctypes.c_int
    lib.RecipesXp4_hostRecipeSize.restype = ctypes.c_int
    if with_effect_mods:
        for name in ('ClarityCalls', 'ClarityValue', 'ClarityPersist', 'BlueCalls', 'BlueValue', 'BluePersist'):
            getattr(lib, f'RecipesXp4_host{name}').restype = ctypes.c_int
    return lib


def table(rows):
    flat = [w & 0xffffffff for row in rows for w in row] + [0xffff] * 4
    return (ctypes.c_uint * len(flat))(*flat)


def name_of(lib, settings):
    """The loaded recipe's name, with a trailing * where these are no longer its settings, or None."""
    name, edited = ctypes.create_string_buffer(b'?' * 32, 32), ctypes.c_int(-1)
    if not lib.RecipesXp4_nameOfSettings(ctypes.byref(settings), name, ctypes.byref(edited)):
        return None
    return name.value + {0: b'', 1: b'*'}[edited.value]


class FieldsTests(unittest.TestCase):
    lib = None
    FILM_PROPERTIES = (0x2fc, 0x2fd, 0x2fe)

    @classmethod
    def setUpClass(cls):
        cls.lib = load()

    def setUp(self):
        self.lib.RecipesXp4_hostReset()
        self._keepalive = []

    def add_table(self, prop, rows):
        t = table(rows)
        self._keepalive.append(t)
        self.lib.RecipesXp4_hostSetTable(prop, t)
        return t

    def calls(self):
        return [(self.lib.RecipesXp4_hostCallProp(i), self.lib.RecipesXp4_hostCallKey(i))
                for i in range(self.lib.RecipesXp4_hostCallCount())]

    def setup_wb_tables(self):
        self.add_table(P_WB, [(0, 0, 0, 2), (1, 1, 1, 4), (8, 8, 8, 0x8007)])
        self.add_table(P_KELVIN, [(0, NONE, 30, 10000), (10, NONE, 20, 5600), (30, NONE, 0, 2500)])
        self.add_table(P_SHIFT_R, [(i, NONE, 9 - i, 9 - i) for i in range(19)])
        self.add_table(P_SHIFT_B, [(i, NONE, 9 - i, 9 - i) for i in range(19)])
        self.add_table(P_COLOR, [(3, 0, 0, 40), (0, 0, 0, 0)])

    def test_film_names(self):
        key = lambda n: self.lib.FM_RecipeCode_film(n.encode())
        # Fujifilm film codes: the c3 of each film's FILM SIMULATION row.
        for name, want in [('Provia', 1), ('Velvia', 2), ('Astia', 3), ('Classic Chrome', 0xb),
                           ('PRO Neg. Hi', 4), ('Pro Neg. Std', 5), ('Eterna', 0x10), ('Sepia', 0xa),
                           ('Acros', 0xc), ('ACROS+R', 0xe), ('Acros + Ye', 0xd), ('Acros+G', 0xf),
                           ('Monochrome', 6), ('Monochrome Red', 8), ('Monochrome+Ye', 7),
                           ('Monochrome Green', 9), ('classic-chrome', 0xb),
                           ('Classic Negative', 0x11), ('Bleach Bypass', 0x12)]:
            self.assertEqual(key(name), want, name)
        # The names recipe files use (FM_RecipeCode_filmName, which a shared recipe carries) resolve to their code.
        for code, name in enumerate(('Provia', 'Velvia', 'Astia', 'Pro Neg. Hi', 'Pro Neg. Std', 'Monochrome STD',
                                     'Monochrome Yellow', 'Monochrome Red', 'Monochrome Green', 'Sepia',
                                     'Classic Chrome', 'Acros', 'Acros Yellow', 'Acros Red', 'Acros Green', 'Eterna',
                                     'Classic Negative', 'Eterna Bleach'), 1):
            self.assertEqual(self.lib.FM_RecipeCode_filmName(code), name.encode())
            self.assertEqual(key(name), code, name)
        self.assertIsNone(self.lib.FM_RecipeCode_filmName(-1))
        self.assertEqual(key('Eterna Bleach Bypass'), 0x12)
        # Films no checked body has as a stock row; Fujifilm has no code for Neutral.
        for name, want in [('Nostalgic Neg.', 19), ('REALA ACE', 20), ('Reala Ace', 20), ('Neutral', 22)]:
            self.assertEqual(key(name), want, name)
        for name in ('', 'Provi', 'Classic'):
            self.assertEqual(key(name), -1, name)
        self.assertEqual(self.lib.RecipesXp4_fieldsFilmProperty(19), 0x2fc)
        self.assertEqual(self.lib.RecipesXp4_fieldsFilmProperty(22), 0x2fc)
        for film, want in [(1, 0x2fc), (0xb, 0x2fc), (0x11, 0x2fc), (0xc, 0x2fd), (0xf, 0x2fd), (6, 0x2fe), (9, 0x2fe)]:
            self.assertEqual(self.lib.RecipesXp4_fieldsFilmProperty(film), want)

    def test_wb_codes(self):
        code = self.lib.FM_RecipeCode_whiteBalance
        self.assertEqual([code(WB[n]) for n in ('AUTO', 'DAYLIGHT', 'SHADE', 'FLUORESCENT_1', 'FLUORESCENT_2',
                                                'FLUORESCENT_3', 'INCANDESCENT', 'UNDERWATER', 'CUSTOM_1',
                                                'CUSTOM_2', 'CUSTOM_3', 'KELVIN')],
                         [2, 4, 0x8006, 0x8001, 0x8002, 0x8003, 6, 8, 0x8008, 0x8009, 0x800a, 0x8007])
        self.assertEqual(code(WB['AUTO_WHITE_PRIORITY']), 0x8020)
        self.assertEqual(code(WB['AUTO_AMBIENCE_PRIORITY']), 0x8021)

    def test_key_search_is_by_c3_and_answers_the_row_index(self):
        # Color on the camera: c0 3,4,5,6,0,8,7,9,10 for +4..-4; setp_apply_row takes the row index.
        rows = [(3, 0, 0, 40), (4, 1, 1, 30), (5, 2, 2, 20), (6, 3, 3, 10), (0, 4, 4, 0),
                (8, 5, 5, -10), (7, 6, 6, -20), (9, 7, 7, -30), (10, 8, 8, -40)]
        t = table(rows)
        self.assertEqual(self.lib.FM_RecipeCode_rowOf(t, 40), 0)
        self.assertEqual(self.lib.FM_RecipeCode_rowOf(t, 0), 4)
        self.assertEqual(self.lib.FM_RecipeCode_rowOf(t, 20), 2)
        self.assertEqual(self.lib.FM_RecipeCode_rowOf(t, -20), 6)
        self.assertEqual(self.lib.FM_RecipeCode_rowOf(t, -40), 8)
        self.assertEqual(self.lib.FM_RecipeCode_rowOf(t, 50), -1)
        self.assertEqual(self.lib.FM_RecipeCode_rowOf(None, 0), -1)
        # A row without a value is never a match.
        self.assertEqual(self.lib.FM_RecipeCode_rowOf(table([(1, 0, 0, NONE), (2, 0, 0, 5)]), 5), 1)
        # AUTO dynamic range is c3 0xffff, which is not the terminator.
        self.assertEqual(self.lib.FM_RecipeCode_rowOf(table([(0, 0, 0, 0xffff), (1, 1, 1, 100)]), 0xffff), 0)

    def film_calls(self, rows, name, choice_status=-1):
        """The (property, row, hooked) calls applying the recipe film `name` over `rows` (each film property's table)."""
        self.lib.RecipesXp4_hostReset()
        for prop in self.FILM_PROPERTIES:
            self.add_table(prop, rows)
        self.lib.RecipesXp4_hostSetFilmChoiceStatus(choice_status)
        r = Recipe(film_key=self.lib.FM_RecipeCode_film(name.encode()), present=PRESENT['FILM'])
        applied = self.lib.RecipesXp4_apply(ctypes.byref(r))
        calls = [(self.lib.RecipesXp4_hostCallProp(i), self.lib.RecipesXp4_hostCallKey(i),
                  self.lib.RecipesXp4_hostCallHooked(i)) for i in range(self.lib.RecipesXp4_hostCallCount())]
        self.assertEqual(applied, len(calls), name)
        return calls

    def test_x_t3_films_apply_the_same_rows_as_before(self):
        # Before films became codes, fields.c applied XT3_FILM_KEYS as row indices: ACROS keys 0x11-0x14 through
        # 0x2fd, MONOCHROME 0x8-0xb through 0x2fe, the rest and the added films (0x20..) through 0x2fc; a
        # FILM_PROPERTY row went through the hooked apply while film-sims' choice was enrolled.
        for status in (-1, 0):
            for name, key in XT3_FILM_KEYS.items():
                prop = 0x2fd if 0x11 <= key <= 0x14 else 0x2fe if 0x8 <= key <= 0xb else 0x2fc
                if key >= 0x20:
                    want = [(prop, key, 1)] if status == 0 else []
                else:
                    want = [(prop, key, int(prop == 0x2fc and status == 0))]
                self.assertEqual(self.film_calls(XT3_FILM_ROWS, name, status), want, (name, status))

    def test_x_s10_films_apply_the_row_holding_their_code(self):
        # The X-S10 3.11 table: CLASSIC Neg. (0x11) and ETERNA BLEACH BYPASS (0x12) are stock rows 15 and 17,
        # ACROS rows 19-22 (the X-T3's ACROS keys 0x11-0x14 are its rows 17-20).
        for name, prop, row in [('Provia', 0x2fc, 0), ('Classic Neg.', 0x2fc, 15), ('Eterna', 0x2fc, 16),
                                ('Bleach Bypass', 0x2fc, 17), ('Acros', 0x2fd, 19), ('Acros+Ye', 0x2fd, 21),
                                ('Acros+G', 0x2fd, 22), ('Monochrome+R', 0x2fe, 9), ('Classic Chrome', 0x2fc, 14)]:
            self.assertEqual(self.film_calls(XS10_FILM_ROWS, name), [(prop, row, 0)], name)

    def test_x_e4_films_apply_the_row_holding_their_code(self):
        # The X-E4 2.01 orders its films as the X-S10 3.11 does: CLASSIC Neg. row 15, ACROS rows 19-22.
        for name, prop, row in [('Provia', 0x2fc, 0), ('Classic Neg.', 0x2fc, 15), ('Eterna', 0x2fc, 16),
                                ('Bleach Bypass', 0x2fc, 17), ('Acros', 0x2fd, 19), ('Acros+R', 0x2fd, 20),
                                ('Monochrome+Ye', 0x2fe, 10), ('Sepia', 0x2fc, 5), ('Classic Chrome', 0x2fc, 14)]:
            self.assertEqual(self.film_calls(XE4_FILM_ROWS, name), [(prop, row, 0)], name)

    def test_a_film_whose_code_the_table_lacks_is_not_applied(self):
        rows = [row for row in XT3_FILM_ROWS if row[3] != 0xc]     # no ACROS row
        self.assertEqual(self.film_calls(rows, 'Acros'), [])
        self.assertEqual(self.film_calls(rows, 'Acros', 0), [])
        self.assertEqual(self.film_calls(XT3_FILM_ROWS, 'Classic Neg.'), [])      # added only, choice not enrolled
        self.assertEqual(self.film_calls(XT3_FILM_ROWS, 'Classic Neg.', 0), [(0x2fc, 0x20, 1)])

    def test_nearest_kelvin(self):
        t = table([(0, NONE, 30, 10000), (1, NONE, 29, 9100), (2, NONE, 28, 8300), (30, NONE, 0, 2500)])
        near = lambda k: self.lib.RecipesXp4_fieldsNearestKey(t, k)
        self.assertEqual([near(10000), near(9000), near(2500), near(2000), near(12000), near(8700)], [0, 1, 3, 3, 0, 1])

    def test_clamp_and_codes(self):
        clamp = self.lib.RecipesXp4_fieldsClamp
        self.assertEqual([clamp(-12, -9, 9), clamp(12, -9, 9), clamp(3, -9, 9)], [-9, 9, 3])
        nr = self.lib.FM_RecipeCode_noiseReduction
        self.assertEqual([nr(v) for v in range(-4, 5)],
                         [0x8000, 0x7000, 0x4000, 0x3000, 0x2000, 0x1000, 0x0000, 0x6000, 0x5000])
        self.assertEqual((nr(-9), nr(9)), (0x8000, 0x5000))

    def test_loaded_name_is_the_last_applied_recipe(self):
        self.assertIsNone(self.lib.RecipesXp4_loadedName())
        r = Recipe(name=b'NIGHT CHROME', present=0)
        self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 0)
        self.assertEqual(self.lib.RecipesXp4_loadedName(), b'NIGHT CHROME')
        self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(Recipe(name=b'B'))), 0)
        self.assertEqual(self.lib.RecipesXp4_loadedName(), b'B')
        # An apply the camera refuses (not a shooting or playback mode) records nothing new.
        self.lib.RecipesXp4_hostSetUiMode(7)
        self.assertLess(self.lib.RecipesXp4_apply(ctypes.byref(Recipe(name=b'C'))), 0)
        self.assertEqual(self.lib.RecipesXp4_loadedName(), b'B')

    def test_loaded_name_without_a_name_is_the_file_name_and_can_be_forgotten(self):
        self.lib.RecipesXp4_apply(ctypes.byref(Recipe(file=b'RBBASE.JSN')))
        self.assertEqual(self.lib.RecipesXp4_loadedName(), b'RBBASE')
        self.lib.RecipesXp4_forgetLoaded()
        self.assertIsNone(self.lib.RecipesXp4_loadedName())

    def test_the_settings_carry_the_recipes_name_marked_while_one_is_changed(self):
        self.setup_current()
        self.lib.RecipesXp4_hostSetEffectiveKey(P_COLOR, 2)
        r = Recipe(name=b'Readback', color=2, present=PRESENT['COLOR'])
        self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 1)
        named = lambda: name_of(self.lib, self.read_current())
        self.assertEqual(named(), b'Readback')
        self.lib.RecipesXp4_hostSetEffectiveKey(P_COLOR, 0)
        self.assertEqual(named(), b'Readback*')
        self.lib.RecipesXp4_hostSetEffectiveKey(P_COLOR, 2)
        self.assertEqual(named(), b'Readback')
        self.lib.RecipesXp4_forgetLoaded()
        self.assertIsNone(named())

    def test_no_settings_carry_a_name_while_a_recipe_is_applied(self):
        """The Exif writer's task may ask between two settings of an apply: neither recipe's name fits then."""
        self.setup_current()
        self.lib.RecipesXp4_apply(ctypes.byref(Recipe(name=b'FIRST', color=4, present=PRESENT['COLOR'])))
        first = self.read_current()
        self.assertEqual(name_of(self.lib, first), b'FIRST')
        found = []
        during = ctypes.CFUNCTYPE(None)(lambda: found.append(name_of(self.lib, first)))
        self.lib.RecipesXp4_hostDuringApply(during)
        self.lib.RecipesXp4_apply(ctypes.byref(Recipe(name=b'SECOND', color=2, present=PRESENT['COLOR'])))
        self.lib.RecipesXp4_hostDuringApply(None)
        self.assertEqual(found, [None])
        self.assertEqual(name_of(self.lib, self.read_current()), b'SECOND')

    def test_an_added_film_over_provia_is_not_provia(self):
        self.setup_current()
        self.lib.RecipesXp4_apply(ctypes.byref(Recipe(name=b'PROVIA', film_key=1, present=PRESENT['FILM'])))
        self.assertEqual(name_of(self.lib, self.read_current()), b'PROVIA')
        self.lib.RecipesXp4_hostSetFilmAdded(0x20)      # stock's film stays PROVIA
        r = self.read_current()
        self.assertEqual((r.film_key, r.film_name, bool(r.present & PRESENT['FILM'])), (0x20, b'', False))
        self.assertEqual(name_of(self.lib, r), b'PROVIA*')
        self.lib.RecipesXp4_hostSetFilmAdded(-1)
        self.assertEqual(name_of(self.lib, self.read_current()), b'PROVIA')

    def setup_current(self):
        self.add_table(P_FILM, XT3_FILM_ROWS)
        self.add_table(P_DR, [(0, 0, 0, 0xffff), (1, 1, 1, 100), (2, 2, 2, 200), (3, 3, 3, 400)])
        self.add_table(P_WB, [(0, 0, 0, 2), (1, 1, 1, 4), (8, 8, 8, 0x8007), (9, 9, 9, 0x800a), (10, 10, 10, 0x9999)])
        self.add_table(P_KELVIN, [(0, NONE, 30, 10000), (10, NONE, 20, 5600), (30, NONE, 0, 2500)])
        self.add_table(P_SHIFT_R, [(i, NONE, 9 - i, 9 - i) for i in range(19)])
        self.add_table(P_SHIFT_B, [(i, NONE, 9 - i, 9 - i) for i in range(19)])
        tenths = [(i, 0, i, 40 - 10 * i) for i in range(9)]
        for prop in (P_COLOR, P_SHARPNESS):
            self.add_table(prop, tenths)
        for prop in (P_HIGHLIGHT, P_SHADOW):
            self.add_table(prop, [(i, 0, i, 40 - 10 * i) for i in range(7)] + [(7, 0, 7, 5)])
        codes = (0x8000, 0x7000, 0x4000, 0x3000, 0x2000, 0x1000, 0x0000, 0x6000, 0x5000)
        self.add_table(P_NR, [(i, 0, i, c) for i, c in enumerate(codes)])
        self.add_table(P_GRAIN, [(i, 0, i, i + 1) for i in range(3)])
        self.add_table(P_CHROME, [(i, 0, i, i + 1) for i in range(3)])

    def read_current(self):
        r = Recipe()
        mask = self.lib.RecipesXp4_readCurrent(ctypes.byref(r))
        self.assertEqual(mask, r.present)
        return r

    def test_read_current_is_the_inverse_of_apply(self):
        self.setup_current()
        for prop, key in [(P_FILM, 0xe), (P_DR, 3), (P_WB, 2), (P_KELVIN, 1), (P_SHIFT_R, 7), (P_SHIFT_B, 10),
                          (P_COLOR, 2), (P_HIGHLIGHT, 5), (P_SHADOW, 3), (P_SHARPNESS, 6), (P_NR, 0),
                          (P_GRAIN, 2), (P_CHROME, 1)]:
            self.lib.RecipesXp4_hostSetEffectiveKey(prop, key)
        r = self.read_current()
        want = (PRESENT['FILM'] | PRESENT['DR'] | PRESENT['WB'] | PRESENT['KELVIN'] | PRESENT['SHIFT'] |
                PRESENT['COLOR'] | PRESENT['HIGHLIGHT'] | PRESENT['SHADOW'] | PRESENT['SHARPNESS'] |
                PRESENT['NR'] | PRESENT['GRAIN'] | PRESENT['CHROME'] | PRESENT['HIGHLIGHT_TENTHS'] | PRESENT['SHADOW_TENTHS'])
        self.assertEqual(r.present, want)
        self.assertEqual((r.film_name, r.film_key), (b'Classic Chrome', 0xb))
        self.assertEqual((r.dr, r.wb, r.kelvin), (400, WB['KELVIN'], 5600))
        self.assertEqual((r.shift_r, r.shift_b), (2, -1))
        self.assertEqual((r.color, r.highlight, r.shadow, r.sharpness, r.nr), (2, -1, 1, -2, -4))
        self.assertEqual((r.highlight_tenths, r.shadow_tenths), (-10, 10))
        self.assertEqual((r.grain, r.grain_large, r.grain_size_unknown, r.chrome, r.chrome_blue, r.clarity), (2, 0, 1, 1, 0, 0))
        # Applying what was read selects the rows that were current.
        self.lib.RecipesXp4_hostReset()
        self.setup_current()
        self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 13)
        self.assertEqual(self.calls(), [(P_FILM, 0xe), (P_DR, 3), (P_WB, 2), (P_KELVIN, 1), (P_SHIFT_R, 7),
                                        (P_SHIFT_B, 10), (P_COLOR, 2), (P_HIGHLIGHT, 5), (P_SHADOW, 3),
                                        (P_SHARPNESS, 6), (P_NR, 0), (P_GRAIN, 2), (P_CHROME, 1)])

    def test_read_current_leaves_out_what_the_rows_cannot_say(self):
        self.setup_current()
        # DR AUTO, WB 2500 K is not a mode of its own: WB Auto; a film row without a value; a half-step tone;
        # a white balance code with no recipe mode (row 4).
        for prop, key in [(P_FILM, 7), (P_DR, 0), (P_WB, 4), (P_HIGHLIGHT, 7), (P_SHADOW, 6), (P_COLOR, 4)]:
            self.lib.RecipesXp4_hostSetEffectiveKey(prop, key)
        r = self.read_current()
        self.assertFalse(r.present & (PRESENT['FILM'] | PRESENT['WB'] | PRESENT['KELVIN'] | PRESENT['SHIFT'] |
                                      PRESENT['HIGHLIGHT']))
        self.assertTrue(r.present & PRESENT['DR'])
        self.assertEqual(r.dr, 0)
        self.assertEqual((r.shadow, r.color), (-2, 0))
        self.assertTrue(r.present & PRESENT['HIGHLIGHT_TENTHS'])
        self.assertEqual(r.highlight_tenths, 5)
        self.assertEqual(r.film_key, -1)
        # Auto white balance carries its shift but no Kelvin.
        self.lib.RecipesXp4_hostSetEffectiveKey(P_WB, 0)
        r = self.read_current()
        self.assertEqual((r.wb, bool(r.present & PRESENT['WB']), bool(r.present & PRESENT['KELVIN']),
                          bool(r.present & PRESENT['SHIFT'])), (WB['AUTO'], True, False, True))
        self.lib.RecipesXp4_hostSetEffectiveKey(P_WB, 3)   # code 0x800a: custom 3
        self.assertEqual(self.read_current().wb, WB['CUSTOM_3'])

    def test_read_current_without_tables_reads_nothing(self):
        r = self.read_current()
        self.assertEqual(r.present, 0)
        self.assertEqual(r.film_key, -1)

    def test_recipe_struct_size(self):
        self.assertEqual(ctypes.sizeof(Recipe), self.lib.RecipesXp4_hostRecipeSize())

    def test_unsupported_wb_skips_shift_and_kelvin(self):
        self.setup_wb_tables()
        # Current camera WB is Kelvin (row 2); recipe asks for unsupported AUTO_WHITE_PRIORITY + Kelvin + shift.
        self.lib.RecipesXp4_hostSetWbKey(2)
        for mode in ('AUTO_WHITE_PRIORITY', 'AUTO_AMBIENCE_PRIORITY', 'SHADE'):
            # SHADE has a code (0x8006) but no row in the mocked P_WB table, so apply_value also fails.
            self.lib.RecipesXp4_hostReset()
            self.setup_wb_tables()
            self.lib.RecipesXp4_hostSetWbKey(2)
            r = Recipe(wb=WB[mode], kelvin=5600, shift_r=3, shift_b=-2, color=4,
                       present=PRESENT['WB'] | PRESENT['KELVIN'] | PRESENT['SHIFT'] | PRESENT['COLOR'])
            self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 1, mode)
            self.assertEqual(self.calls(), [(P_COLOR, 0)], mode)

    def test_supported_wb_and_omitted_wb_apply_shift_and_kelvin(self):
        self.setup_wb_tables()
        r = Recipe(wb=WB['KELVIN'], kelvin=5600, shift_r=2, shift_b=-1,
                   present=PRESENT['WB'] | PRESENT['KELVIN'] | PRESENT['SHIFT'])
        self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 4)
        self.assertEqual(self.calls(), [(P_WB, 2), (P_KELVIN, 1), (P_SHIFT_R, 7), (P_SHIFT_B, 10)])

        self.lib.RecipesXp4_hostReset()
        self.setup_wb_tables()
        self.lib.RecipesXp4_hostSetWbKey(2)  # already in Kelvin, WB bit omitted
        r2 = Recipe(kelvin=5600, shift_r=1, shift_b=-2,
                    present=PRESENT['KELVIN'] | PRESENT['SHIFT'])
        self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r2)), 3)
        self.assertEqual(self.calls(), [(P_KELVIN, 1), (P_SHIFT_R, 8), (P_SHIFT_B, 11)])

    def test_clarity_and_fx_blue_skip_without_their_mods(self):
        r = Recipe(clarity=-4, chrome_blue=2, present=PRESENT['CLARITY'] | PRESENT['CHROME_BLUE'])
        self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 0)
        self.assertEqual(self.calls(), [])


class EffectModsTests(unittest.TestCase):
    lib = None

    @classmethod
    def setUpClass(cls):
        cls.lib = load(with_effect_mods=True)

    def setUp(self):
        self.lib.RecipesXp4_hostReset()
        self.lib.RecipesXp4_hostHooksReset()

    def entries(self):
        lib = self.lib
        return ((lib.RecipesXp4_hostClarityCalls(), lib.RecipesXp4_hostClarityValue(),
                 lib.RecipesXp4_hostClarityPersist()),
                (lib.RecipesXp4_hostBlueCalls(), lib.RecipesXp4_hostBlueValue(), lib.RecipesXp4_hostBluePersist()))

    def test_clarity_and_fx_blue_go_to_their_mods_and_persist(self):
        r = Recipe(clarity=-4, chrome_blue=2, present=PRESENT['CLARITY'] | PRESENT['CHROME_BLUE'])
        self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 2)
        self.assertEqual(self.entries(), ((1, -4, 1), (1, 2, 1)))
        self.assertEqual(self.lib.RecipesXp4_hostCallCount(), 0)   # no stock setting is touched

    def test_values_are_clamped_and_absent_bits_skip(self):
        r = Recipe(clarity=9, chrome_blue=7, present=PRESENT['CLARITY'] | PRESENT['CHROME_BLUE'])
        self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 2)
        self.assertEqual(self.entries(), ((1, 5, 1), (1, 2, 1)))
        self.lib.RecipesXp4_hostHooksReset()
        r = Recipe(clarity=3, chrome_blue=1, present=PRESENT['COLOR'])
        self.lib.RecipesXp4_apply(ctypes.byref(r))
        self.assertEqual(self.entries(), ((0, 0, 0), (0, 0, 0)))

    def test_outside_a_settings_mode_nothing_is_applied(self):
        self.lib.RecipesXp4_hostSetUiMode(0)
        r = Recipe(clarity=-4, chrome_blue=2, present=PRESENT['CLARITY'] | PRESENT['CHROME_BLUE'])
        self.assertLess(self.lib.RecipesXp4_apply(ctypes.byref(r)), 0)
        self.assertEqual(self.entries(), ((0, 0, 0), (0, 0, 0)))


class FieldsXs10Tests(unittest.TestCase):
    """fields.c built with the X-S10 3.11's ids: no Kelvin, and the two AUTO priority white balances."""
    lib = None
    WB_ID, KELVIN_ID, SHIFT_R, SHIFT_B, HIGHLIGHT, FILM_ID = 0x3c5, 0x3c7, 0x477, 0x495, 0x471, 0x446

    @classmethod
    def setUpClass(cls):
        cls.lib = load(ids='xs10-311')

    def setUp(self):
        self.lib.RecipesXp4_hostReset()
        self._keepalive = []
        self.add_table(self.WB_ID, [(0, 0, 0, 2), (1, 0, 0, 0x8020), (2, 0, 0, 0x8021), (3, 0, 0, 0x8007)])
        for prop in (self.SHIFT_R, self.SHIFT_B):
            self.add_table(prop, [(i, NONE, 9 - i, 9 - i) for i in range(19)])

    add_table = FieldsTests.add_table
    read_current = FieldsTests.read_current

    def show(self, **rows):
        for name, row in rows.items():
            self.lib.RecipesXp4_hostSetEffectiveKey(getattr(self, name), row)

    def test_a_body_without_kelvin_reads_the_rest(self):
        self.add_table(self.FILM_ID, XS10_FILM_ROWS)
        self.add_table(self.KELVIN_ID, [(0, NONE, 30, 10000), (10, NONE, 20, 5600)])
        self.add_table(self.HIGHLIGHT, [(i, 0, 0, 40 - 5 * i) for i in range(13)])    # half steps, as the camera's
        self.show(FILM_ID=15, WB_ID=3, KELVIN_ID=1, SHIFT_R=9, SHIFT_B=9, HIGHLIGHT=11)
        r = self.read_current()
        self.assertEqual((r.film_key, r.wb, r.kelvin, r.highlight_tenths), (0x11, WB['KELVIN'], 0, -15))
        self.assertEqual(r.present, PRESENT['FILM'] | PRESENT['WB'] | PRESENT['SHIFT'] | PRESENT['HIGHLIGHT_TENTHS'])

    def test_the_auto_priority_white_balances_apply_and_read_back_with_their_shift(self):
        for row, mode in ((1, 'AUTO_WHITE_PRIORITY'), (2, 'AUTO_AMBIENCE_PRIORITY')):
            self.show(WB_ID=row, SHIFT_R=7, SHIFT_B=12)
            r = self.read_current()
            self.assertEqual((r.wb, r.shift_r, r.shift_b), (WB[mode], 2, -3))
            self.assertEqual(r.present, PRESENT['WB'] | PRESENT['SHIFT'])
            self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 3, mode)

    def test_a_stock_film_goes_through_the_film_choice(self):
        """film-sims' choice sees it and drops an added film, which PROVIA would leave in use."""
        self.add_table(self.FILM_ID, XS10_FILM_ROWS)
        self.lib.RecipesXp4_hostSetFilmChoiceStatus(0)
        self.lib.RecipesXp4_apply(ctypes.byref(Recipe(film_key=1, present=PRESENT['FILM'])))
        self.assertEqual([(self.lib.RecipesXp4_hostCallProp(0), self.lib.RecipesXp4_hostCallKey(0),
                           self.lib.RecipesXp4_hostCallHooked(0))], [(self.FILM_ID, 0, 1)])

    def test_settings_without_recipe_values_here_still_mark_the_name(self):
        """COLOR CHROME FX BLUE and CLARITY; the temperature only at white balance K."""
        named = lambda: name_of(self.lib, self.read_current())
        self.lib.RecipesXp4_apply(ctypes.byref(Recipe(name=b'LOOK', present=0)))
        for setting in (0xd7, 0x3d5):
            self.assertEqual(named(), b'LOOK')
            self.lib.RecipesXp4_hostSetEffectiveKey(setting, 1)
            self.assertEqual(named(), b'LOOK*', hex(setting))
            self.lib.RecipesXp4_hostSetEffectiveKey(setting, 0)
        self.show(KELVIN_ID=5000)
        self.assertEqual(named(), b'LOOK')
        self.show(WB_ID=3)
        self.lib.RecipesXp4_apply(ctypes.byref(Recipe(name=b'WARM', present=0)))
        self.assertEqual(named(), b'WARM')
        self.show(KELVIN_ID=5010)
        self.assertEqual(named(), b'WARM*')


class FieldsXt4Tests(unittest.TestCase):
    """fields.c built with the X-T4 2.12's ids: its property ids, films and stock settings."""
    lib = None
    FILM_PROPERTIES = (0x42e, 0x42f, 0x430)
    P = dict(FILM=0x42e, ACROS=0x42f, MONO=0x430, WB=0x3af, KELVIN=0x3b1, NR=0x3bd, DR=0x443,
             COLOR=0x450, SHARP=0x452, HIGH=0x456, SHADOW=0x458, SR=0x45c, SB=0x47a, GRAIN=0xd0,
             GRAIN_SIZE=0xd1, CHROME=0xd3, BLUE=0xd4, CLARITY=0x3bf)

    @classmethod
    def setUpClass(cls):
        cls.lib = load(ids='xt4-212')

    def setUp(self):
        self.lib.RecipesXp4_hostReset()
        self._keepalive = []

    add_table = FieldsTests.add_table
    calls = FieldsTests.calls
    film_calls = FieldsTests.film_calls

    def test_films_apply_the_row_holding_their_code(self):
        for name, prop, row in [('Provia', 0x42e, 0), ('Classic Chrome', 0x42e, 0xe), ('Classic Neg.', 0x42e, 0xf),
                                ('Eterna', 0x42e, 0x10), ('Eterna Bleach Bypass', 0x42e, 0x11),
                                ('Bleach Bypass', 0x42e, 0x11), ('Sepia', 0x42e, 5), ('Acros', 0x42f, 0x13),
                                ('Acros+R', 0x42f, 0x14), ('Acros+Ye', 0x42f, 0x15), ('Acros+G', 0x42f, 0x16),
                                ('Monochrome', 0x430, 8), ('Monochrome+R', 0x430, 9), ('Monochrome+Ye', 0x430, 0xa),
                                ('Monochrome+G', 0x430, 0xb)]:
            self.assertEqual(self.film_calls(XT4_FILM_ROWS, name), [(prop, row, 0)], name)

    def test_added_films_use_the_x_t4_choice_keys(self):
        """Added films start at key 0x20; CLASSIC Neg. and ETERNA BLEACH BYPASS are stock."""
        for name, key in [('Nostalgic Neg.', 0x20), ('Reala Ace', 0x21), ('Neutral', 0x22), ('Positive Film', 0x23)]:
            self.assertEqual(self.film_calls(XT4_FILM_ROWS, name, 0), [(0x42e, key, 1)], name)
            self.assertEqual(self.film_calls(XT4_FILM_ROWS, name), [], name)
        self.assertEqual(self.film_calls(XT4_FILM_ROWS, 'Classic Neg.', 0), [(0x42e, 0xf, 1)])
        rows = [row for row in XT4_FILM_ROWS if row[3] not in (0x11, 0x12)]
        for name in ('Classic Neg.', 'Bleach Bypass'):     # never another added film's key
            self.assertEqual(self.film_calls(rows, name, 0), [], name)

    def test_read_current_names_every_stock_film(self):
        self.add_table(self.P['FILM'], XT4_FILM_ROWS)
        named = {}
        for row, (_, _, _, code) in enumerate(XT4_FILM_ROWS):
            self.lib.RecipesXp4_hostSetEffectiveKey(self.P['FILM'], row)
            r = Recipe()
            mask = self.lib.RecipesXp4_readCurrent(ctypes.byref(r))
            self.assertEqual(bool(mask & PRESENT['FILM']), code != NONE, row)
            if code != NONE:
                self.assertEqual(r.film_key, code)
                self.assertEqual(self.lib.FM_RecipeCode_film(r.film_name), code, r.film_name)
                named[row] = r.film_name
        self.assertEqual((named[0xf], named[0x11], named[0x15]), (b'Classic Neg.', b'Eterna Bleach Bypass', b'Acros+Ye'))

    def test_apply_uses_the_x_t4_properties(self):
        P = self.P
        self.add_table(P['FILM'], XT4_FILM_ROWS)
        self.add_table(P['ACROS'], XT4_FILM_ROWS)
        self.add_table(P['DR'], [(0, NONE, 0, 0xffff), (1, NONE, 1, 100), (2, NONE, 2, 200), (3, NONE, 3, 400),
                                 (4, NONE, 4, 800), (5, NONE, 5, NONE)])
        self.add_table(P['WB'], [(0, 0, 0, 2), (1, 1, 1, 32800), (2, 2, 2, 32801), (6, 6, 13, 0x8007)])
        tone = [(12 - i, NONE, 16 - i, 40 - 5 * i) for i in range(13)]
        self.add_table(P['HIGH'], tone)
        self.add_table(P['SHADOW'], tone)
        self.add_table(P['SR'], [(i, NONE, 9 - i, 9 - i) for i in range(19)])
        self.add_table(P['SB'], [(i, NONE, 9 - i, 9 - i) for i in range(19)])
        self.add_table(P['COLOR'], [(3, NONE, 0, 40), (0, NONE, 4, 0)])
        self.add_table(P['GRAIN'], [(0, NONE, 2, 3), (1, NONE, 1, 2), (2, NONE, 0, 1)])
        self.add_table(P['CHROME'], [(0, NONE, 0, 1), (1, NONE, 1, 2), (2, NONE, 2, 3)])
        self.add_table(P['BLUE'], [(0, NONE, 0, 1), (1, NONE, 1, 2), (2, NONE, 2, 3)])
        self.add_table(P['CLARITY'], [(10 - i, NONE, 5 - i, 50 - 10 * i) for i in range(11)])
        self.lib.RecipesXp4_hostSetWbKey(3)
        r = Recipe(film_key=0xe, dr=100, wb=WB['KELVIN'], kelvin=5604, shift_r=2, shift_b=-1, color=4,
                   highlight=1, shadow=-2, grain=2, chrome=1, chrome_blue=2, clarity=-3,
                   present=PRESENT['FILM'] | PRESENT['DR'] | PRESENT['WB'] | PRESENT['KELVIN'] |
                   PRESENT['SHIFT'] | PRESENT['COLOR'] | PRESENT['HIGHLIGHT'] | PRESENT['SHADOW'] |
                   PRESENT['GRAIN'] | PRESENT['CHROME'] | PRESENT['CHROME_BLUE'] | PRESENT['CLARITY'])
        self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 13)
        self.assertEqual(self.calls(), [
            (P['ACROS'], 0x14), (P['DR'], 1), (P['WB'], 3), (P['KELVIN'], 5600), (P['SR'], 7), (P['SB'], 10),
            (P['COLOR'], 0), (P['HIGH'], 6), (P['SHADOW'], 12), (P['GRAIN'], 0), (P['GRAIN_SIZE'], 1),
            (P['CHROME'], 1), (P["BLUE"], 2), (P["CLARITY"], 8)])

    def test_auto_priority_white_balance_has_rows_here(self):
        self.add_table(self.P['WB'], [(0, 0, 0, 2), (1, 1, 1, 32800), (2, 2, 2, 32801)])
        self.assertEqual((self.lib.FM_RecipeCode_whiteBalance(WB['AUTO_WHITE_PRIORITY']),
                          self.lib.FM_RecipeCode_whiteBalance(WB['AUTO_AMBIENCE_PRIORITY'])), (0x8020, 0x8021))
        r = Recipe(wb=WB['AUTO_AMBIENCE_PRIORITY'], present=PRESENT['WB'])
        self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 1)
        self.assertEqual(self.calls(), [(self.P['WB'], 2)])

    def test_read_current_reads_kelvin_raw_and_stock_clarity(self):
        P = self.P
        self.add_table(P['WB'], [(0, 0, 0, 2), (6, 6, 13, 0x8007)])
        self.add_table(P['CLARITY'], [(10 - i, NONE, 5 - i, 50 - 10 * i) for i in range(11)])
        self.add_table(P['BLUE'], [(0, NONE, 0, 1), (1, NONE, 1, 2), (2, NONE, 2, 3)])
        self.add_table(P['DR'], [(0, NONE, 0, 0xffff), (4, NONE, 4, 800)])
        for prop, key in [(P['WB'], 1), (P['KELVIN'], 5600), (P['CLARITY'], 8), (P['BLUE'], 1), (P['DR'], 1)]:
            self.lib.RecipesXp4_hostSetEffectiveKey(prop, key)
        r = Recipe()
        mask = self.lib.RecipesXp4_readCurrent(ctypes.byref(r))
        self.assertEqual((r.wb, r.kelvin, r.clarity, r.chrome_blue), (WB['KELVIN'], 5600, -3, 1))
        for bit in ('WB', 'KELVIN', 'CLARITY', 'CHROME_BLUE'):
            self.assertTrue(mask & PRESENT[bit], bit)
        self.assertFalse(mask & PRESENT['DR'])   # 800 is not a recipe value


class GrainSizeTests(unittest.TestCase):
    """GRAIN EFFECT > SIZE is a setting of these bodies: a recipe's size reaches it and reads back (key 0 LARGE,
    key 1 SMALL, in the order of its menu's texts)."""
    BODIES = {'xt4-212': (0xd0, 0xd1), 'xs10-311': (0xd3, 0xd4), 'xe4-201': (0xdb, 0xdc),
              'xt30ii-204': (0xe8, 0xe9)}
    SIZE_ROWS = [(1, NONE, 1, NONE), (0, NONE, 0, NONE)]     # setp_conv_tables[UI_SETP_GRAIN_SIZE] on each of them

    add_table = FieldsTests.add_table
    calls = FieldsTests.calls

    def test_a_recipes_size_is_applied_and_read_back(self):
        for body, (grain, size) in self.BODIES.items():
            with self.subTest(body=body):
                self.lib = load(ids=body)
                self.lib.RecipesXp4_hostReset()
                self._keepalive = []
                self.add_table(grain, [(0, NONE, 2, 3), (1, NONE, 1, 2), (2, NONE, 0, 1)])
                self.add_table(size, self.SIZE_ROWS)
                for large, key in ((1, 0), (0, 1)):
                    before = len(self.calls())
                    r = Recipe(grain=2, grain_large=large, present=PRESENT['GRAIN'])
                    self.assertGreaterEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 1)
                    self.assertEqual(self.calls()[before:], [(grain, 0), (size, key)])
                before = len(self.calls())
                r = Recipe(grain=2, grain_size_unknown=1, present=PRESENT['GRAIN'])
                self.assertEqual(self.lib.RecipesXp4_apply(ctypes.byref(r)), 1)
                self.assertEqual(self.calls()[before:], [(grain, 0)])     # an unknown size leaves the camera's
                self.lib.RecipesXp4_hostSetEffectiveKey(grain, 0)
                for key, expected in ((0, (2, 1, 0)), (1, (2, 0, 0)), (99, (2, 0, 1))):
                    self.lib.RecipesXp4_hostSetEffectiveKey(size, key)
                    out = Recipe()
                    mask = self.lib.RecipesXp4_readCurrent(ctypes.byref(out))
                    self.assertTrue(mask & PRESENT['GRAIN'])
                    self.assertEqual((out.grain, out.grain_large, out.grain_size_unknown), expected)

    def test_every_body_with_the_setting_is_covered(self):
        """A body whose firmware names UI_SETP_GRAIN_SIZE must have it in property_ids.json, or its recipes lose it."""
        spec = property_ids.table()
        named = {}
        for target in spec['targets']:
            settings = property_ids.fact_names(target) or {}
            if 'UI_SETP_GRAIN_SIZE' in settings:
                named[target] = (settings['UI_SETP_GRAIN'], settings['UI_SETP_GRAIN_SIZE'])
        self.assertEqual(named, self.BODIES)
        for target, (_, size) in self.BODIES.items():
            with self.subTest(target=target):
                self.assertEqual(ConvTableTests().rows(target, size), self.SIZE_ROWS)


# The values fields.c can apply per field (WbCode, NrCode, the clamps and scales in RecipesXp4_apply), by
# property_ids.json field macro. The film codes are film_names' below ADDED_FILM_FIRST.
FIELD_VALUES = {
    'P_DR': [0xffff, 100, 200, 400],
    'P_WB': [2, 4, 0x8006, 0x8001, 0x8002, 0x8003, 6, 8, 0x8008, 0x8009, 0x800a, 0x8007],
    'P_SHIFT_R': list(range(-9, 10)), 'P_SHIFT_B': list(range(-9, 10)),
    'P_COLOR': list(range(-40, 41, 10)), 'P_SHARPNESS': list(range(-40, 41, 10)),
    'P_HIGHLIGHT': list(range(-20, 41, 10)), 'P_SHADOW': list(range(-20, 41, 10)),
    'P_NR': [0x8000, 0x7000, 0x4000, 0x3000, 0x2000, 0x1000, 0x0000, 0x6000, 0x5000],
    'P_GRAIN': [1, 2, 3], 'P_CHROME': [1, 2, 3],
    'FILM_PROPERTY': [1, 2, 3, 4, 5, 0xa, 0xb, 0x10, 0x11, 0x12],
    'ACROS_PROPERTY': [0xc, 0xd, 0xe, 0xf], 'MONO_PROPERTY': [6, 7, 8, 9],
}
# Film codes a body has no stock row for: they apply as film-sims added films where the body has them.
ADDED_ONLY = {'xt3-511': {'FILM_PROPERTY': {0x11, 0x12}}}
# Bodies whose Kelvin property takes the temperature itself (property_ids.json RX_KELVIN_RAW): it has no table.
RAW_KELVIN = {'xt4-212', 'xt30ii-204'}
# Values only some bodies apply, from settings the X-T3 lacks: {target: {property: values}}.
STOCK_ONLY = {'xt4-212': {0x3af: [0x8020, 0x8021], 0xd4: [1, 2, 3], 0x3bf: list(range(-50, 51, 10))},
              'xs10-311': {0x3c5: [0x8020, 0x8021]}}


class ConvTableTests(unittest.TestCase):
    """The conversion tables of the bodies in recipe-ids/property_ids.json, read from their images when present (Git LFS):
    the pinned film tables are the images', and every value fields.c can apply to a field resolves to a row of that
    body's table for it, or the body skips the field."""

    def rows(self, firmware_id, prop):
        """{c0, c1, c2, c3} rows of setp_conv_tables[prop] up to the terminator; None for a NULL table."""
        import json
        import struct
        from decomp.mods.lib.films.xt3 import curve_registry
        try:
            read = curve_registry.firmware_reader(firmware_id)
        except Exception as error:      # the image is not materialized
            self.skipTest(f'{firmware_id} image unavailable: {error}')
        target = json.loads((ROOT / f'decomp/mods/targets/{firmware_id}.json').read_text())
        if 'setp_conv_tables' in target.get('symbols', {}):
            tables = int(target['symbols']['setp_conv_tables'], 16)
        else:       # a target that takes every symbol from its located map
            facts = json.loads(stock_facts.target_file(target, 'symbol_map').read_text()) if 'symbol_map' in target else {}
            located = facts.get('facts', {}).get('mod_symbols', {}).get('value', {}).get('symbols', {})
            if 'setp_conv_tables' not in located:
                self.skipTest(f'{firmware_id} does not locate setp_conv_tables yet')
            tables = located['setp_conv_tables']['address']
        pointer = struct.unpack('<I', read(tables + 4 * prop, 4))[0]
        if not pointer:
            return None
        rows = []
        while len(rows) < 48:
            row = struct.unpack('<4I', read(pointer + 16 * len(rows), 16))
            if row in ((0xffff,) * 4, (0xffffffff,) * 4):
                return rows
            rows.append(row)
        self.fail(f'{firmware_id} table {prop:#x} has no terminator')

    def test_xt3_film_rows_match_the_image(self):
        for prop in (0x2fc, 0x2fd, 0x2fe):
            self.assertEqual([(row[0], row[3]) for row in self.rows('xt3-511', prop)],
                             [(row[0], row[3]) for row in XT3_FILM_ROWS], hex(prop))

    def test_xs10_film_rows_match_the_image(self):
        for prop in (0x446, 0x447, 0x448):
            self.assertEqual([(row[0], row[3]) for row in self.rows('xs10-311', prop)],
                             [(row[0], row[3]) for row in XS10_FILM_ROWS], hex(prop))

    def test_xe4_film_rows_match_the_image(self):
        for prop in (0x42d, 0x42e, 0x42f):
            self.assertEqual([(row[0], row[3]) for row in self.rows('xe4-201', prop)],
                             [(row[0], row[3]) for row in XE4_FILM_ROWS], hex(prop))

    def test_xt4_film_rows_match_the_image(self):
        for prop in (0x42e, 0x42f, 0x430):
            self.assertEqual([(row[0], row[3]) for row in self.rows('xt4-212', prop)],
                             [(row[0], row[3]) for row in XT4_FILM_ROWS], hex(prop))

    def test_values_only_one_body_applies_have_rows_there(self):
        for target, fields in STOCK_ONLY.items():
            for prop, wanted in fields.items():
                with self.subTest(target=target, prop=hex(prop)):
                    values = {ctypes.c_int32(row[3]).value for row in self.rows(target, prop)}
                    self.assertFalse(set(wanted) - values)

    def test_the_x_t3_has_no_auto_priority_white_balance(self):
        """Why property_ids.json declares them per body (RX_WB_AUTO_PRIORITY)."""
        xt3 = {ctypes.c_int32(row[3]).value for row in self.rows('xt3-511', P_WB)}
        self.assertFalse({0x8020, 0x8021} & xt3)

    def test_every_applied_value_has_a_row_on_each_body(self):
        spec = property_ids.table()
        self.assertEqual(set(FIELD_VALUES) | {'P_KELVIN'}, set(spec['fields']))
        for target in spec['targets']:
            ids, _ = property_ids.target_ids(target, spec)
            skip = spec['targets'][target].get('skip', {})
            for macro, name in spec['fields'].items():
                with self.subTest(target=target, field=macro):
                    rows = self.rows(target, ids[name])
                    if macro in skip:
                        continue
                    if macro == 'P_KELVIN' and target in RAW_KELVIN:
                        self.assertIsNone(rows, f'{target}: {name} has a table; apply its rows')
                        continue
                    self.assertIsNotNone(rows, f'{target}: {name} has no conversion table; skip {macro}')
                    if macro == 'P_KELVIN':     # nearest_key: any value row will do
                        self.assertTrue([row for row in rows if row[3] != NONE], name)
                        continue
                    values = {ctypes.c_int32(row[3]).value for row in rows if row[3] != NONE}
                    missing = set(FIELD_VALUES[macro]) - values - ADDED_ONLY.get(target, {}).get(macro, set())
                    self.assertFalse(missing, f'{target}: {name} has no row for {sorted(missing)}')

    def test_a_skipped_field_has_no_table(self):
        """A field is skipped only where its table cannot resolve a value: the X-S10's Kelvin table is NULL."""
        spec = property_ids.table()
        for target, source in spec['targets'].items():
            ids, _ = property_ids.target_ids(target, spec)
            for macro in source.get('skip', {}):
                self.assertIsNone(self.rows(target, ids[spec['fields'][macro]]), (target, macro))


if __name__ == '__main__':
    unittest.main()
