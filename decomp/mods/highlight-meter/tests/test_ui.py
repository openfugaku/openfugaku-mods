#!/usr/bin/env python3
"""Photometry's production native getters, tables, persistence and rollback.

Rust DriverHarness only, no camera I/O. Receipts include every call's declared
fixtures/patches/payloads/stubs/stores. Stock comparison is unmodified code.
"""
import argparse
import importlib.util
import itertools
import json
from pathlib import Path
import struct
import unittest

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture, Firmware, DEFAULT_ELF
spec=importlib.util.spec_from_file_location('highlight_generate',DIRECTORY.parent / 'lib/exposure/exr2/added-photometry/photometry_tables.py')
gen=importlib.util.module_from_spec(spec);spec.loader.exec_module(gen)
BUILDS,RESULTS=[],[]


class Fixture(NativeFixture):
    def __init__(self,build=None):
        super().__init__(build,RESULTS,extra_sections=('overlay4a', 'overlay4b'))
        linked = {mod['name'] for mod in self.manifest['mods']} if self.manifest else set()
        self.photometry_modes = range(5 if 'raw-exposure' in linked else 4)


class UITests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.builds = BUILDS or [modtest.shared('x70-release'), modtest.runtime('highlight-meter')]
        gen.generate(DIRECTORY/'out/gen',firmware_id='x70-110')
        cls.provenance=json.loads((DIRECTORY/'out/gen/highlight-provenance.json').read_text())
        cls.name_first=cls.provenance['catalog_allocation']['text_first']
        cls.icon_first=cls.provenance['catalog_allocation']['bitmap_first']
        cls.short_name=cls.name_first+1
        cls.description=cls.name_first+2

    def fixtures(self):
        for build in self.builds:yield Fixture(build)

    def test_native_picker_all_values_all_three_nodes(self):
        fw=Firmware(DEFAULT_ELF)
        for f in self.fixtures():
            f.put(0xca6cf0,0x1d)
            f.put(0xca6cf0+0x6c,2)  # FINE+RAW makes the RAW HIGHLIGHT option available.
            expected_children = b''.join(struct.pack('<2I', value, 0)
                                         for value in (*f.photometry_modes, gen.END))
            names = [(self.name_first, gen.HIGHLIGHT_INLINE_GLYPHS, 'HIGHLIGHT'),
                     (self.short_name, gen.HIGHLIGHT_INLINE_GLYPHS, 'HIGHLIGHT')]
            descriptions = [(self.description, 'HIGHLIGHT')]
            if 4 in f.photometry_modes:
                glyph = gen.raw_highlight_icon_module().RAW_HIGHLIGHT_FDL_CODE
                names.extend((resource+3, (glyph,), 'RAW HIGHLIGHT')
                             for resource in (self.name_first, self.short_name))
                descriptions.append((self.description+3, 'RAW HIGHLIGHT'))
            for root,node,children,records in gen.MENUS:
                self.assertEqual(f.call(0xf5b01c,(0x39,node,0)),len(f.photometry_modes))
                self.assertEqual(f.h.read(f.get(node+0x18),len(expected_children)),expected_children)
                self.assertEqual(f.h.read(f.get(node+0x1c),96),fw.read(records,96))
                for value in f.photometry_modes:
                    self.assertEqual(f.call(0xf5a5fc,(root,0x280,value,f.aux)),1)
                    self.assertEqual(f.get(f.aux),value)
                    self.assertEqual(f.get(f.aux+4),f.call(0x1087430,(0x280,value)))
                    for word in range(8):
                        expected=f.get(f.get(node+0x1c)+value*32+word*4)
                        self.assertEqual(f.call(0xf5a9f0,(root,0x280,value,word)),expected)
                if 4 in f.photometry_modes:
                    self.assertNotEqual(f.get(f.aux+4),3)
                    f.put(0xca6cf0+0x6c,0)
                    self.assertEqual(f.call(0xf5a5fc,(root,0x280,4,f.aux)),1)
                    self.assertEqual((f.get(f.aux),f.get(f.aux+4)),(4,3))
                    f.put(0xca6cf0+0x6c,2)
                for resource,glyphs,name in names:
                    p=f.call(0x1b38748,(resource,0))
                    raw=struct.unpack('<28H',f.h.read(p,56))
                    expected=[*glyphs,*map(ord,name),0]
                    self.assertEqual(list(raw[:len(expected)]),expected)
                    self.assertEqual(set(raw[len(expected):]),{0})
                for resource,description in descriptions:
                    self.assertEqual(f.call(0x1b3cf38,(resource,)),1)
                    p=f.call(0x1b38748,(resource,0))
                    expected=struct.pack(f'<{len(description)+1}H',*map(ord,description),0)
                    self.assertEqual(f.h.read(p,len(expected)),expected)

    def test_native_description_matches_stock_role_six(self):
        original=gen.source_path(gen.load('x70-110')).read_bytes()
        catalog=original[0x25c+0x1740000:0x25c+0x1780000].translate(bytes(255-n for n in range(256)))
        for f in self.fixtures():
            f.h.load_ram(((0x600000,catalog),))
            f.h.data_override(0x1ca14a8,struct.pack('<I',0x6103e0),'Declared stock English catalog pointer for role-6 comparison')
            self.assertEqual(f.call(0x1b3cf38,(0xc3e,)),1)
            self.assertEqual(f.call(0x1b3cf38,(self.description,)),1)
            text=f.call(0x1b38748,(0xc3e,0))
            self.assertEqual(f.h.read(text,12),struct.pack('<6H',*map(ord,'MULTI'),0))
            for entry in (0x1b3cc68,0x1b3ccec,0x1b3cdb8,0x1b3ce38,0x1b3ceb8,0x1b3d150):
                self.assertEqual(f.call(entry,(self.description,)),f.call(entry,(0xc3e,)))
            for enabled in (0,1):
                self.assertEqual(f.call(0x1b3d274,(self.description,0,enabled)),f.call(0x1b3d274,(0xc3e,0,enabled)))
            self.assertEqual(f.call(0x1b3d150,(self.description,)),340)
            self.assertEqual(f.call(0x1b3d274,(self.description,0,1)),2)
            names={s['name'] for s in f.manifest['symbols']}
            self.assertNotIn('highlight_description_count',names)
            self.assertNotIn('highlight_description_line',names)

    def test_native_inline_name_glyph_programs(self):
        # Installed guarded program retains the stock 2048 outline advance.
        program_bytes,glyph=gen.icon_module().highlight_fdl()
        for f in self.fixtures():
            program=f.h.alloc(65536)
            self.assertEqual(f.call(0x19b49dc,(0x640000,65536,program)),program)
            self.assertEqual(gen.HIGHLIGHT_INLINE_GLYPHS,(glyph,))
            self.assertEqual(f.call(0x19b5328,(program,glyph,0)),2048)
            cursor=f.get(program+0x64);size=f.get(program+0x60)
            self.assertEqual(f.get(program+8),0x640000)
            self.assertEqual(f.h.read((0x640000+cursor)&0xffffffff,size),program_bytes)

    def test_integrated_inline_raster_matches_picker_preview(self):
        from tools.fdl import FDL, native_raster, scratch_font
        program,glyph=gen.icon_module().highlight_fdl()
        copied=scratch_font(FDL.from_firmware(),glyph,program,800)
        expected,cfg,status,calls=native_raster(glyph,(30,36),1,font_copy=copied,units=800)
        self.assertEqual((cfg,status),(0,0))
        RESULTS.extend(dict(build='scratch preview',harness=call) for call in calls)
        for build in self.builds:
            pixels,cfg,status,calls=native_raster(glyph,(30,36),1,build=build,units=800,
                                                extra_sections=('overlay4a', 'overlay4b'))
            self.assertEqual((cfg,status),(0,0))
            self.assertEqual(pixels,expected)
            RESULTS.extend(dict(build=str(build),harness=call) for call in calls)

    def test_native_inline_layout_properties_and_clip_match_multi(self):
        from tools.fdl import FDL
        font = FDL.from_firmware().loaded_data
        copied = 0x10000000  # Alternate font in fixture DRAM, outside the effect arena and scratch.
        for f in self.fixtures():
            request=f.h.alloc(0x4c)
            for width,height in ((30,36),(36,36),(60,30)):
                data=bytearray(0x4c)
                struct.pack_into('<3I',data,0,0,width,height)
                struct.pack_into('<I',data,0x3c,0x640000)
                f.h.write(request,data)
                for query in (1,2,4,5,6,10):
                    self.assertEqual(f.call(0x19bf240,(request,0xf6ff,query)),
                                     f.call(0x19bf240,(request,0xf091,query)))
                self.assertEqual(f.call(0x19bf240,(request,0xf6ff,1)),800)
                cell=f.call(0x19bf240,(request,0xf6ff,4))
                self.assertEqual(cell,(height*1000+799)//800)
                # The same property results now feed the stock glyph-cell
                # allocator/clip helper, including its palette storage strides.
                for storage in (0,1,2):
                    struct.pack_into('<3I',data,0,0,cell,cell)
                    struct.pack_into('<I',data,0x24,storage)
                    f.h.write(request,data)
                    outputs=[f.h.alloc(4) for _ in range(6)]
                    f.call(0x19b1698,(request,*outputs))
                    self.assertEqual(f.get(outputs[1]),cell)
                    self.assertEqual(f.get(outputs[2]),cell)
                    self.assertEqual(f.get(outputs[0]),(cell+7)//8 if storage==0 else cell)
            # The guard must not treat another font pointer as FONT_ICON.
            f.h.load_ram(((copied,font),))
            struct.pack_into('<3I',data,0,0,30,36)
            struct.pack_into('<I',data,0x3c,copied);f.h.write(request,data)
            self.assertEqual(f.call(0x19bf240,(request,0xf6ff,1)),1000)
            self.assertEqual(f.call(0x19bf240,(request,0xf6ff,4)),36)

    def test_conversion_availability_compatibility_and_sentinel(self):
        stock=Fixture();fw=Firmware(DEFAULT_ELF)
        modes=[fw.u32(0xab3ba4+i*4) for i in range(23)]
        original=stock.h.alloc(0x11c)
        for f in self.fixtures():
            settings=f.h.alloc(0x11c)
            f.put(0xca6cf0+0x6c,2)
            for source,target,value in itertools.product((0,1,3),(0,1,3),f.photometry_modes):
                self.assertEqual(f.call(0x8b68bc,(0x280,value,source,target)),value)
            # Format 4 is not accepted by this stock helper; metadata is tested at its actual writer.
            for mode,face in itertools.product(modes,(0,1)):
                for fixture in (stock,f):
                    fixture.put(0xca6cf0,mode);fixture.put(0xca6cf0+0x480,face)
                for value in range(3):
                    self.assertEqual(f.call(0x8b6a20,(mode,0x280,value)),stock.call(0x8b6a20,(mode,0x280,value)))
                    actual=f.call(0x1087430,(0x280,value)); expected=stock.call(0x1087430,(0x280,value))
                    if value==0 and stock.call(0x8a1ef0,(mode,0x280))==1:
                        # Adding a second available choice makes the setting editable.
                        expected=0 if mode==0x2c and face==0 else 2
                    self.assertEqual(actual,expected)
                for value in f.photometry_modes[3:]:
                    self.assertEqual(f.call(0x8b6a20,(mode,0x280,value)),stock.call(0x8b6a20,(mode,0x280,0)))
                    self.assertEqual(f.call(0x1087430,(0x280,value)),f.call(0x1087430,(0x280,0)))
                query=f.call(0x1087430,(0x280,len(f.photometry_modes)))
                old_query=stock.call(0x1087430,(0x280,3))
                self.assertEqual(query,old_query)
                stock.h.write(original,bytes(0x11c));stock.put(original+0x20,face)
                result=stock.call(0x8a26c0,(original,stock.aux,0x49))
                for value in f.photometry_modes[3:]:
                    f.h.write(settings,bytes(0x11c));f.put(settings+0x20,face);f.put(settings+0x50,value)
                    self.assertEqual(f.call(0x8a26c0,(settings,f.aux,0x49)),value if result==0 else result)
                    self.assertEqual(f.h.read(f.aux,0x100),stock.h.read(stock.aux,0x100))

    def test_storage_and_shooting_reapplication(self):
        fw=Firmware(DEFAULT_ELF)
        modes=[fw.u32(0xab3ba4+i*4) for i in range(23)]
        for f in self.fixtures():
            f.put(0xca6cf0+0x6c,2)
            for value,image,custom in itertools.product(f.photometry_modes,range(2),range(8)):
                self.assertEqual(f.call(0x8aabb4,(0x280,value,image,custom)),1)
                self.assertEqual(f.call(0x8a40dc,(0x280,image,0,custom)),value)
                self.assertEqual(f.h.read(0xc9bef0+image*0x170c+0x108,1),bytes([value]))
            for setting,offset in [(0x241,0x115),(0x259,0x12c),(0x360,0x1ba)]:
                for value in (0,1):
                    self.assertEqual(f.call(0x8aabb4,(setting,value,0,7)),1)
                    self.assertEqual(f.call(0x8a40dc,(setting,0,0,7)),value)
                    self.assertEqual(f.h.read(0xc9bef0+offset,1),bytes([value]))
            for mode,value in itertools.product(modes,f.photometry_modes[3:]):
                f.call(0x8aabb4,(0x280,value,0,7));f.put(0xca6cf0,mode)
                f.put(0xca6cf0+0x480,0);f.put(0xcbe920,1)
                f.call(0x90fc90,(mode,))
                self.assertEqual(f.get(0xca6cf0+0x2c),value)

    def test_native_adc_fn_binding(self):
        # ab9f58 maps physical key 0x27 to selector5. 104190c selects
        # setting197; 10745cc maps its raw10 to direct PHOTOMETRY menu8f.
        f=Fixture()
        self.assertEqual(f.call(0x8a1f58,(0x27,)),5)
        self.assertEqual(f.call(0x104190c,(5,)),0x197)
        f.put(0xca6cf0,0x1d)
        for image in (0,1):
            self.assertEqual(f.call(0x8aabb4,(0x197,10,image,0)),1)
            self.assertEqual(f.h.read(0xc9bef0+image*0x170c+0x4a,1),bytes([10]))
        f.put(0xcb05d8+0xd1c0,5)
        f.h.stop_at(0x10704bc,label='Stock Fn direct-menu request')
        result=f.h.call(0x10745cc,max_instructions=100000,record_stores=True)
        RESULTS.append(dict(build='stock',entry='0x10745cc',args=[],harness=result))
        self.assertIsNone(result['failure'])
        self.assertEqual(result['registers']['r0'],0x8f)

    def test_actual_exif_writer_branch(self):
        for f in self.fixtures():
            state=f.h.alloc(0x800); output=f.h.alloc(0x300)
            f.h.stop_at(0x11ca0c4,label='Native MeteringMode branch join')
            exif_values=(5,3,1,255,254)
            for value in f.photometry_modes:
                f.put(state+0x4e8,value)
                f.h.write(output,bytes(0x300))
                f.call(0x11ca090,registers={'r4':output,'r5':state})
                self.assertEqual(f.h.read(output+0x174,2),struct.pack('<H',exif_values[value]))
            f.h.remove(0x11ca0c4)

    def test_playback_decoder_and_display_resources(self):
        for f in self.fixtures():
            source=f.h.alloc(0x600); decoded=f.h.alloc(0x300); session=f.h.alloc(0x400)
            # Layout observed at this hook for a real X70 JPEG (emulator
            # playback-decode-18): Make at +0x65, Model at +0x85.
            f.h.write(source+0x65,b'FUJIFILM\0')
            f.h.write(source+0x85,b'X70\0')
            f.h.stop_at(0x1d23fc4,label='Native EXIF to FRAME_MET switch join')
            exif_modes = [(0,0),(1,4),(2,1),(3,2),(4,0),(5,3),(6,0),(255,5)]
            custom_exif_modes = [255]
            if 4 in f.photometry_modes:
                exif_modes.append((254,6))
                custom_exif_modes.append(254)
            for value,expected in exif_modes:
                f.h.write(source+0x2ec,struct.pack('<H',value))
                f.put(decoded+0xf4,99)
                f.call(0x1d23f60,registers={'r7':source,'r8':decoded})
                self.assertEqual(f.get(decoded+0xf4),expected)
            # EXIF Other on an unrelated model retains FRAME_MET_UNDEF.
            f.h.write(source+0x85,b'X100VI\0')
            for value in custom_exif_modes:
                f.h.write(source+0x2ec,struct.pack('<H',value))
                f.call(0x1d23f60,registers={'r7':source,'r8':decoded})
                self.assertEqual(f.get(decoded+0xf4),0)
            f.h.remove(0x1d23fc4)
            f.put(0xc62dd0,session); f.put(session+0x194,5)
            ui=f.h.alloc(0x73c); f.put(0xc9aafc,ui)
            entry=int(next(x['address'] for x in f.manifest['symbols'] if x['name']=='highlight_display_resource'),16)
            status_icons = {3: self.icon_first+2, 4: self.icon_first+6}
            for value in f.photometry_modes:
                f.put(ui+0x2c,value)
                self.assertEqual(f.call(entry,(0xff000051,)),status_icons.get(value,0xff000051))
                self.assertEqual(f.call(entry,(0xff0001ec,)),self.icon_first+3)
            if 4 in f.photometry_modes:
                f.put(session+0x194,6)
                self.assertEqual(f.call(entry,(0xff0001ec,)),self.icon_first+7)
            f.put(session+0x194,3)
            self.assertEqual(f.call(entry,(0xff0001ec,)),0xff0001ec)

    def test_debug_enum_names_and_number_sentinel(self):
        names = ('MULTI','SPOT','AVERAGE','HIGHLIGHT','RAW_HIGHLIGHT')
        for f in self.fixtures():
            for address,prefix in [(0x8b8b34,'MODE_PHOTOMETRY_'),(0x8d4128,'BKUP_PHOTOMETRY_')]:
                for value in f.photometry_modes:
                    text=f.call(address,(value,))
                    self.assertEqual(f.h.read(text,40).split(bytes([0]))[0].decode('ascii'),prefix+names[value])
            sentinel = len(f.photometry_modes)
            text=f.call(0x8b8b34,(sentinel,))
            self.assertEqual(f.h.read(text,40).split(bytes([0]))[0],b'MODE_PHOTOMETRY_NUM')
            self.assertEqual(f.call(0x8d4128,(sentinel,)),0)

    def test_native_icon_getters(self):
        stock=Fixture()
        for f in self.fixtures():
            for icon in self.provenance['icons']:
                key=icon['resource']
                self.assertEqual(f.call(0x1b386e4,(key,)),5)
                self.assertEqual(f.call(0x1b3d340,(key,)),icon['width'])
                self.assertEqual(f.call(0x1b3d39c,(key,)),icon['height'])
                pointer=f.call(0x1b38748,(key,0))
                self.assertEqual(f.call(0x1b3d454,(key,)),pointer)
                self.assertEqual(modtest.sha256(f.h.read(pointer,icon['size'])),icon['sha256'])
            for key in (0xff000000,0xff000637,0xff0005dc,0xff0006fd,0xff0006fe):
                for entry in (0x1b386e4,0x1b3d340,0x1b3d39c,0x1b3d3f8,0x1b3d454):
                    self.assertEqual(f.call(entry,(key,)),stock.call(entry,(key,)))

    def test_canvas_hook_copies_packet_and_preserves_stock_prologue(self):
        for f in self.fixtures():
            ui=f.h.alloc(0x73c); session=f.h.alloc(0x400); packet=f.h.alloc(0x5c)
            f.put(0xc9aafc,ui); f.put(0xc62dd0,session)
            f.h.stop_at(0x19cb9c0,label='Stock canvas body after replayed prologue')
            status_icons = {3: self.icon_first+2, 4: self.icon_first+6}
            playback_icons = {5: self.icon_first+3, 6: self.icon_first+7}
            frames = (3,5,6) if 4 in f.photometry_modes else (3,5)
            for value,frame,resource in itertools.product(f.photometry_modes,frames,(0xff000051,0xff0001ec,0xff000052)):
                f.put(ui+0x2c,value); f.put(session+0x194,frame)
                original=bytearray(range(0x5c));struct.pack_into('<I',original,4,resource)
                f.h.write(packet,original)
                drawn=f.call(0x19cb9bc,(packet,))
                expected=bytearray(original)
                if resource==0xff000051 and value in status_icons:
                    struct.pack_into('<I',expected,4,status_icons[value])
                if resource==0xff0001ec and frame in playback_icons:
                    struct.pack_into('<I',expected,4,playback_icons[frame])
                self.assertEqual(f.h.read(drawn,0x5c),expected)
                self.assertEqual(f.h.read(packet,0x5c),original)
                self.assertEqual(drawn==packet,expected==original)
            f.h.remove(0x19cb9c0)

    def test_stock_rollback_raw_storage_conversion_and_reapplication(self):
        stock=Fixture()
        for image,custom in itertools.product(range(2),range(8)):
            self.assertEqual(stock.call(0x8aabb4,(0x280,3,image,custom)),1)
            self.assertEqual(stock.call(0x8a40dc,(0x280,image,0,custom)),3)
            stock.put(0xbe2110,0)
            self.assertEqual(stock.call(0x8b68bc,(0x280,3,1,3)),0)
            self.assertEqual(stock.get(0xbe2110),1)
        for mode in [Firmware(DEFAULT_ELF).u32(0xab3ba4+i*4) for i in range(23)]:
            stock.put(0xca6cf0,mode);stock.put(0xca6cf0+0x2c,2);stock.put(0xcbe920,1)
            stock.call(0x90fc90,(mode,))
            self.assertEqual(stock.get(0xca6cf0+0x2c),0)
            self.assertEqual(stock.call(0x8a40dc,(0x280,0,0,7)),3)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,action='append')
    args=parser.parse_args();BUILDS=args.build or []
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(UITests))
    raise SystemExit(0 if result.wasSuccessful() else 1)
