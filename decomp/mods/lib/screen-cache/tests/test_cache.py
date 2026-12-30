"""Compiled retained overlay lifecycle and presentation through DriverHarness."""
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile
ROOT=Path(__file__).resolve().parents[5]
LIB=Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.core_devices import system_timers
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from decomp.mods.lib.tests import shared_words

class CacheTests(unittest.TestCase):
    firmware = None

    @classmethod
    def setUpClass(cls):
        cls.build=modtest.runtime(LIB/'tests/probe')
        cls.manifest=modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        if self.firmware:
            from tools.firmware_registry import load, mapped_manifest
            from emulator.boards.boot_profile import resolve_boot
            from tools.bringup.emulator_target import RECIPES
            recipe = RECIPES[self.firmware]
            profile = resolve_boot(self.firmware, configuration_id=recipe.configuration_id,
                                   overlays=recipe.overlays)
            sections = tuple(row['name'] for row in mapped_manifest(load(self.firmware))['sections'])
            if 'overlay48' not in sections:
                sections += ('overlay48',)
            configuration = dict(profile=profile, sections=sections, stock_units=('overlay48',))
        else:
            configuration = dict(firmware=firmware_for_source(__file__),
                                 sections=('kernel0','section4','section5','overlay48'),
                                 devices=(system_timers(),))
        self.h=FirmwareHarness(**configuration,ram_fixture=(),
            payloads=tuple((int(r['address'],16),(self.build/r['file']).read_bytes()) for r in self.manifest['regions']),
            patches=shared_words.patches(self.manifest['words'], ('kernel0','section4','section5','overlay48')))
        from fujimod.emulator import registers
        self.h.board.cpus[0].reg_write(registers.CPACR,0xf00000)
        self.h.board.cpus[0].reg_write(registers.FPEXC,0x40000000)
        self.uploads=[];self.windows=[];self.reads=[];self.frees=[];self.locks=[]
        for name in ('vglib_lock','vglib_unlock','vgc_client_finish','vgc_client_mask_rectangle','vgc_set_float_vector','vglib_configure_display','render_stage_frame','x70_menu_redraw'):
            self.h.stub(self.symbols[name],lambda c,name=name:self.locks.append(name) or 0,label='isolated stock graphics boundary: '+name)
        self.allocations=[];self.object_allocations=[];self.object_frees=[]
        def allocate(c):
            self.allocations.append((c.arg(0),c.arg(1)))
            return self.h.alloc(c.arg(0))
        self.h.stub(self.symbols['graphics_allocate_locked'],allocate,label='explicit stock graphics heap allocation')
        self.h.stub(self.symbols['graphics_release_heap_address'],lambda c:self.frees.append(c.arg(0)) or 0,label='explicit stock graphics heap release')
        self.h.stub(self.symbols['malloc'],lambda c:self.object_allocations.append(c.arg(0)) or self.h.alloc(c.arg(0)),label='explicit stock object heap allocation')
        self.h.stub(self.symbols['free'],lambda c:self.object_frees.append(c.arg(0)) or 0,label='explicit stock object heap release')
        self.h.stub(self.symbols['ov48b_clear_resource_object'],lambda c:c.write(c.arg(0),bytes(212)) or 1,label='isolated pool cleanup; native rendering test uses stock')
        obj=self.h.alloc(212)
        self.h.stub(self.symbols['ov48b_allocate_object'],lambda c:obj,label='one fresh stock OSD pool object')
        for name in ('ov48b_apply_palette_options','ov48b_apply_item_components'):
            self.h.stub(self.symbols[name],0,label='isolated image styling: '+name)
        self.h.stub(self.symbols['ov48b_display_width'],720,label='explicit LCD geometry')
        self.h.stub(self.symbols['ov48b_display_height'],480,label='explicit LCD geometry')
        def upload(c):
            self.uploads.append(c.arg(0));c.write(c.arg(0)+4,struct.pack('<I',self.symbols['probe_object']));return 1
        self.h.stub(self.symbols['ov48b_create_object_handle'],upload,label='isolated image upload; native rendering test exercises stock')
        self.h.stub(self.symbols['vglib_object_set_visible_api'],0,label='isolated VGLIB visibility setter')
        for name in ('vglib_delete_image_object','vglib_delete_shape_object'):
            self.h.stub(self.symbols[name],0,label='isolated VGLIB object release: '+name)
        def export(c):
            self.reads.append([c.arg(i) for i in range(3)])
            address=int.from_bytes(c.read(c.arg(2)+28,4),'little')
            c.write(address,struct.pack('<4I',0xff0000ff,0x00ff00ff,0x0000ffff,0xffffffff))
            return 1
        self.h.stub(self.symbols['egl_copy_surface_to_pixmap'],export,label='declared native surface export; native rendering test executes stock export')
        self.h.stub(self.symbols['x70_compositor_present_bitmaps'],lambda c:self.windows.append([c.arg(i) for i in range(3)]) or 0,label='isolated hardware presentation; compositor tests cover real shadow writes')
        self.h.write(self.symbols['display_configuration_selection'],bytes(32))
        self.destination=self.h.alloc(16,data=bytes(16))
        self.native_object=self.h.alloc(32,data=bytes(28)+struct.pack('<I',self.destination))
        self.dimensions=self.h.alloc(16,data=struct.pack('<2H3I',2,2,0,0,0))

    def tearDown(self):
        self.h.board.close()

    def call(self,name,*args):
        result=self.h.call(self.symbols[name],args,max_instructions=1_000_000)
        self.assertTrue(result['returned'],result.get('failure'))
        return result
    def word(self,name):return int.from_bytes(self.h.read(self.symbols[name],4),'little')
    def raster(self):self.call('x70_screen_cache_frame',0xffffffff,2,2,0,self.native_object)
    def present(self):self.call('x70_screen_cache_display',1,self.dimensions,self.destination,0,0)

    def test_content_changes_rasterize_once_and_present_only_hardware_windows(self):
        self.call('x70_screen_cache_set_mode',0)
        self.call('probe',1,0,1);self.raster();self.present()
        self.assertEqual(self.word('probe_paints'),1);self.assertEqual(len(self.uploads),1)
        self.assertEqual(self.word('probe_draws'),1);self.assertEqual(self.word('probe_visible'),0)
        # A normal stock render owns its target. Warm presentation must leave
        # it byte-for-byte intact and submit retained pixels to the compositor.
        self.h.write(self.destination,bytes([0x55])*16)
        for _ in range(5):
            self.call('probe',1,0,1);self.raster();self.present()
            self.assertEqual(self.word('probe_paints'),1);self.assertEqual(self.word('probe_draws'),1)
            self.assertEqual(self.windows[-1][2],1)
            self.assertEqual(self.h.read(self.destination,16),bytes([0x55])*16)
        self.call('probe',2,0,1);self.raster();self.present()
        self.assertEqual(self.word('probe_paints'),2);self.assertEqual(self.word('probe_draws'),2)
        self.call('probe',2,0,0);self.raster();self.present();self.assertEqual(self.windows[-1][2],0)

    def test_withdrawn_cache_releases_both_banks_and_can_render_again(self):
        for graphics in (False, True):
            if graphics:self.call('probe_graphics')
            self.call('probe',1,0,1);self.raster()
            self.call('probe',2,0,1);self.raster()
            self.call('probe',2,0,0);self.raster();self.present()
            cache=self.symbols['probe_cache']
            banks=struct.unpack('<2I',self.h.read(cache+24,8))
            self.h.stub(self.symbols['x70_compositor_bitmap_in_use'],1,
                        label='explicit still-published hardware reference refuses release')
            self.assertEqual(self.call('probe_release')['return_value'],0xfffffff0)
            self.assertEqual(struct.unpack('<2I',self.h.read(cache+24,8)),banks)
            self.h.unstub(self.symbols['x70_compositor_bitmap_in_use'])
            self.h.stub(self.symbols['x70_compositor_bitmap_in_use'],0,
                        label='completed display withdrawal has no remaining bitmap reference')
            self.assertEqual(self.call('probe_release')['return_value'],0)
            self.assertEqual(self.h.read(cache+16,16),bytes(16))
            self.assertEqual((self.frees if graphics else self.object_frees)[-2:],list(banks))
            paints=self.word('probe_paints')
            self.call('probe',2,0,1);self.raster()
            self.assertEqual(self.word('probe_paints'),paints+1)
            self.call('probe',2,0,0);self.raster();self.present()
            self.assertEqual(self.call('probe_release')['return_value'],0)
            self.h.unstub(self.symbols['x70_compositor_bitmap_in_use'])

    def test_released_cache_in_the_last_publication_is_never_rasterized(self):
        # COPY has no hardware reference, so release can follow the consumer's
        # withdrawal before UILIB republishes. The render task's snapshot still
        # names the cache; its freed banks must not become raster targets.
        cache=self.symbols['probe_cache']
        for mode in (1,0):
            with self.subTest(mode=mode):
                self.call('x70_screen_cache_set_mode',mode)
                self.call('probe',mode+1,0,1);self.raster();self.present()
                self.h.stub(self.symbols['x70_compositor_bitmap_in_use'],0,
                            label='no hardware window references the bitmap')
                self.assertEqual(self.call('probe_release')['return_value'],0)
                self.h.unstub(self.symbols['x70_compositor_bitmap_in_use'])
                reads=len(self.reads)
                self.raster();self.present()  # no UILIB pass has republished
                self.assertEqual(len(self.reads),reads)
                self.assertEqual(self.h.read(cache+16,16),bytes(16))
                self.assertEqual(int.from_bytes(self.h.read(cache+48,4),'little'),2)

    def test_position_changes_reuse_native_raster_and_bitmap(self):
        self.call('probe',1,0,1);self.raster()
        bitmap=self.call('probe_bitmap')['return_value']
        self.call('probe',1,20,1)
        self.assertEqual(self.word('probe_paints'),1)
        self.assertEqual(self.call('probe_bitmap')['return_value'],bitmap)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['probe_cache']+36,4),'little'),20)

    def test_warm_ui_handoff_does_not_wait_for_the_render_semaphore(self):
        self.call('probe',1,0,1);self.raster();self.present()
        self.locks.clear()
        self.call('probe',1,0,1)
        self.assertNotIn('vglib_lock',self.locks)
        self.assertNotIn('vglib_unlock',self.locks)
        self.assertEqual(self.word('probe_paints'),1)

    def test_display_configuration_and_window_staging_are_one_interrupt_masked_transaction(self):
        from fujimod.emulator import registers
        masks=[]
        for name in ('vglib_configure_display','x70_compositor_present_bitmaps'):
            self.h.unstub(self.symbols[name])
            self.h.stub(self.symbols[name],lambda c:masks.append(
                self.h.board.cpus[0].reg_read(registers.CPSR)&0xc0) or 0,
                label='observe timing interrupt mask across stock configuration and retained staging')
        before=self.h.board.cpus[0].reg_read(registers.CPSR)&0xff
        self.present()
        self.assertEqual(masks,[0xc0,0xc0])
        self.assertEqual(self.h.board.cpus[0].reg_read(registers.CPSR)&0xff,before)

    def test_allocation_failure_is_explicit_and_never_presents_a_partial_bitmap(self):
        self.call('probe_graphics')
        self.h.unstub(self.symbols['graphics_allocate_locked'])
        self.h.stub(self.symbols['graphics_allocate_locked'],0,label='declared exhausted graphics heap')
        self.call('probe',1,0,1);self.raster();self.present()
        cache=self.symbols['probe_cache']
        error=lambda:int.from_bytes(self.h.read(cache+56,4),'little',signed=True)
        self.assertEqual(error(),-12)
        self.assertEqual((self.word('probe_paints'),len(self.reads),self.windows[-1][2]),(0,0,0))
        # One bank fits but not a second, as in X70's object heap after
        # playback: a changed revision redraws into the one bank once no
        # output holds it, and refuses with -12 while one does.
        self.call('x70_screen_cache_set_mode',0)
        self.h.unstub(self.symbols['graphics_allocate_locked'])
        self.h.stub(self.symbols['graphics_allocate_locked'],lambda c:self.h.alloc(c.arg(0)),
                    label='one bitmap bank fits in the graphics heap')
        self.call('probe',1,0,1);self.raster();self.present()
        self.assertEqual((self.word('probe_paints'),error(),self.windows[-1][2]),(1,0,1))
        bank=struct.unpack('<2I',self.h.read(cache+24,8))
        self.h.unstub(self.symbols['graphics_allocate_locked'])
        self.h.stub(self.symbols['graphics_allocate_locked'],0,label='declared exhausted graphics heap')
        self.h.stub(self.symbols['x70_compositor_bitmap_in_use'],1,
                    label='explicit hardware window still holding the shown bank')
        self.call('probe',2,0,1);self.raster();self.present()
        self.assertEqual((self.word('probe_paints'),error(),self.windows[-1][2]),(1,-12,0))
        self.assertEqual(struct.unpack('<2I',self.h.read(cache+24,8)),bank)
        self.h.unstub(self.symbols['x70_compositor_bitmap_in_use'])
        self.h.stub(self.symbols['x70_compositor_bitmap_in_use'],0,
                    label='completed display withdrawal releases the shown bank')
        reads=len(self.reads)
        self.call('probe',2,0,1);self.raster();self.present()
        self.assertEqual((self.word('probe_paints'),error(),len(self.reads),self.windows[-1][2]),(2,0,reads+1,1))
        self.assertEqual(sorted(struct.unpack('<2I',self.h.read(cache+24,8))),sorted(bank))
        self.assertEqual(self.frees,[])
        self.h.unstub(self.symbols['x70_compositor_bitmap_in_use'])

    def test_bitmap_banks_use_aligned_graphics_storage_and_matching_release(self):
        self.call('probe_graphics')
        self.call('probe',1,0,1);self.raster()
        first=int.from_bytes(self.h.read(self.symbols['probe_cache']+28,4),'little')
        self.call('probe',2,0,1);self.raster()
        self.assertEqual(self.allocations,[(16,0xffffff80)]*2)
        # The inactive bank needs to grow; only its old graphics allocation
        # is released. The currently displayed bank remains untouched.
        self.h.replace_payload(self.symbols['probe_cache']+20,struct.pack('<I',8),
            reason='declared smaller inactive bitmap capacity')
        self.call('probe',3,0,1)
        self.assertEqual(self.allocations,[(16,0xffffff80)]*3)
        self.assertEqual(self.frees,[first])
        self.assertEqual(self.object_allocations,[])

    def test_small_bitmap_banks_leave_graphics_storage_available(self):
        self.call('probe',1,0,1);self.raster()
        self.call('probe',2,0,1);self.raster()
        self.assertEqual(self.object_allocations,[16,16])
        self.assertEqual(self.allocations,[])

    def test_modes_reuse_retained_pixels_and_only_copy_blends_the_osd(self):
        self.assertEqual(self.word('x70_screen_cache_mode'),1)
        self.call('probe',1,0,1);self.raster()
        expected=self.h.read(self.call('probe_bitmap')['return_value'],16)
        for mode in (0,2,1):
            self.call('x70_screen_cache_set_mode',mode)
            self.call('probe',1,0,1);self.raster()
            self.h.write(self.destination,bytes([0x55])*16);self.present()
            self.assertEqual(self.windows[-1][2],int(mode==0))
            self.assertEqual(self.h.read(self.destination,16),expected if mode==1 else bytes([0x55])*16)
            self.assertEqual(self.word('probe_paints'),1)
            self.assertEqual(self.word('probe_draws'),1)

    def test_copy_enables_the_stock_window_only_for_an_owned_screen(self):
        # render_stage_frame's hit result enables stock OSD window 0. A screen
        # the cache owns (the bug report) must be shown when stock drew
        # nothing; a decoration (build identity) must not reveal a frame stock
        # left empty, such as automatic review before its crop masks.
        configured=[]
        self.h.unstub(self.symbols['vglib_configure_display'])
        self.h.stub(self.symbols['vglib_configure_display'],lambda c:configured.append(c.arg(4)) or 0,
            label='observe the stock OSD window enable passed to display configuration')
        for mode,show,screen,expected in ((1,1,1,1),(1,1,0,0),(1,0,1,0),(0,1,1,0),(2,1,1,0)):
            with self.subTest(mode=mode,show=show,screen=screen):
                self.call('x70_screen_cache_set_mode',mode)
                self.call('probe_shows_screen',screen)
                self.call('probe',1,0,show);self.raster();self.present()
                self.assertEqual(configured[-1],expected)

    def test_off_skips_initial_bitmap_allocation_and_native_raster(self):
        self.call('x70_screen_cache_set_mode',2)
        self.call('probe',1,0,1);self.raster();self.present()
        self.assertEqual((self.word('probe_paints'),len(self.uploads),len(self.reads),self.windows[-1][2]),(0,0,0,0))

    def test_straight_alpha_source_over_preserves_transparency(self):
        self.call('x70_screen_cache_set_mode',1)
        self.call('probe',1,0,1);self.raster()
        bitmap=self.call('probe_bitmap')['return_value']
        for source,destination,expected in ((0x12345600,0xabcdef80,0xabcdef80),
            (0x123456ff,0xabcdef80,0x123456ff),(0xff000080,0x0000ffff,0x80007fff),
            (0xff000080,0,0xff000080),(0xff000080,0x0000ff80,0xaa0055c0)):
            with self.subTest(source=hex(source),destination=hex(destination)):
                self.h.write(bitmap,struct.pack('<I',source))
                self.h.write(self.destination,struct.pack('<I',destination))
                self.present()
                self.assertEqual(int.from_bytes(self.h.read(self.destination,4),'little'),expected)


if __name__=='__main__':unittest.main()
