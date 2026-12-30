"""Category accents may differ; glyph coverage and palette roles may not."""
from io import BytesIO
from pathlib import Path
import sys,tempfile,unittest
from PIL import Image,ImageDraw

HERE=Path(__file__).resolve().parent
from decomp.mods.lib.menu.tests.conformance.render_compare import dialog_category_palette,pixel_compare,scope_signature


def png(image):
    stream=BytesIO();image.save(stream,format='PNG');return stream.getvalue()


class DialogOracleTests(unittest.TestCase):
    def frames(self):
        neutral=(44,44,44);blue=(10,132,255);red=(255,69,58)
        a=Image.new('RGB',(720,480),neutral);b=a.copy();parent=a.copy()
        ImageDraw.Draw(a).rectangle((158,288,607,335),fill=blue)
        ImageDraw.Draw(b).rectangle((158,288,607,335),fill=red)
        parent.putpixel((104,120),red)
        for x in range(256):
            for image,bg in ((a,blue),(b,red)):
                color=tuple((44*(255-x)+c*x+127)//255 for c in bg)
                image.putpixel((200+x,300),color)
        for image in (a,b):ImageDraw.Draw(image).rectangle((370,310,410,325),fill=(255,255,255))
        return a,b,parent

    def test_distinct_stock_category_accents_keep_exact_8bit_blend_and_glyph_coverage(self):
        a,b,parent=self.frames();left,right,details=dialog_category_palette(png(a),png(b),png(parent))
        self.assertTrue(details['passed'])
        with tempfile.TemporaryDirectory() as temporary:
            self.assertTrue(pixel_compare(left,right,Path(temporary))['passed'])

    def test_wrong_hue_cannot_pass_even_when_its_primary_intensity_matches(self):
        a,b,parent=self.frames();b.putpixel((160,290),(0,255,0))
        left,right,details=dialog_category_palette(png(a),png(b),png(parent))
        self.assertFalse(details['passed'])

    def test_exact_shared_charcoal_surface_remains_rgb_instead_of_becoming_accent(self):
        a,b,parent=self.frames();surface=(28,28,30)
        parent.putpixel((300,380),surface)
        for image in (a,b):image.putpixel((160,290),surface)
        left,right,details=dialog_category_palette(png(a),png(b),png(parent))
        self.assertTrue(details['passed'])
        self.assertEqual(details['shared_surface_pixels'],1)
        for raw in (left,right):
            self.assertEqual(Image.open(BytesIO(raw)).getpixel((160,290)),surface)

    def test_surface_requires_independent_stock_color_and_exact_matching_coverage(self):
        surface=(28,28,30)
        for stock_color,mod_color,control_color in ((surface,(28,28,31),surface),
                (surface,(44,44,44),surface),(surface,surface,(28,28,31)),
                ((0,255,0),(0,255,0),(0,255,0))):
            a,b,parent=self.frames();parent.putpixel((300,380),control_color)
            a.putpixel((160,290),stock_color);b.putpixel((160,290),mod_color)
            left,right,details=dialog_category_palette(png(a),png(b),png(parent))
            self.assertFalse(details['passed'],(stock_color,mod_color,control_color))

    def test_missing_neutral_glyph_pixel_is_not_masked_by_palette_normalization(self):
        a,b,parent=self.frames();b.putpixel((380,315),(44,44,44))
        left,right,details=dialog_category_palette(png(a),png(b),png(parent))
        self.assertTrue(details['passed'])
        with tempfile.TemporaryDirectory() as temporary:
            self.assertFalse(pixel_compare(left,right,Path(temporary))['passed'])

    def test_scope_witness_ignores_instruction_time_and_pc_alias_but_not_depth(self):
        entry=dict(pc='0x19f4fa4',resource='0x91c',menu_theme_depth=0,menu_theme_scope_seen=1,menu_theme_tree_depth=0)
        a=scope_signature({'theme_dialog_draws':[entry]})
        self.assertEqual(a,scope_signature({'theme_dialog_draws':[dict(entry,pc='0x419f4fa4',instructions=123)]}))
        self.assertNotEqual(a,scope_signature({'theme_dialog_draws':[dict(entry,menu_theme_depth=1)]}))


if __name__=='__main__':unittest.main()
