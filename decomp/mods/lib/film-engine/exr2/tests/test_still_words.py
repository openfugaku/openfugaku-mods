"""Still words of the X100VI for its films, compiled on the host against stand-in stock builders."""
import ctypes
from pathlib import Path
import shutil
import subprocess
import unittest

from tools import stock_facts

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = HERE.parents[5]
BUILD = HERE/'out/tests'
ETERNA, NEUTRAL, ACROS, PROVIA = 14, 19, 20, 0

# Stand-ins write fixed words, so a test sees which fields a hook replaced.
STOCK = r'''
#include <string.h>
#include "fm_film_exr2.h"
#include "connectivity/ptp/vendor/imaging_config/scan_option_layout.h"
#include "connectivity/ptp/vendor/imaging_config/scan_ten_bit_coefficients.h"
#include "connectivity/ptp/vendor/imaging_config/scan_parameter_record.h"
#include "connectivity/ptp/vendor/imaging_config/scan_export_parameters.h"
#include "connectivity/ptp/vendor/imaging_config/scan_initial_nine_bit.h"
#include "connectivity/ptp/vendor/imaging_config/scan_byte_gain.h"
unsigned int looks_enabled = 1;
/* Films 14 to 23 are the X100VI's, but Neutral (19), and develop while looks_enabled. */
FM_FilmAnswer FM_FilmExr2_lookOf(unsigned int stored, FM_FilmId *film, FM_FilmLook *look)
{
    *film = stored;
    if (!looks_enabled || stored < 14 || stored > 23) return FM_FILM_STOCK;
    *look = (FM_FilmLook){.ported = stored != 19, .monochrome_detail = stored >= 20};
    return FM_FILM_ADDED;
}
void scan_compute_ten_bit_coefficients(const struct scan_options *o, struct scan_ten_bit_coefficients *out)
{
    (void)o; out->enabled = 1;
    for (int i = 0; i != 15; ++i) out->coefficients[i] = 800 + i;
}
void scan_compute_parameter_record(const struct scan_options *o, struct scan_parameter_record *out)
{
    (void)o; memcpy(out->parameters, "\x1f\x10\x10\0\0\0\0\0\0\0", 10); out->lower = 64; out->upper = 48;
    for (int i = 0; i != 10; ++i) ((struct scan_initial_nine_bit_coefficients *)out)->coefficients[i] = 300 + i;
    memcpy(((struct scan_initial_parameter_record *)out)->parameters, "\x08\x30\x40\0\x8c\xfb\0\x30", 8);
    ((struct scan_byte_gain_output *)out)->gain = 24;
}
void scan_compute_export_parameters(const struct scan_options *o, struct scan_export_parameters *out)
{
    (void)o; out->words[0] = 10; out->words[1] = out->words[2] = 200;
    out->tail[0] = 16; out->tail[1] = 16; out->tail[2] = 8;
}
struct scan_options film_acros_test_options;
void film_acros_test_select(int film, int iso_class)
{
    film_acros_test_options.option_114 = film; film_acros_test_options.option_0f4 = iso_class;
    film_acros_test_options.option_118 = 2;
}
void film_test_sharpness(int option) { film_acros_test_options.option_118 = option; }
'''
STOCK_KERNEL = [800 + i for i in range(15)]
STOCK_DEMOSAIC = bytes([10, 0, 200, 0, 200, 0, 16, 16, 8])
STOCK_RINGS = bytes([31, 16, 16] + [0]*7 + [64, 48])
STOCK_DETAIL = ([300 + i for i in range(10)], bytes([8, 48, 64, 0, 140, 251, 0, 48]), 24, STOCK_RINGS)
COLOR_KERNELS = [256, 55, -43, -21, -29, 0, 3, 0, 0, 0], [256, 88, 0, -52, -46, -8, 0, 0, 0, 0]
COLOR_UPPER = [56]*5 + [48, 48, 32, 24, 24]
COLOR_GAIN = [41]*4 + [31] + [10]*5
PROFILE_4 = [488, 161, 53, -76, -23, 11, 13, 4, 0, 0, 8, 2, 0, 0, 0]
PROFILE_5 = [664, 148, 33, -103, -23, 16, 55, 12, -9, 5, -19, -4, 3, -2, 1]
THRESHOLDS = [(200, 100)]*4 + [(400, 100)]*2 + [(800, 200), (800, 400), (800, 400), (1600, 800)]


class StillWordsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        BUILD.mkdir(parents=True, exist_ok=True)
        (BUILD/'stock.c').write_text(STOCK)
        library = BUILD/'still_words.so'
        subprocess.run([shutil.which('cc'), '-std=c11', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                        '-DX70MOD_H', '-DX70_SHARED=', '-DFM_HOOK_CALL(...)=',
                        '-include', str(BUILD/'stock.c'), '-I', str(ROOT/'decomp/mods/include'),
                        '-I', str(LIB/'include'), '-I', str(LIB/'../include'),
                        '-I', str(LIB/'../../event/include'), '-I', str(LIB/'../../still-passes/include'),
                        *stock_facts.include_flags(), str(LIB/'still-words/still_words.c'), '-o', str(library)], check=True)
        cls.native = ctypes.CDLL(str(library))
        cls.options = ctypes.c_char.in_dll(cls.native, 'film_acros_test_options')

    def run_hook(self, name, film, iso_class, size):
        out = (ctypes.c_ubyte*size)()
        self.native.film_acros_test_select(film, iso_class)
        getattr(self.native, name)(ctypes.byref(self.options), out)
        return bytes(out)

    def words(self, film, iso_class):
        raw = self.run_hook('film_still_luma_filter', film, iso_class, 38)
        kernel = [int.from_bytes(raw[8 + 2*i:10 + 2*i], 'little', signed=True) for i in range(15)]
        return (kernel, self.run_hook('film_acros_demosaic', film, iso_class, 0x29)[0x20:0x29],
                self.detail(film, iso_class)[3])

    def detail(self, film, iso_class, sharpness_option=2):
        out = (ctypes.c_ubyte*0x46)()
        self.native.film_acros_test_select(film, iso_class)
        self.native.film_test_sharpness(sharpness_option)
        self.native.film_still_detail(ctypes.byref(self.options), out)
        raw = bytes(out)
        return ([int.from_bytes(raw[2 + 2*i:4 + 2*i], 'little', signed=True) for i in range(10)],
                raw[0x1d:0x25], raw[0x25], raw[0x38:0x44])

    def test_color_x100vi_films_take_the_x100vi_detail_stage(self):
        for film in range(ETERNA, NEUTRAL):
            for iso_class in range(10):
                with self.subTest(film=film, iso_class=iso_class):
                    self.assertEqual(self.detail(film, iso_class),
                                     (COLOR_KERNELS[iso_class >= 7], bytes([127, 164, 128, 0, 0, 127, 0, 127]),
                                      COLOR_GAIN[iso_class],
                                      bytes([31, 5, 4, 4, 3, 2, 0, 0, 0, 0, 64, COLOR_UPPER[iso_class]])))

    def test_color_detail_gain_follows_the_x100vi_sharpness_factor(self):
        self.assertEqual([self.detail(ETERNA, 0, option)[2] for option in range(5)], [62, 51, 41, 31, 21])
        self.assertEqual(self.detail(ETERNA, 0, 5), STOCK_DETAIL)

    def test_acros_and_other_films_keep_the_kernel_curve_and_gain(self):
        for film in (ACROS, PROVIA, NEUTRAL):
            self.assertEqual(self.detail(film, 0)[:3], STOCK_DETAIL[:3])

    def test_every_acros_film_takes_the_x100vi_words_at_every_iso_class(self):
        for film in range(ACROS, ACROS + 4):
            for iso_class, pair in enumerate(THRESHOLDS):
                with self.subTest(film=film, iso_class=iso_class):
                    demosaic = b''.join(v.to_bytes(2, 'little') for v in (10, *pair)) + bytes([31]*3)
                    rings = [31, 4, 4] + [0]*7 if iso_class < 4 else [31, 8, 8, 4, 4, 4, 2, 2, 2, 2]
                    self.assertEqual(self.words(film, iso_class),
                                     (PROFILE_5 if iso_class < 8 else PROFILE_4, demosaic, bytes(rings + [64, 32])))

    def luma(self, film, iso_class):
        raw = self.run_hook('film_still_luma_filter', film, iso_class, 38)
        return raw[4], [int.from_bytes(raw[8 + 2*i:10 + 2*i], 'little', signed=True) for i in range(15)]

    def test_color_x100vi_films_run_no_luma_filter_through_iso_400(self):
        for film in range(ETERNA, NEUTRAL):
            for iso_class in range(10):
                with self.subTest(film=film, iso_class=iso_class):
                    expected = ((0, [0x3ff] + [0]*14) if iso_class < 3 else
                                (1, PROFILE_5 if iso_class < 8 else PROFILE_4))
                    self.assertEqual(self.luma(film, iso_class), expected)
                    self.assertEqual(self.words(film, iso_class)[1], STOCK_DEMOSAIC)

    def test_acros_keeps_the_filter_enabled(self):
        self.assertEqual(self.luma(ACROS, 0)[0], 1)

    def test_other_films_and_iso_classes_keep_the_body_words(self):
        stock = (STOCK_KERNEL, STOCK_DEMOSAIC, STOCK_RINGS)
        for film in (PROVIA, NEUTRAL, ACROS + 4, 200):
            for iso_class in (0, 4, 9):
                with self.subTest(film=film, iso_class=iso_class):
                    self.assertEqual(self.words(film, iso_class), stock)
        self.assertEqual(self.words(ACROS, 10), stock)
        self.assertEqual(self.words(ETERNA, 10), stock)

    def test_built_in_films_off_keep_the_body_words(self):
        enabled = ctypes.c_uint.in_dll(self.native, 'looks_enabled')
        enabled.value = 0
        try:
            self.assertEqual(self.words(ACROS, 0), (STOCK_KERNEL, STOCK_DEMOSAIC, STOCK_RINGS))
        finally:
            enabled.value = 1


if __name__ == '__main__':
    unittest.main()
