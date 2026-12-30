"""Passive windows preserve the freshly configured stock OSD and video."""
import struct
import unittest
from decomp.mods.lib.compositor.tests import test_compositor as base

class PassiveTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build,cls.manifest,cls.symbols=base.build_client()
    setUp=base.CompositorTests.setUp
    call=base.CompositorTests.call
    word=base.CompositorTests.word

    def bitmaps(self,count=1):
        pixels=self.symbols['compositor_test_pixels']
        return self.h.alloc(24*count,data=b''.join(struct.pack('<2I2i2I',pixels,2048,12+i*50,34,48,64) for i in range(count)))

    def test_stock_window_moves_below_overlays_with_exact_packet_and_video_preserved(self):
        for engine in (0,1):
            saved=self.symbols['display_saved_bank']+engine*0x1a4
            inputs=self.symbols['display_input_bank']+engine*0x23c
            self.h.write(self.symbols['display_runtime_bank']+engine*0x58+0x54,b'\1')
            original=bytes((i*7+3)&255 for i in range(0x1a4))
            self.h.write(saved,original)
            self.h.write(inputs+0x24,struct.pack('<I',0x12345678))
            self.assertEqual(self.call('x70_compositor_present_bitmaps',engine,self.bitmaps(3),3),0)
            self.assertEqual(self.h.read(saved+0x9c+12+48,16),original[0x9c+12:0x9c+28])
            self.assertEqual(self.h.read(saved+0x9c+11,1),original[0x9c+8:0x9c+9])
            self.assertEqual(self.word(inputs+0x24+12),0x12345678)
            # Header, group 0 and all fields after group 1 stay stock-owned.
            self.assertEqual(self.h.read(saved,0x9c),original[:0x9c])
            self.assertEqual(self.h.read(saved+0xe8,0x1a4-0xe8),original[0xe8:])
            self.assertEqual(self.word(saved+0xa0)&0x1111,0x1111)
            for window in (0,1,2):
                self.assertEqual(self.word(saved+0xb0+window*16)&0x3fffffff,
                    self.symbols['compositor_test_pixels']&0x3fffffff)
            # Every stock configure rebuilds window 0 before this call.
            self.assertEqual(self.call('x70_compositor_present_bitmaps',engine,0,0),0)
            self.assertEqual(self.word(saved+0xa0)&0x1111,1)

    def test_visibility_changes_publish_while_the_video_producer_is_pending(self):
        self.h.write(self.saved+0xa0,struct.pack('<I',1))
        self.h.unstub(self.symbols['x70_compositor_publish_graphics'])
        self.h.write(self.runtime+0xc,struct.pack('<2I',0,1))
        before=self.h.read(self.runtime+0xc,8)
        self.assertEqual(self.call('x70_compositor_present_bitmaps',1,self.bitmaps(),1),0)
        registers=base.CompositorTests.display_registers(self,1)
        self.assertEqual(registers[0x90]&0x1111,0x1100)
        self.assertEqual(self.h.read(self.runtime+0xc,8),before)
        # Stock configures window 0 before withdrawing the passive bitmap.
        self.h.write(self.saved+0xa0,struct.pack('<I',1))
        self.assertEqual(self.call('x70_compositor_present_bitmaps',1,0,0),0)
        self.assertEqual(base.CompositorTests.display_registers(self,1)[0x90]&0x1111,1)
        self.assertEqual(self.h.read(self.runtime+0xc,8),before)

    def test_empty_stock_osd_remains_selected_below_a_retained_foreground(self):
        # Stock clears and exports its OSD target even when its object lists
        # are empty. A full-screen retained foreground must keep that finished
        # transparent surface in the presentation rather than losing selection.
        self.h.write(self.saved+0xa0,struct.pack('<I',0))
        stock=struct.pack('<4I',0,0x01df02cf,0x02847000,0)
        self.h.write(self.saved+0xa8,stock)
        self.call('x70_compositor_present_bitmaps',1,self.bitmaps(),1)
        self.assertEqual(self.word(self.saved+0xa0)&0x1111,0x1100)
        self.assertEqual(self.h.read(self.saved+0xd8,16),stock)
        self.call('display_apply_saved_engine1')
        self.assertEqual(self.word(self.saved+0xa0)&0x1111,0x1100)

    def test_every_stock_publication_restages_retained_windows_on_both_engines(self):
        # Both real stock dispatchers execute our hook. Simulate independent
        # producers replacing the graphics shadow before each publication.
        for engine in (0,1):
            saved=self.symbols['display_saved_bank']+engine*0x1a4
            self.h.write(self.symbols['display_runtime_bank']+engine*0x58+0x54,b'\1')
            self.h.write(saved+0xa0,struct.pack('<I',1))
            stock=struct.pack('<4I',0x22000c,0x400030,0x01234000,0x55)
            self.h.write(saved+0xa8,stock)
            self.call('x70_compositor_present_bitmaps',engine,self.bitmaps(3),3)
            observed=[]
            def published(c):
                observed.append((self.word(saved+0xa0)&0x1111,self.h.read(saved+0xd8,16)))
                return 0
            self.h.unstub(self.symbols['display_apply_saved_state'])
            self.h.stub(self.symbols['display_apply_saved_state'],published,
                label='publication boundary checks complete retained graphics before stock stores')
            for _ in range(12):
                self.h.write(saved+0x9c,bytes(0x4c))
                self.call('display_apply_saved_engine'+str(engine))
            self.assertEqual(observed,[(0x1111,stock)]*12)
            # Withdrawal must not resurrect a retained window on later commits.
            self.h.write(saved+0xa8,stock)
            self.h.write(saved+0xa0,struct.pack('<I',1))
            self.call('x70_compositor_present_bitmaps',engine,0,0)
            self.call('display_apply_saved_engine'+str(engine))
            self.assertEqual(observed[-1][0],1)

    def test_invalid_requests_and_exclusive_ownership_do_not_mutate_shadows(self):
        before=self.h.read(self.saved,0x1a4)
        for engine,address,count in ((2,0,0),(1,0,1),(1,0,4)):
            self.assertEqual(self.call('x70_compositor_present_bitmaps',engine,address,count),0xffffffff)
            self.assertEqual(self.h.read(self.saved,0x1a4),before)
        bitmap=self.bitmaps()
        self.h.write(bitmap,struct.pack('<I',0x10000000))
        self.assertEqual(self.call('x70_compositor_present_bitmaps',1,bitmap,1),0xffffffff)
        self.call('x70_compositor_open',720,480,0,0)
        self.assertEqual(self.call('x70_compositor_present_bitmaps',1,self.bitmaps(),1),0xffffffff)
        self.assertEqual(self.h.read(self.saved,0x1a4),before)

if __name__=='__main__':unittest.main()
