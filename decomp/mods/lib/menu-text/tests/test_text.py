"""Native text API/ABI tests with declared font/ASCII boundaries.

Stock byte encoding and palette setters execute. Synthetic varying font
advances prove alignment/width use returned metrics, not character counting.
The sibling dialog RustBoard scenario executes the real font/raster path.
"""
import struct
import unittest
from pathlib import Path

import pytest

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.menu_dialog.tests import test_dialog
from decomp.tools.mod_ninja import Request


BUILD = Request((str(LIB.parent/'menu-dialog/tests/dialog-probe'), str(LIB/'tests/text-probe')), mode='runtime')


@pytest.mark.ninja_build(BUILD)
class TextTests(unittest.TestCase):
    BUILD_SOURCES = BUILD.specs
    BUILD_NAME = 'text'

    @classmethod
    def setUpClass(cls): test_dialog.DialogTests.setUpClass.__func__(cls)
    call = test_dialog.DialogTests.call
    text = test_dialog.DialogTests.text

    def setUp(self):
        test_dialog.DialogTests.setUp(self)
        self.h.write(self.locals['ov48b_font_engine']+4,struct.pack('<I',1))
        self.painted = []
        self.measured = []
        self.widths = {ord('I'):7,ord('i'):6,ord('1'):9,ord('?'):11}
        def metrics(ctx):
            values = struct.unpack('<33H',ctx.read(ctx.arg(0),66))
            chars = [c-0xe100 for c in values[:values.index(0)]]
            self.assertTrue(all(32 <= c <= 126 for c in chars))
            self.measured.append(chars)
            width = sum(self.widths.get(c,20) for c in chars)
            ctx.write(ctx.arg(1),struct.pack('<3I',width,36,0))
            return 1
        def paint(ctx):
            text = ctx.read(ctx.arg(0),33).split(b'\0',1)[0]
            x,y = struct.unpack('<2H',ctx.read(0x184b670,4))
            origin_x,origin_y=struct.unpack('<2h',ctx.read(0x1849538+12,4))
            self.assertEqual((origin_x,origin_y),(0,0), 'Absolute text must not inherit a pane origin')
            self.painted.append((x,y,text,ctx.read(0x184b684,8)))
            ctx.write(0x184b670,struct.pack('<H',x+sum(self.widths.get(c,20) for c in text)))
            return 0
        self.h.stub(0x1b3ddf0,metrics,label='declared varying font metrics; real fonts in RustBoard')
        self.h.stub(0x1b3ded4,1,label='declared canonical font configuration boundary; real font in RustBoard')
        self.h.stub(0x19c9620,paint,label='declared ASCII queue boundary; real raster in RustBoard')

    def test_real_encoder_and_returned_metrics(self):
        self.assertEqual(self.call('x70_text_width',self.text(b'Ii1 abc012')),151)
        self.assertEqual(self.measured[-1],[ord(c) for c in 'Ii1 abc012'])

    def test_long_width_chunks_and_draw_limit(self):
        self.assertEqual(self.call('x70_text_width',self.text(b'A'*65)),1300)
        self.assertEqual([len(x) for x in self.measured],[32,32,1])
        self.assertEqual(self.call('x70_text_draw',0,0,self.text(b'A'*33),0,7,255,0),0xffffffff)
        self.assertEqual(self.painted,[])

    def test_alignment_uses_advance(self):
        for align, x in ((0,400),(1,365),(2,383)):
            self.assertEqual(self.call('x70_text_draw',400,120,self.text(b'Ui1'),0,7,255,align),35)
            self.assertEqual(self.painted[-1][:3],(x,120,b'Ui1'))

    def test_replacement_empty_and_invalid_arguments(self):
        self.assertEqual(self.call('x70_text_width',self.text(b'A\n\x80B')),62)
        self.assertEqual(self.call('x70_text_draw',80,72,self.text(b'A\n\x80B'),0,7,255,0),62)
        self.assertEqual(self.painted[-1][2],b'A??B')
        self.assertEqual(self.call('x70_text_width',self.text(b'')),0)
        self.assertEqual(self.call('x70_text_width',0),0xffffffff)
        for fg,bg,alpha,align in ((110,0,0,0),(0,110,0,0),(0,0,256,0),(0,0,0,3)):
            self.assertEqual(self.call('x70_text_draw',80,72,self.text(b'A'),fg,bg,alpha,align),0xffffffff)

    def test_palette_font_and_halfwords_restored(self):
        palette = bytes(range(72)); halfwords = bytes(range(16))
        self.h.write(0x184b670,palette); self.h.write(0x1849538,halfwords)
        self.h.write(0x184b664,struct.pack('<I',15))
        self.call('x70_text_draw',80,72,self.text(b'NAME'),108,0,0,0)
        self.assertEqual(self.painted[-1][3][:4],bytes((255,148,148,148)))
        self.assertEqual(self.h.read(0x184b670,72),palette)
        self.assertEqual(self.h.read(0x1849538,16),halfwords)
        self.assertEqual(self.h.read(0x184b664,4),struct.pack('<I',15))

    def test_template_coordinates_ignore_and_restore_slide_origin(self):
        self.h.write(0x1849538+12,struct.pack('<2h',420,-24))
        self.call('x70_text_draw_current',80,24,self.text(b'CARD TITLE'))
        self.assertEqual(self.painted[-1][:3],(80,24,b'CARD TITLE'))
        self.assertEqual(self.h.read(0x1849538+12,4),struct.pack('<2h',420,-24))


if __name__ == '__main__': unittest.main()
