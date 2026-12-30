"""RECIPE IN EXIF on X-Processor 4, on the host: the comment for the settings recipes/xp4 reads back, and that
lib/picture-metadata/xp4/user-comment writes the UserComment row's 256 source bytes and nothing else."""
import ctypes
import json
from pathlib import Path
import unittest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

from decomp.mods.recipes.tests.test_xp4_fields import PRESENT, WB, Recipe

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
SLOT, SLOT_SIZE = 0x198, 256        # the X-T4 2.12's and X-S10 3.11's row
FLAGS = ('-fPIC', '-std=c11', '-Wall', '-Wextra', '-Werror')
GUARD = 0xa5
# The recipe the X-S10 guide applies (walkthroughs/xs10), as RecipesXp4_readCurrent reads it back.
READBACK = dict(film_key=0x11, film_name=b'Classic Neg.', dr=200, wb=WB['DAYLIGHT'], shift_r=3, shift_b=-2,
                color=2, highlight=-1, highlight_tenths=-10, shadow=1, shadow_tenths=10, sharpness=-1, nr=-2,
                grain=2, grain_size_unknown=1, chrome=1)
EVERY = sum(PRESENT[name] for name in ('FILM', 'DR', 'WB', 'SHIFT', 'COLOR', 'HIGHLIGHT', 'SHADOW', 'SHARPNESS',
                                       'NR', 'GRAIN', 'CHROME', 'HIGHLIGHT_TENTHS', 'SHADOW_TENTHS'))


def load():
    libs = MOD.parent / 'lib'
    include = (libs / 'recipe-comment/include', MOD / 'tests/host', MOD.parent / 'recipes/xp4', libs / 'event/include', libs / 'recipe-in-use/include',
               libs / 'picture-metadata/include', libs / 'picture-metadata/camera/source-comment/include')
    objects = tuple(HostObject(MOD.parent / source, FLAGS, include, optional_warnings=False)
                    for source in ('recipe-exif/tests/xp4_host.c', 'lib/recipe-comment/comment.c', 'recipes/xp4/in_use.c',
                                   'lib/recipe-in-use/recipe_in_use.c', 'lib/event/dispatch.c'))
    lib = ctypes.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('recipe_exif_xp4', objects))))
    lib.RecipeExifXp4_hostFill.restype = ctypes.c_uint
    lib.RecipeExifXp4_hostFill.argtypes = [ctypes.c_void_p, ctypes.POINTER(Recipe), ctypes.c_char_p, ctypes.c_int]
    lib.RecipeExifXp4_hostSlot.restype = ctypes.c_uint
    return lib


