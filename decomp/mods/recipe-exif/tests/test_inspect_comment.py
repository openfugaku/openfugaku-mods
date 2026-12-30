"""The comment reader on synthetic EXIF blocks, including malformed ones."""
from io import BytesIO
from pathlib import Path
import importlib.util
import struct
import unittest

from PIL import Image

MOD = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('recipe_exif_inspect_comment', MOD/'inspect_comment.py')
inspect = importlib.util.module_from_spec(spec)
spec.loader.exec_module(inspect)


def thumbnail():
    out = BytesIO()
    Image.new('RGB', (16, 12), (10, 120, 200)).save(out, 'JPEG')
    return out.getvalue()


def jpeg(comment=None, *, order='<', thumbnail_length=None):
    """A minimal camera-shaped file: IFD0 -> Exif IFD (-> UserComment) and IFD1 with a thumbnail."""
    picture = thumbnail()
    ifd0_at, entries = 8, 1
    exif_at = ifd0_at + 2 + 12 * entries + 4
    exif_count = 1 if comment is not None else 0
    value_at = exif_at + 2 + 12 * exif_count + 4
    value = b'' if comment is None else inspect.PREFIX + comment.encode('ascii')
    ifd1_at = value_at + len(value) + (len(value) & 1)
    picture_at = ifd1_at + 2 + 12 * 2 + 4
    pack = lambda fmt, *args: struct.pack(order + fmt, *args)
    tiff = (b'II' if order == '<' else b'MM') + pack('HI', 42, ifd0_at)
    tiff += pack('H', entries) + pack('HHII', 0x8769, 4, 1, exif_at) + pack('I', ifd1_at)
    tiff += pack('H', exif_count)
    if comment is not None:
        tiff += pack('HHII', 0x9286, 7, len(value), value_at)
    tiff += pack('I', 0) + value + b'\0' * (len(value) & 1)
    tiff += pack('H', 2) + pack('HHII', 0x201, 4, 1, picture_at)
    tiff += pack('HHII', 0x202, 4, 1, len(picture) if thumbnail_length is None else thumbnail_length) + pack('I', 0)
    tiff += picture
    body = b'Exif\0\0' + tiff
    return b'\xff\xd8\xff\xe1' + struct.pack('>H', len(body) + 2) + body + b'\xff\xd9'


class InspectComment(unittest.TestCase):
    def test_reads_the_comment_in_either_byte_order(self):
        for order in '<>':
            self.assertEqual(inspect.recipe_comment(jpeg('FujiMod Recipe: Custom | Provia', order=order)),
                             'FujiMod Recipe: Custom | Provia')

    def test_a_file_without_a_comment_has_none(self):
        self.assertIsNone(inspect.recipe_comment(jpeg(None)))

    def test_a_thumbnail_past_the_segment_is_rejected(self):
        with self.assertRaises(inspect.ExifError):
            inspect.recipe_comment(jpeg('x', thumbnail_length=1 << 20))

    def test_a_truncated_segment_is_rejected(self):
        data = jpeg('FujiMod Recipe: Custom')
        with self.assertRaises(inspect.ExifError):
            inspect.recipe_comment(data[:40])

    def test_a_fixed_size_row_reads_without_its_padding(self):
        self.assertEqual(inspect.recipe_comment(jpeg('FujiMod Recipe: Custom | Provia' + '\0' * 216)),
                         'FujiMod Recipe: Custom | Provia')

    def test_a_blank_stock_row_is_no_comment(self):
        blank = jpeg(' ' * 248).replace(inspect.PREFIX, bytes(8))     # undefined code, spaces: an XP4 stock row
        self.assertIsNone(inspect.recipe_comment(blank))
        with self.assertRaises(inspect.ExifError):      # undefined code with text is still not a recipe comment
            inspect.recipe_comment(jpeg('FujiMod Recipe: Custom').replace(inspect.PREFIX, bytes(8)))

    def test_other_text_encodings_are_rejected(self):
        data = jpeg('abc').replace(inspect.PREFIX, b'UNICODE\0')
        with self.assertRaises(inspect.ExifError):
            inspect.recipe_comment(data)


if __name__ == '__main__':
    unittest.main()
