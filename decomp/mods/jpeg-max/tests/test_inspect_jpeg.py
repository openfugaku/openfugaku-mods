"""Check X70 RAF extraction and JPEG quantization inspection."""
import importlib.util
from pathlib import Path
import struct
import tempfile
from types import SimpleNamespace
import unittest
from PIL import Image

DIRECTORY=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('jpeg_max_inspector',DIRECTORY/'inspect_jpeg.py')
inspector=importlib.util.module_from_spec(spec)
spec.loader.exec_module(inspector)


class InspectorTests(unittest.TestCase):
    def test_decodes_and_checks_both_tables(self):
        (DIRECTORY/'out').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=DIRECTORY/'out') as output:
            path=Path(output)/'fixture.jpg'
            image=Image.new('RGB',(32,16),(27,80,160))
            image.save(path,qtables=[[1]*64,[1]*64],subsampling=1)
            result=inspector.inspect(path)
            self.assertTrue(result['all_ones'])
            self.assertEqual((result['width'],result['height'],result['sampling']),(32,16,1))
            image.save(path,qtables=[[1]*64,[2]*64],subsampling=1)
            self.assertFalse(inspector.inspect(path)['all_ones'])


    def test_reads_saved_makernote_identity_without_guessing_from_tables(self):
        (DIRECTORY/'out').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=DIRECTORY/'out') as output:
            path=Path(output)/'identity.jpg'
            for name in (b'ULTRA  \0', b'FINE   \0'):
                maker=(b'FUJIFILM'+struct.pack('<I',12)+struct.pack('<H',1)
                    +struct.pack('<HHII',0x1000,2,8,30)+bytes(4)+name)
                exif=Image.Exif();exif[0x8769]={0x927c:maker}
                Image.new('RGB',(32,16)).save(path,exif=exif,
                    qtables=[[2]*64,[2]*64],subsampling=1)
                result=inspector.inspect(path)
                self.assertEqual(result['quality'],name.rstrip(b'\0 ').decode('ascii'))
                self.assertFalse(result['all_ones'])

    def test_embedded_preview_checks_header_bounds_and_jpeg_markers(self):
        raw=bytearray(0x90)
        raw[:16]=b'FUJIFILMCCD-RAW '
        struct.pack_into('>II',raw,0x54,0x80,4)
        raw[0x80:0x84]=b'\xff\xd8\xff\xd9'
        self.assertEqual(inspector.embedded_preview(raw),b'\xff\xd8\xff\xd9')

        struct.pack_into('>II',raw,0x54,0x8f,4)
        with self.assertRaisesRegex(ValueError,'bounds'):
            inspector.embedded_preview(raw)

        struct.pack_into('>II',raw,0x54,0x80,4)
        raw[0x80:0x84]=b'not!'
        with self.assertRaisesRegex(ValueError,'complete JPEG'):
            inspector.embedded_preview(raw)

    def test_quantization_tables_keep_full_values_and_detect_ultra_tables(self):
        image=SimpleNamespace(quantization={0:[1]*64,1:[1]*64})
        tables=inspector.quantization_tables(image)
        self.assertEqual(tables,{0:(1,)*64,1:(1,)*64})
        self.assertTrue(inspector.is_all_ones(tables))
        self.assertFalse(inspector.is_all_ones({0:(1,)*64,1:(2,)*64}))