class Xp4ExifTests(unittest.TestCase):
    lib = None

    @classmethod
    def setUpClass(cls):
        cls.lib = load()

    def fill(self, recipe, name, edited=0, size=SLOT + SLOT_SIZE + 64):
        """(length, the source block after the fill) for a block of `size` guard bytes."""
        block = (ctypes.c_ubyte * size)(*([GUARD] * size))
        length = self.lib.RecipeExifXp4_hostFill(ctypes.addressof(block), ctypes.byref(recipe), name, edited)
        return length, bytes(block)

    def text(self, recipe, name, edited=0):
        length, block = self.fill(recipe, name, edited=edited)
        slot = block[SLOT:SLOT + SLOT_SIZE]
        self.assertEqual(slot[:8], b'ASCII\0\0\0')
        return slot[8:length].decode('ascii')

    def test_the_slot_is_the_targets_row(self):
        self.assertEqual(self.lib.RecipeExifXp4_hostSlot(), SLOT)

    def test_only_bodies_with_the_rows_facts_build_the_hook(self):
        # exif_ifd_write and the row are known on these two; any other body, such as the X-T3 5.11, writes nothing.
        hooked = set()
        for path in sorted((MOD.parent / 'targets/wiring').glob('*.json')):
            parts = json.loads(path.read_text())['libs'].get('picture-metadata', [])
            if 'picture-metadata/xp4/user-comment' in parts:
                self.assertNotIn('picture-metadata/camera/no-user-comment', parts, path.name)
                hooked.add(path.stem)
        self.assertEqual(hooked, {'xt4-212', 'xs10-311'})

    def test_only_the_usercomment_bytes_are_written(self):
        # The longest text: a name past any recipe name's 31 characters and every setting off its default.
        recipe = Recipe(present=EVERY, **dict(READBACK, film_name=b'Eterna Bleach Bypass', highlight_tenths=-15,
                                              shadow_tenths=35, color=-4, sharpness=-4, nr=-4, shift_r=-9,
                                              shift_b=-9))
        for name in (b'N' * 400, b'Readback', None):
            length, block = self.fill(recipe, name)
            self.assertLessEqual(length, 248, name)
            self.assertEqual(block[:SLOT], bytes([GUARD]) * SLOT, name)
            self.assertEqual(block[SLOT + SLOT_SIZE:], bytes([GUARD]) * 64, name)
            self.assertEqual(block[SLOT + length:SLOT + SLOT_SIZE], bytes(SLOT_SIZE - length), name)
        self.assertEqual(length, 8 + len(self.text(recipe, None)))

    def test_a_block_that_ends_with_the_slot_is_enough(self):
        length, block = self.fill(Recipe(present=EVERY, **READBACK), b'Readback', size=SLOT + SLOT_SIZE)
        self.assertEqual(block[:SLOT], bytes([GUARD]) * SLOT)
        self.assertEqual(len(block), SLOT + SLOT_SIZE)

    def test_the_guides_recipe(self):
        self.assertEqual(self.text(Recipe(present=EVERY, **READBACK), b'Readback'),
                         'FujiMod Recipe: Readback | Classic Neg. | DR200 WB Daylight R+3 B-2 H-1 S+1 C+2 Sharp-1 '
                         'NR-2 Grain Strong CC Weak')

    def test_no_recipe_applied_is_custom(self):
        self.assertEqual(self.text(Recipe(present=PRESENT['FILM'] | PRESENT['DR'], film_name=b'Provia'), None),
                         'FujiMod Recipe: Custom | Provia | DR-Auto')

    def test_edited_recipe_has_trailing_star(self):
        self.assertEqual(self.text(Recipe(present=EVERY, **READBACK), b'Readback', edited=1),
                         'FujiMod Recipe: Readback* | Classic Neg. | DR200 WB Daylight R+3 B-2 H-1 S+1 C+2 Sharp-1 '
                         'NR-2 Grain Strong CC Weak')

    def test_half_steps_and_white_balance_without_its_kelvin(self):
        recipe = Recipe(present=PRESENT['WB'] | PRESENT['SHIFT'] | PRESENT['HIGHLIGHT_TENTHS'] | PRESENT['SHADOW_TENTHS'],
                        wb=WB['KELVIN'], shift_r=1, shift_b=0, highlight=-1, highlight_tenths=-15, shadow=0,
                        shadow_tenths=5)
        # Kelvin is not read where recipes skips it: the white balance is left out, its shift stays.
        self.assertEqual(self.text(recipe, b'Half'), 'FujiMod Recipe: Half | R+1 H-1.5 S+0.5')
        recipe.present |= PRESENT['KELVIN']
        recipe.kelvin = 5600
        self.assertEqual(self.text(recipe, b'Half'), 'FujiMod Recipe: Half | WB 5600K R+1 H-1.5 S+0.5')

    def test_white_balance_modes_the_comment_has_no_name_for_stay_out(self):
        for mode in ('CUSTOM_3', 'AUTO_WHITE_PRIORITY'):
            self.assertEqual(self.text(Recipe(present=PRESENT['WB'], wb=WB[mode]), b'X'), 'FujiMod Recipe: X')


if __name__ == '__main__':
    unittest.main()
