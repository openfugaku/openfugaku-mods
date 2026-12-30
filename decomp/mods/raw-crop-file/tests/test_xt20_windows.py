"""The X-T20 sidecar packet: the same 544-byte XMP as the X70, with the
aspect-ratio mod's own aspect windows in the 6000 x 4000 carrier.

The windows are the ones the emulator wrote on the 41-mod X-T20 card
(`work/opencode/xt20-raw-crop-01/shots/case-*/`, JPEG sizes beside them on the
same card): 16:9 6000 x 3376 at top 312, 1:1 4000 x 4000 at left 1000 and
6000 x 2216 at top 892 for 65:24, 5008 x 4000 at left 496 for 5:4. Each was
checked against the JPEG the camera saved with it.
"""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

MOD = Path(__file__).resolve().parents[1]
DRIVER = r'''
#include <stdio.h>
#include "raw_crop_xmp.h"
int main(void)
{
    unsigned int a[6]; char out[1024]; int n;
    while (scanf("%u %u %u %u %u %u", a, a + 1, a + 2, a + 3, a + 4, a + 5) == 6) {
        struct FM_crop_rectangle r = { a[0], a[1], a[2], a[3], a[4], a[5] };
        n = raw_crop_xmp(out, &r);
        printf("%d\n", n);
        if (n > 0) { fwrite(out, 1, n, stdout); printf("\n"); }
    }
    return 0;
}
'''
WIDTH, HEIGHT = 6000, 4000
# aspect: (left, top, right, bottom) and the six attributes the card carried.
CASES = {
    '16:9': ((0, 312, 6000, 3688), ('0.078000', '0.000000', '0.922000', '1.000000')),
    '1:1': ((1000, 0, 5000, 4000), ('0.000000', '0.166667', '1.000000', '0.833333')),
    '65:24': ((0, 892, 6000, 3108), ('0.223000', '0.000000', '0.777000', '1.000000')),
    '5:4': ((496, 0, 5504, 4000), ('0.000000', '0.082667', '1.000000', '0.917333')),
}


def attribute(text, name):
    start = text.index(f'crs:{name}="') + len(name) + 6
    return text[start:text.index('"', start)]


@unittest.skipUnless(shutil.which('cc'), 'host C compiler')
class Xt20Xmp(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.TemporaryDirectory()
        out = Path(cls.dir.name)
        (out / 'driver.c').write_text(DRIVER)
        cls.exe = out / 'driver'
        subprocess.run(['cc', '-std=c99', '-Wall', '-Werror', '-I', str(MOD),
                        '-I', str(MOD.parent / 'lib/capture-crop/include'), str(out / 'driver.c'),
                        str(MOD / 'xmp.c'), '-o', str(cls.exe)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.dir.cleanup()

    def run_cases(self, rows):
        text = ''.join(' '.join(map(str, row)) + '\n' for row in rows)
        output = subprocess.run([str(self.exe)], input=text.encode(), capture_output=True,
                                check=True).stdout
        results = []
        while output:
            line, output = output.split(b'\n', 1)
            n = int(line)
            if n > 0:
                results.append(output[:n])
                output = output[n + 1:]
            else:
                results.append(None)
        return results

    def test_every_xt20_aspect(self):
        rows = [(*edges, WIDTH, HEIGHT) for edges, _ in CASES.values()]
        for (name, (_, expected)), packet in zip(CASES.items(), self.run_cases(rows)):
            with self.subTest(aspect=name):
                self.assertEqual(len(packet), 544)
                text = packet.decode()
                self.assertEqual(tuple(attribute(text, n) for n in
                                       ('CropTop', 'CropLeft', 'CropBottom', 'CropRight')),
                                 expected)
                self.assertEqual(attribute(text, 'HasCrop'), 'True')
                self.assertEqual(attribute(text, 'CropAngle'), '0')

    def test_an_edge_outside_the_frame_writes_nothing(self):
        # 3:2 writes no sidecar because the mod queues no entry (raw_crop_geometry);
        # an edge outside the frame is refused by the encoder itself.
        bad, zero = self.run_cases([(0, 0, 6001, 4000, WIDTH, HEIGHT),
                                    (0, 0, 0, 0, 0, HEIGHT)])
        self.assertIsNone(bad)
        self.assertIsNone(zero)


if __name__ == '__main__':
    unittest.main()
