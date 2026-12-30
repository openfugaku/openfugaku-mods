"""Native image-size additions and framing display controls on ARM; no camera."""
from pathlib import Path
import importlib.util
import json
import struct
import unittest
import pytest
from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from decomp.mods.aspect_ratio.tests.aspect_ratios import PRESETS, NATIVE, ratio

generator_spec=importlib.util.spec_from_file_location('aspect_ratio_generate',DIRECTORY.parent/'lib/menu-stock-choices/image-size-xt3/generate.py')
aspect_generate=importlib.util.module_from_spec(generator_spec)
generator_spec.loader.exec_module(aspect_generate)
SIZE_ARTWORK_FIRST=aspect_generate.artwork_allocation('x70-110')[0][1]

SPECS=('aspect-ratio','surround-view','desqueeze','desqueeze-jpeg','framing-guideline')


class ShapeAspectCases:
    def fixtures(self):
        build = self.build
        # Q/Fn registration validates every choice; the current runtime
        # image needs about 5.17 million instructions for that initializer.
        f = NativeFixture(build, extra_sections=('overlay4a', 'overlay4b'),
                          max_instructions=6_000_000, stages=('overlays',),
                          menu_posts='drain',
                          initializers=(('lib-menu-shooting', 'x70_menu_shooting_init'),))
        f.symbols = modtest.mod.build.read_symbols('app')
        with (build / 'mods.elf').open('rb') as stream:
            f.symbols.update({s.name: s['st_value'] for s in
                              ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})
        f.h.stub(0x10dfea4, 0, label='Asynchronous UI redraw queue boundary')
        self.assertIn('x70_qfn_native_bind', f.symbols)
        self.assertEqual(f.get(f.symbols['x70_qfn_actions_status']),0)
        self.assertEqual(f.get(f.symbols['x70_menu_status']), 0)
        yield f

    ORDER = PRESETS

    def select_aspect(self, f, aspect):
        """Choose an aspect through the real menu apply, as a user does."""
        if not getattr(f, 'aspect_services_stubbed', False):
            for name in ('ui_save_aspect_input_code','ui_reconcile_record_setting_availability',
                         'ui_reset_and_save_electronic_zoom_position'):
                f.h.stub(f.symbols[name],0,label='Isolated profile/availability service boundary')
            f.aspect_services_stubbed = True
        f.put(f.symbols['ui_input_settings'],1)  # still record mode allowing added aspects
        setting=f.call(f.symbols['x70_menu_item_setting'],(f.symbols['shape_aspect_item'],))
        f.call(f.symbols['x70_mod_setting_apply'],(setting,self.ORDER.index(aspect)))
        self.assertEqual(f.get(f.symbols['shape_aspect_ratio']), aspect)
        self.assertEqual(f.call(f.symbols['shape_aspect_ratio_current']), aspect)

    def set_native_size(self, f, size, aspect):
        f.put(f.symbols['ui_input_settings'] + 0x58, size)
        f.put(f.symbols['ui_input_settings'] + 0x68, aspect)

    def test_native_size_current_and_saved_aspect_round_trip(self):
        # Only stock aspect codes ever reach the native setting.
        for f in self.fixtures():
            for aspect in range(0,4):
                self.assertEqual(f.call(f.symbols['uicom_map_setting_code'], (399,aspect,3,1)),aspect)
            for aspect in (1,2,3):
                for size in range(3):
                    self.set_native_size(f,size,aspect)
                    self.assertEqual(f.call(f.symbols['ui_setting_current_value'], (0x18b,)),1+4*size)

    def test_size_only_trees_preserve_metadata_and_use_size_badges(self):
        for f in self.fixtures():
            artwork_root = f.build.parents[2] / 'generated'
            artwork = next(artwork_root.glob('*/gen/image-size-artwork.json'))
            native_badges = tuple(int(entry['native_resource'], 16)
                                  for entry in json.loads(artwork.read_text()))
            for root,sc,sr in ((0xa832d0,0xa9e670,0xa91338),(0xa8fce8,0xa9e670,0xa91338),(0xa9444c,0xa82dd8,0xaa1760)):
                self.assertEqual(f.get(root+8),0x18b)
                children,records=f.get(root+24),f.get(root+28)
                self.assertEqual([f.get(children+i*8) for i in range(4)],[1,5,9,0x7ffffffe])
                for i in range(3):
                    self.assertEqual(f.h.read(children+i*8,8),f.h.read(sc+i*24,8))
                    if root == 0xa9444c:
                        self.assertEqual(f.h.read(records+i*32+8,24),f.h.read(sr+i*96+8,24))
                    else:
                        self.assertEqual(f.h.read(records+i*32+8,12),f.h.read(sr+i*96+8,12))
                        self.assertEqual(f.get(records+i*32+20),native_badges[i])
                        self.assertEqual(f.h.read(records+i*32+24,8),f.h.read(sr+i*96+24,8))
                    label=f.get(records+i*32)
                    self.assertEqual(f.get(label+28),(0x30e,0x316,0x31e)[i])
                    self.assertEqual(f.h.read(f.get(label+32),1),b'\0')

    def test_size_change_keeps_every_independent_aspect(self):
        for f in self.fixtures():
            f.h.stub(f.symbols['ui_save_pixel_input_code'],0,label='Isolated profile service boundary')
            for aspect in PRESETS:
                native = NATIVE.get(aspect,1)
                self.select_aspect(f,aspect)
                self.set_native_size(f,0,native)
                for size in range(3):
                    f.call(f.symbols['ui_apply_setting'],(0x18b,1+4*size))
                    self.assertEqual(f.get(f.symbols['ui_input_settings']+0x58),size)
                    self.assertEqual(f.get(f.symbols['ui_input_settings']+0x68),native)
                    self.assertEqual(f.get(f.symbols['shape_aspect_ratio']),aspect)

    def test_aspect_popup_sets_all_ratios_and_saves_native_profile(self):
        for f in self.fixtures():
            f.put(f.symbols['ui_input_settings'],1) # supported still record mode
            saves=[]
            for name in ('ui_save_aspect_input_code','ui_reconcile_record_setting_availability',
                         'ui_reset_and_save_electronic_zoom_position'):
                f.h.stub(f.symbols[name],lambda ctx,n=name:saves.append(n) or 0,label='Observe native setting service')
            setting=f.call(f.symbols['x70_menu_item_setting'],(f.symbols['shape_aspect_item'],))
            for i,aspect in enumerate(PRESETS):
                saves.clear()
                f.call(f.symbols['x70_mod_setting_apply'],(setting,i))
                self.assertEqual(f.get(f.symbols['shape_aspect_ratio']),aspect)
                self.assertEqual(f.get(f.symbols['ui_input_settings']+0x68),NATIVE.get(aspect,1))
                self.assertEqual(f.call(f.symbols['shape_aspect_ratio_current']),aspect)
                self.assertIn('ui_save_aspect_input_code',saves)
            # A native change made elsewhere (e.g. a recalled custom setting) wins.
            f.put(f.symbols['ui_input_settings']+0x68,2)
            self.assertEqual(f.call(f.symbols['shape_aspect_ratio_current']),ratio(16,9))

    def test_all_dimensions_fit_sensor_with_aligned_outputs(self):
        ratios={ratio(*value):value for value in ((4,3),(65,24),(17,6),(47,20),(7,6),(5,4))}
        for f in self.fixtures():
            out=f.h.alloc(8)
            for size,(sw,sh) in enumerate(((4896,3264),(3456,2304),(2496,1664))):
                for aspect,(rw,rh) in ratios.items():
                    self.assertEqual(f.call(f.symbols['image_size_dimensions'],(size,aspect,out,out+4)),1)
                    width,height=f.get(out),f.get(out+4)
                    self.assertTrue(0<width<=sw and 0<height<=sh)
                    self.assertEqual(width%16,0);self.assertEqual(height%8,0)
                    self.assertLessEqual(abs(width*rh-height*rw),16*max(rw,rh))
                    # The JPEG quality lookup takes the containing stock 3:2 profile.
                    quality=f.call(f.symbols['metadata_find_quality_profile_index'],(width,height,1))
                    self.assertEqual(quality,f.call(f.symbols['metadata_find_quality_profile_index'],(sw,sh,1)))
                    self.assertNotEqual(quality,0)

    def test_native_size_footer_previews_size_without_replacing_aspect(self):
        for f in self.fixtures():
            if f.manifest['mode'] == 'image':
                continue  # overlay body is mapped by runtime fixture
            ui=f.h.alloc(0x800);f.put(f.symbols['ov48_ui'],ui)
            output=f.h.alloc(0x80);f.put(output+0x44,3);f.put(f.symbols['output_state'],output)
            for name in ('overlay_fill_grid_cell_box','overlay_set_palette_components','overlay_lookup_width'):
                f.h.stub(f.symbols[name],0,label='Footer graphics service boundary')
            f.h.stub(f.symbols['overlay_round_scaled_percentage'],
                     lambda ctx:(ctx.arg(0)*ctx.arg(1)+50000)//100000,label='Decimal megapixel formatter boundary')
            f.h.stub(f.symbols['overlay_format_number_with_zero'],
                     lambda ctx:ctx.write(ctx.arg(0),f"{ctx.arg(1):0{ctx.arg(2)}d}\0".encode()),label='Decimal formatter boundary')
            rendered=[]
            f.h.stub(f.symbols['overlay_set_grid_text'],
                     lambda ctx:rendered.append(ctx.read(ctx.arg(2),32).split(b'\0',1)[0]) or 0,label='Observe native footer text')
            dims=f.h.alloc(8)
            f.put(f.symbols['ui_input_settings'],1)
            for aspect in PRESETS:
                native=NATIVE.get(aspect,1)
                f.put(ui+0x58,0);f.put(ui+0x68,native)
                self.select_aspect(f,aspect)
                for size in range(3):
                    rendered.clear()
                    f.call(f.symbols['overlay_draw_choice_resolution_footer'],(1,0x18b,1+4*size))
                    f.call(f.symbols['image_size_dimensions'],(size,aspect,dims,dims+4))
                    width,height=f.get(dims),f.get(dims+4)
                    megapixels=((width*height+50000)//100000)//10
                    self.assertEqual(b''.join(rendered),f'{width:04d}x{height:04d}({megapixels:02d}M)'.encode())

    def test_new_aspects_inherit_stock_record_restrictions(self):
        stock=NativeFixture()
        flags=modtest.mod.build.read_symbols('app')['ui_setting_value_passes_primary_flags']
        for f in self.fixtures():
            for mode in range(46):
                expected=0 if mode==0x2c else stock.call(flags,(mode,399,2))
                self.assertEqual(f.call(f.symbols['shape_aspect_added_allowed'],(mode,)),expected)
                # The stock flag policy itself is untouched.
                for key,values in ((0x18b,range(3)),(399,range(4))):
                    for value in values:
                        self.assertEqual(f.call(flags,(mode,key,value)),stock.call(flags,(mode,key,value)))

    def test_settings_round_trip_and_defaults(self):
        for f in self.fixtures():
            self.assertEqual(f.get(f.symbols['shape_surround_view']),0)
            self.assertEqual(f.get(f.symbols['shape_desqueeze_jpeg']),1)
            buffer=f.h.alloc(512)
            descriptor=bytearray(f.h.read(f.symbols['shape_settings'],240))
            struct.pack_into('<I',descriptor,16,buffer)
            file=f.h.alloc(len(descriptor),data=descriptor)
            data=b'{"aspect_ratio":{"width":65,"height":24},"surround":"semi_transparent","desqueeze":"1.6x","desqueeze_jpeg":false,"framing_guideline":"golden_ratio"}'
            f.h.write(buffer,data)
            decode,encode=struct.unpack_from('<2I',descriptor,8)
            self.assertEqual(f.call(decode,(buffer,len(data))),1)
            self.assertEqual([f.get(f.symbols[n]) for n in ('shape_aspect_ratio','shape_surround_view','shape_desqueeze','shape_desqueeze_jpeg','shape_guide')],[ratio(65,24),1,160,0,4])
            f.put(f.symbols['ui_input_settings'],1);f.put(f.symbols['ui_input_settings']+0x68,1)
            writer=f.h.alloc(36,data=struct.pack('<9I',buffer,512,0,0,1,0,0,0,0))
            self.assertEqual(f.call(encode,(writer,)),0)
            size=f.call(f.symbols['x70_json_finish'],(writer,))
            formatted=f.h.read(buffer,size)
            self.assertEqual(json.loads(formatted),json.loads(data))
            spiral_data=b'{"aspect_ratio":{"width":65,"height":24},"surround":"semi_transparent","desqueeze":"1.6x","desqueeze_jpeg":false,"framing_guideline":"golden_spiral_bottom_left"}'
            f.h.write(buffer,spiral_data)
            self.assertEqual(f.call(decode,(buffer,len(spiral_data))),1)
            self.assertEqual(f.get(f.symbols['shape_guide']),5)
            writer=f.h.alloc(36,data=struct.pack('<9I',buffer,512,0,0,1,0,0,0,0))
            self.assertEqual(f.call(encode,(writer,)),0)
            size=f.call(f.symbols['x70_json_finish'],(writer,))
            self.assertEqual(json.loads(f.h.read(buffer,size)),json.loads(spiral_data))


class TestReleaseShapeAspect(ShapeAspectCases, unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.shared('x70-release')


class TestRuntimeShapeAspect(ShapeAspectCases, unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('aspect-ratio')


if __name__ == '__main__':
    unittest.main(verbosity=2)
