"""Host checks for the shared overlay bitmap font."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[5]
LIB = Path(__file__).resolve().parents[1]

from tools.ctest.ninja import HostBuilder, HostLink, HostObject


FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Werror", "-fPIC")


class BitmapFontTests(unittest.TestCase):
    def test_digits_letters_punctuation_and_blank(self):
        with tempfile.TemporaryDirectory(prefix="bitmap-font-", dir=LIB) as temporary:
            directory = Path(temporary)
            source = directory / "check.c"
            source.write_text(r'''
#include <assert.h>
#include "fm_bitmap_font.h"

static int same(const unsigned char *a, const unsigned char *b)
{
    unsigned int row;
    for (row = 0; row < FM_BITMAP_FONT_ROWS; ++row)
        if (a[row] != b[row]) return 0;
    return 1;
}

int main(void)
{
    unsigned int row, lit = 0;
    assert(!same(FM_bitmapFontRows('0'), FM_bitmapFontRows('O')));
    assert(same(FM_bitmapFontRows(' '), FM_bitmapFontRows('?')));
    assert(!same(FM_bitmapFontRows('-'), FM_bitmapFontRows('%')));
    for (row = 0; row < FM_BITMAP_FONT_ROWS; ++row)
        lit += FM_bitmapFontRows('A')[row] != 0;
    assert(lit);
    return 0;
}
''')
            objects = (
                HostObject(source.relative_to(ROOT), FLAGS,
                           ((LIB / "include").relative_to(ROOT),), optional_warnings=False),
                HostObject((LIB / "bitmap_font.c").relative_to(ROOT), FLAGS,
                           ((LIB / "include").relative_to(ROOT),), optional_warnings=False),
            )
            executable = HostBuilder(ROOT, cc="cc").build_check(
                HostLink("bitmap-font", objects))
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
