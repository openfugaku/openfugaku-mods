"""The sidecar bytes: compiled from xmp.c on the host, checked against the
round-4 packet Lightroom accepted and the per-aspect edges of
the X70 RAF crop research notes."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

MOD = Path(__file__).resolve().parents[1]

# review-raf-crop-test-round4/05-xpan-sidecar-DSCF0453.xmp, byte for byte.
ROUND4_XPAN = (
    '<?xpacket begin="﻿" id="W5M0MpCehiHzreSzNTczkc9d"?>\n'
    '<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">'
    '<rdf:Description rdf:about="" xmlns:crs="http://ns.adobe.com/camera-raw-settings/1.0/" '
    'crs:Version="16.0" crs:ProcessVersion="15.4" crs:HasSettings="True" crs:CropTop="0.223039" '
    'crs:CropLeft="0.000000" crs:CropBottom="0.776961" crs:CropRight="1.000000" crs:CropAngle="0" '
    'crs:CropConstrainToWarp="0" crs:HasCrop="True" crs:AlreadyApplied="False"/></rdf:RDF></x:xmpmeta>\n'
    '<?xpacket end="w"?>\n').encode()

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

# (left, top, right, bottom) in 4896 x 3264 -> (top, left, bottom, right) text.
CASES = {
    '47:20': ((0, 590, 4896, 2674), ('0.180760', '0.000000', '0.819240', '1.000000')),
    '65:24': ((0, 728, 4896, 2536), ('0.223039', '0.000000', '0.776961', '1.000000')),
    '17:6': ((0, 768, 4896, 2496), ('0.235294', '0.000000', '0.764706', '1.000000')),
    '16:9': ((0, 255 & ~1, 4896, 254 + 2754), ('0.077819', '0.000000', '0.921569', '1.000000')),
    '1:1': ((816, 0, 4080, 3264), ('0.000000', '0.166667', '1.000000', '0.833333')),
    '4:3': ((272, 0, 4624, 3264), ('0.000000', '0.055556', '1.000000', '0.944444')),
    '5:4': ((408, 0, 4488, 3264), ('0.000000', '0.083333', '1.000000', '0.916667')),
    '7:6': ((544, 0, 4352, 3264), ('0.000000', '0.111111', '1.000000', '0.888889')),
}


def attribute(text, name):
    start = text.index(f'crs:{name}="') + len(name) + 6
    return text[start:text.index('"', start)]


@unittest.skipUnless(shutil.which('cc'), 'host C compiler')
class Xmp(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.TemporaryDirectory()
        out = Path(cls.dir.name)
        (out / 'driver.c').write_text(DRIVER)
        cls.exe = out / 'driver'
        subprocess.run(['cc', '-std=c99', '-Wall', '-Werror', '-I', str(MOD), '-I', str(MOD.parent / 'lib/capture-crop/include'), str(out / 'driver.c'),
                        str(MOD / 'xmp.c'), '-o', str(cls.exe)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.dir.cleanup()

    def run_cases(self, rows):
        text = ''.join(' '.join(map(str, row)) + '\n' for row in rows)
        output = subprocess.run([str(self.exe)], input=text.encode(), capture_output=True, check=True).stdout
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

    def test_round4_bytes(self):
        xpan, five_four = self.run_cases([(0, 728, 4896, 2536, 4896, 3264), (408, 0, 4488, 3264, 4896, 3264)])
        self.assertEqual(xpan, ROUND4_XPAN)
        self.assertEqual(len(xpan), 544)
        self.assertEqual(five_four, ROUND4_XPAN.replace(b'0.223039', b'0.000000', 1)
                         .replace(b'CropLeft="0.000000"', b'CropLeft="0.083333"')
                         .replace(b'0.776961', b'1.000000').replace(b'CropRight="1.000000"', b'CropRight="0.916667"'))

    def test_every_aspect(self):
        rows = [(*edges, 4896, 3264) for edges, _ in CASES.values()]
        for (name, (_, expected)), packet in zip(CASES.items(), self.run_cases(rows)):
            with self.subTest(aspect=name):
                self.assertEqual(len(packet), 544)
                text = packet.decode()
                self.assertEqual(tuple(attribute(text, n) for n in ('CropTop', 'CropLeft', 'CropBottom', 'CropRight')),
                                 expected)
                self.assertEqual(attribute(text, 'HasCrop'), 'True')
                self.assertEqual(attribute(text, 'CropAngle'), '0')

    def test_rounding_and_bounds(self):
        # 35mm window (3920 x 2612) inside 4896 x 3264, then 65:24 inside it.
        packet, bad, zero = self.run_cases([(488, 602 + 2, 4408, 602 + 2 + 1448, 4896, 3264),
                                            (0, 0, 4897, 3264, 4896, 3264), (0, 0, 0, 0, 0, 3264)])
        self.assertEqual(attribute(packet.decode(), 'CropLeft'), '0.099673')
        self.assertIsNone(bad)
        self.assertIsNone(zero)


if __name__ == '__main__':
    unittest.main()
