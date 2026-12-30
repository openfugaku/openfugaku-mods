"""Production A32 report presentation and QR code through the native OSD.

This selected-entry test does not qualify stock scheduling or card hardware.
"""
from pathlib import Path
import struct
import sys
import unittest
from PIL import Image
from elftools.elf.elffile import ELFFile
HERE=Path(__file__).resolve().parent
MOD=HERE.parent
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import sd_card
from decomp.mods.bug_report.walkthroughs.report_pixels import panel_reference,qr_reference
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
class NativeReportTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=modtest.shared('x70-release')
        cls.manifest=modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as source:
            symbols=list(ELFFile(source).get_section_by_name('.symtab').iter_symbols())
            cls.symbols=dict(modtest.mod.build.read_symbols('app'),**{s.name:s['st_value'] for s in symbols})
            cls.symbol_sizes={s.name:s['st_size'] for s in symbols}
        # ELF file symbols identify local names that other mods also use.
        owners={'draw':'ui.c', 'worker':'x70.c', 'wait_for':'x70.c',
                'worker_stack':'x70.c'}
        selected={name:[] for name in owners}
        owner=None
        for symbol in symbols:
            if symbol['st_info']['type']=='STT_FILE':
                owner=symbol.name
            # GCC splits wait_for: its early return is inlined and the wait is wait_for.part.N.
            name=symbol.name.split('.part.')[0]
            if name in owners and owner==owners[name]:
                selected[name].append(symbol)
        for name, candidates in selected.items():
            if len(candidates)!=1:
                raise AssertionError(f'Expected one {owners[name]}:{name}, got {len(candidates)}')
            cls.symbols[name]=candidates[0]['st_value']
            cls.symbol_sizes[name]=candidates[0]['st_size']
    def setUp(self):
        payloads=[(int(r['address'],16),(self.build/r['file']).read_bytes()) for r in self.manifest['regions']]
        self.h=FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0','kernel1','section4','section5','overlay48'),payloads=payloads,ram_fixture=())
        self.redraws=[]
        self.h.stub(self.symbols['x70_menu_redraw'],lambda c:self.redraws.append(1) or 0,label='selected-entry redraw submission')
        self.h.stub(self.symbols['report_wake'],0,
                    label='selected-entry worker wake fixture')
        def timer_clock(context):
            context.write(context.arg(0),bytes(32));return 0
        self.h.stub(self.symbols['x70_timer_clock_read'],timer_clock,label='selected-entry RAM clock fixture')
        self.usb_flag=[0]
        def read_usb(context):
            self.assertEqual(context.arg(0),0xf7);return self.usb_flag[0]
        def write_usb(context):
            self.assertEqual(context.arg(0),0xf7);self.usb_flag[0]=context.arg(1);return 0
        self.h.stub(self.symbols['read_cfgdata_byte'],read_usb,label='RAM configuration observation fixture')
        self.h.stub(self.symbols['write_cfgdata_byte_ram'],write_usb,label='RAM configuration write observation; no physical USB')
        self.graphics_allocations=[];self.fail_graphics_allocation=False
        def graphics_allocate(context):
            size,alignment=context.arg(0),context.arg(1)
            self.assertEqual(size,720*480*2);self.assertEqual(alignment,0xffffff80)
            if self.fail_graphics_allocation:return 0
            address=self.h.alloc(size);self.graphics_allocations.append(address);return address
        def graphics_release(context):
            address=context.arg(0);self.assertIn(address,self.graphics_allocations)
            self.graphics_allocations.remove(address);return 0
        self.h.stub(self.symbols['graphics_allocate_locked'],graphics_allocate,
                    label='temporary graphics-pool RGB565 buffer allocation')
        self.h.stub(self.symbols['graphics_release_heap_address'],graphics_release,
                    label='release screenshot staging allocation after archive entry')
        # The first log record reserves and clears the whole ring, more than one call's instruction limit below.
        self.call('FM_Log_write',0,0,0,0,0,0,limit=2_000_000)
    def call(self,name,*args,limit=100000):
        result=self.h.call(self.symbols.get(name,name),args,max_instructions=limit)
        self.assertIsNone(result['failure'],result);self.assertTrue(result['returned'],result)
        return result['return_value']
    def function(self,address):
        """The function a pointer reaches: a Thumb function's pointer is its ARM entry, ldr pc,[pc,#-4]."""
        instruction,target=struct.unpack('<2I',self.h.read(address&~1,8))
        return target if not address&1 and instruction==0xe51ff004 else address
    def test_archive_mutations_are_refused_after_observed_removal(self):
        device=self.h.alloc(0x200)
        self.h.write(device+0x114,struct.pack('<I',1))
        self.h.write(self.symbols['storage_context_slot'],struct.pack('<I',device))
        sd_card.storage_opened(self.call,self.symbols)
        mount=self.call('FM_CardioCurrentMount')
        self.assertNotEqual(mount,0)
        self.h.replace_payload(self.symbols['report_mount'],struct.pack('<I',mount),reason='a report is open on this SD card')
        self.h.write(device+0x114,struct.pack('<i',-1))
        self.assertEqual(self.call('FM_CardioCurrentMount'),0)
        self.h.write(device+0x114,struct.pack('<I',1))
        sent=[]
        self.h.stub(self.symbols['storage_send_request_packet'],lambda c:sent.append(c.arg(0)) or 0,
                    label='observe refused archive request boundary')
        data=self.h.alloc(16)
        self.assertNotEqual(self.call('FM_CardioCurrentMount'),mount)
        for name,args in (('report_storage_write',(data,16)),
                          ('report_storage_close',(0,)),('report_storage_close',(1,))):
            self.assertEqual(self.call(name,*args),0xffffffed)
            self.assertEqual(sent,[],'Refusal must not queue an archive mutation or close')

    def test_timestamp_latches_stock_local_calendar_at_request(self):
        # Actual stock selector/copy/adjustment code; fixture RAM contains a
        # leap-day rollover and the LOCAL +1:15 clock preference.
        self.h.write(self.symbols['calendar_state'],struct.pack('<I',1))
        self.h.write(self.symbols['calendar_context']+0x20,bytes((24,2,29,23,50,59)))
        self.h.write(0x40d083bb,bytes((0,1,1,1)))
        self.h.stub(0x9c1300,0,label='isolated calendar guard acquisition; no scheduler initialized')
        self.h.stub(0x9c13d8,0,label='isolated calendar guard release')
        out=self.h.alloc(20)
        self.call('report_capture_time',out)
        self.assertEqual(self.h.read(out,20),b'2024-03-01T01:05:59\0')
        self.h.write(0x40d083be,b'\0')
        self.call('report_capture_time',out)
        self.assertEqual(self.h.read(out,20),b'2024-02-29T23:50:59\0')
        self.h.write(self.symbols['calendar_state'],bytes(4))
        self.call('report_capture_time',out)
        self.assertEqual(self.h.read(out,1),b'\0')

    def test_screen_keeps_no_permanent_frame_buffer(self):
        self.assertEqual(self.symbol_sizes['screen_header'],66)
        self.assertNotIn('report_screen_buffer',self.symbols)
        self.assertNotIn('screen_row',self.symbols)

    def test_screen_latch_reads_only_the_selected_output_engine(self):
        # Both engines name the same stock surface in window 0 (COPY), as the
        # LCD engine's stale shadow does after HDMI takes over. The video must
        # come from the selected engine alone.
        # Frame-sized planes exceed the harness scratch window; use otherwise
        # unused DRAM above the application image.
        osd,videos=0x10000000,[0x10200000,0x10300000]
        self.h.write(osd,bytes(720*480*4))
        for engine in (0,1):self.h.write(videos[engine],bytes([0x11*(engine+1)])*(720*480*2))
        def stock_frame(context):
            for pointer,value in zip((context.arg(0),context.arg(1),context.arg(2)),(720,480,720*4)):
                context.write(pointer,struct.pack('<I',value))
            return osd|0x40000000
        self.h.stub(self.symbols['x70_compositor_stock_frame'],stock_frame,label='declared stock OSD frame')
        copies=[]
        def graphics_allocate(context):
            address=0x10400000+len(copies)*0x200000;copies.append(address);return address
        self.h.unstub(self.symbols['graphics_allocate_locked'])
        self.h.stub(self.symbols['graphics_allocate_locked'],graphics_allocate,label='screenshot staging allocations')
        self.h.unstub(self.symbols['graphics_release_heap_address'])
        self.h.stub(self.symbols['graphics_release_heap_address'],0,label='screenshot staging release')
        for engine in (0,1):
            saved=self.symbols['display_saved_bank']+engine*0x1a4
            self.h.write(saved+0x3c,struct.pack('<I',videos[engine]&0x3fffffff))
            self.h.write(saved+0xa0,struct.pack('<I',1))
            self.h.write(saved+0xa4,bytes([128]))
            self.h.write(saved+0xb0,struct.pack('<I',osd&0x3fffffff))
            self.h.write(saved+0xe8,bytes(4))
            self.h.write(self.symbols['display_input_bank']+engine*0x23c+0x24,bytes(4))
        selection=self.symbols['display_configuration_selection']
        for bridge,primary,engine in ((0,0,1),(1,0,0),(0,1,0)):
            with self.subTest(bridge=bridge,primary=primary):
                copies.clear()
                self.h.write(selection+0x2c,struct.pack('<I',bridge))
                self.h.write(selection+0x10,struct.pack('<I',primary))
                self.call('report_screen_latch',limit=20_000_000)
                self.assertEqual(int.from_bytes(self.h.read(self.symbols['screen_status'],4),'little',signed=True),0)
                self.assertEqual(self.h.read(copies[0],16),bytes([0x11*(engine+1)])*16)
                self.call('report_screen_release')

    def test_task_creation_abi_matches_stock_loads(self):
        # Verified stock loads from configuration offsets +10,+0,+4,+8,+c.
        for address,word in ((0x9c65fc,0xe5923010),(0x9c6604,0xe5923000),
                             (0x9c660c,0xe5923004),(0x9c6614,0xe5923008),(0x9c661c,0xe592000c)):
            self.assertEqual(self.h.read(address,4),struct.pack('<I',word))
        seen=[]
        def create(context):
            seen.append(struct.unpack('<5I',context.read(context.arg(2),20)))
            self.assertEqual((context.arg(0),context.arg(1)),(0,1));return 120
        self.h.stub(self.symbols['dispatch_startup_create_task'],create,label='task creation ABI inspection')
        self.h.stub(self.symbols['report_settings_boot'],0,label='isolated task creation; no settings service')
        # lib/lifetime registers the task holder on the same boot event; FM_Tasks starts no task without it.
        self.call('registerHolder')
        self.call('report_init_platform')
        self.assertEqual([(self.function(entry),*rest) for entry,*rest in seen],
                         [(self.symbols['worker'],12,8192,self.symbols['worker_stack'],0)])

    def test_usb_is_temporary_and_kept_for_a_connected_dev_tools_session(self):
        flag=self.usb_flag
        visible=self.symbols['report_visible'];connected=self.symbols['usbcont_event_buffers']+0x1e0
        def show(value):self.h.replace_payload(visible,struct.pack('<I',value),reason='isolated report visibility fixture')
        self.assertEqual(self.call('report_usb_disables_on_exit'),0)
        self.call('report_usb_enable');self.assertEqual(flag[0],1)
        self.assertEqual(self.call('report_usb_disables_on_exit'),1)
        show(1);self.call('report_usb_service');self.assertEqual(flag[0],1)
        before=len(self.redraws)
        self.h.write(connected,b'\x01');self.call('report_usb_service')
        self.assertEqual(self.call('report_usb_disables_on_exit'),0)
        self.assertEqual(len(self.redraws),before+1)
        self.h.write(connected,b'\0');self.call('report_usb_service')
        self.assertEqual(self.call('report_usb_disables_on_exit'),1)
        self.assertEqual(len(self.redraws),before+2)
        show(0);self.h.write(connected,b'\x01');self.call('report_usb_service');self.assertEqual(flag[0],1)
        self.assertEqual(self.call('report_usb_disables_on_exit'),0)
        self.h.write(connected,b'\0');self.call('report_usb_service');self.assertEqual(flag[0],0)
        self.assertEqual(self.call('report_usb_disables_on_exit'),0)
        flag[0]=2;self.call('report_usb_enable');self.assertEqual(self.call('report_usb_disables_on_exit'),0)
        self.call('report_usb_service');self.assertEqual(flag[0],2)
        self.h.write(self.symbols['frame_policy']+0xce08,struct.pack('<I',12))
        flag[0]=0;self.call('report_usb_enable');self.assertEqual(flag[0],0)

    def test_shared_file_worker_refuses_service_mode_before_storage(self):
        self.h.write(self.symbols['frame_policy']+0xce08,struct.pack('<I',12))
        self.h.replace_payload(self.symbols['x70_file_request'],struct.pack('<I',1),reason='host file request in service-mode fixture')
        self.h.stop_at(self.symbols['kernel_sleep_task'],label='one report-worker iteration')
        result=self.h.call(self.symbols['worker'],(),max_instructions=100000)
        self.assertIsNone(result['failure'],result)
        self.assertEqual(self.h.read(self.symbols['x70_file_request'],4),bytes(4))
        self.assertEqual(self.h.read(self.symbols['x70_file_state'],4),struct.pack('<I',3))
        self.assertEqual(self.h.read(self.symbols['x70_file_status'],4),struct.pack('<i',-1))
        self.assertEqual(self.h.read(self.symbols['x70_file_ops'],4),struct.pack('<I',1))
        self.h.replace_payload(self.symbols['x70_file_state'],struct.pack('<I',1),reason='pending callback still owns the buffer')
        self.h.replace_payload(self.symbols['x70_file_request'],struct.pack('<I',2),reason='host request while storage is busy')
        result=self.h.call(self.symbols['worker'],(),max_instructions=100000)
        self.assertIsNone(result['failure'],result)
        self.assertEqual(self.h.read(self.symbols['x70_file_state'],4),struct.pack('<I',1))
        self.assertEqual(self.h.read(self.symbols['x70_file_request'],4),struct.pack('<I',2))

    def test_shared_file_service_refuses_busy_and_delete_of_open_file(self):
        self.assertEqual(self.h.read(0xb44418,8),struct.pack('<II',0x2c0a,0x98bb70))
        self.h.stub(self.symbols['storage_current_drive_wrapper'],ord('A'),label='mounted-card drive fixture')
        self.h.replace_payload(self.symbols['x70_file_path'],b'X:\\FUJIMOD\\REPORTS\\R1234567.TAR\0',reason='host selected path')
        self.h.replace_payload(self.symbols['x70_file_state'],struct.pack('<I',1),reason='pending storage operation')
        self.call('x70_file',7)
        self.assertEqual(struct.unpack('<I',self.h.read(self.symbols['x70_file_enqueue_status'],4))[0],1)
        self.h.replace_payload(self.symbols['x70_file_state'],struct.pack('<I',2),reason='completed previous request')
        self.h.replace_payload(self.symbols['x70_file_handle'],struct.pack('<I',7),reason='open read handle')
        self.call('x70_file',7)
        self.assertEqual(struct.unpack('<i',self.h.read(self.symbols['x70_file_status'],4))[0],-16)
        api=struct.unpack('<16I',self.h.read(self.symbols['x70_file_api'],64))
        self.assertEqual(api[:2],(0x314c4946,3))
        names=('capacity','request','state','status','bytes','path','buf','ops','enqueue_status','handle','source')
        self.assertEqual([v&~0x40000000 for v in api[3:14]],[self.symbols['x70_file_'+n]&~0x40000000 for n in names])
        self.assertEqual(struct.unpack('<I',self.h.read(api[3],4))[0],16384)
        reads=[]
        self.h.stub(self.symbols['storage_read_async_wrapper'],lambda c:(reads.append((c.arg(2),c.arg(3))) or 0),label='observe common file DMA extent')
        self.call('x70_file',2|(32768<<8))
        self.assertEqual(reads,[(16384,self.symbols['x70_file_buf']|0x40000000)])

    def test_presentation_storage_is_packed_not_pixel_arrays(self):
        self.assertNotIn('report_screen_buffer',self.symbols)
        self.assertNotIn('screen_row',self.symbol_sizes)
        self.assertNotIn('report_panel',self.symbols)
        self.assertNotIn('report_qr_panel',self.symbols)
        # The screen holds no pixels: no cache, only the painter and its picture.
        for name in ('report_panel_cache','report_qr_cache','report_progress_cache'):
            self.assertNotIn(name,self.symbols)
        self.assertIn('report_paint_frame',self.symbols)
        self.assertEqual(self.symbol_sizes['report_frame_picture'],24)
        self.assertNotIn('qr',self.symbols)
        self.assertEqual(self.symbol_sizes['report_link_memory'],4)

    def test_loading_progress_uses_a_small_retained_cache(self):
        """The loading pass publishes the painter; two painted frames count as presented."""
        painters=[];backgrounds=[];shown=[0]
        self.h.stub(self.symbols['x70_screen_cache_paint'],
            lambda c:painters.append(c.arg(0)) or 0,label='observe the painter published with the pass')
        self.h.stub(self.symbols['x70_screen_cache_painter_shown'],lambda c:shown[0],
            label='whether the completed frame was painted')
        self.h.stub(self.symbols['x70_osd_image_in_group'],
            lambda c:backgrounds.append(tuple(c.arg(i) for i in range(9))) or 0,
            label='observe the opaque backdrop')
        self.h.stub(self.symbols['x70_canvas_help_bar'],0,label='isolated footer submission; native footer covered by walkthrough')
        self.call('report_ui_loading')
        self.call('draw')
        # The pass publishes one painter (its ARM entry, so not the symbol's own address).
        self.assertEqual(len(painters),1);self.assertTrue(painters[0])
        self.assertEqual(self.h.read(self.symbols['report_visible'],4),struct.pack('<I',1))
        self.assertEqual(self.h.read(self.symbols['report_loading'],4),struct.pack('<I',1))
        self.assertEqual(backgrounds[0][1:3],(0,0))
        self.assertEqual(backgrounds[0][5:9],(2,2,720,480))
        # A completed frame that was not painted presents nothing.
        self.call('frame_complete')
        self.assertEqual(self.h.read(self.symbols['report_loading_frames'],4),bytes(4))
        shown[0]=1
        self.call('frame_complete')
        self.assertEqual(self.h.read(self.symbols['report_loading_frames'],4),bytes(4))
        # What the painter records for a whole frame (tests/paint_check.c checks its pixels).
        def painted():
            for name in ('revision','progress_revision'):
                self.h.replace_payload(self.symbols['painted_'+name],self.h.read(self.symbols['picture_'+name],4),
                                       reason='selected-entry frame painted at the published '+name)
            self.h.replace_payload(self.symbols['painted_fill'],self.h.read(self.symbols['report_frame_picture']+20,4),
                                   reason='selected-entry painted progress fill')
        painted()
        self.call('frame_complete')
        self.assertEqual(self.h.read(self.symbols['report_loading_frames'],4),struct.pack('<I',1))
        self.assertEqual(self.h.read(self.symbols['report_loading_presented'],4),bytes(4))
        self.call('frame_complete')
        self.assertEqual(self.h.read(self.symbols['report_loading_frames'],4),struct.pack('<I',2))
        self.assertEqual(self.h.read(self.symbols['report_loading_presented'],4),struct.pack('<I',1))
        self.h.replace_payload(self.symbols['report_total_bytes'],struct.pack('<I',1000),
                               reason='selected-entry archive total fixture')
        self.h.replace_payload(self.symbols['report_bytes'],struct.pack('<I',500),
                               reason='selected-entry completed write fixture')
        self.call('report_ui_progress')
        self.assertEqual(self.h.read(self.symbols['report_progress_fill'],4),struct.pack('<I',160))
        self.call('draw')
        self.assertEqual(self.h.read(self.symbols['report_frame_picture']+20,4),struct.pack('<I',160))
        # A frame that is not 720 x 480 is not written, and the report says so.
        pixels=self.h.alloc(64*4);self.h.write(pixels,b'\x5a'*(64*4))
        small=self.h.alloc(16);self.h.write(small,struct.pack('<4I',pixels,8,8,8))
        self.call('report_paint_frame',small)
        self.assertEqual(self.h.read(pixels,64*4),b'\x5a'*(64*4))
        self.assertEqual(self.h.read(self.symbols['report_error'],4),struct.pack('<i',-95))
        self.assertEqual(self.h.read(self.symbols['report_paint_refused'],4),struct.pack('<I',1))

    def test_completion_at_sleep_boundary_uses_a_short_poll(self):
        timeouts=[]
        def complete_without_waking(context):
            timeouts.append(context.arg(0))
            context.write(self.symbols['io_status'],struct.pack('<i',0))
            context.write(self.symbols['io_value'],struct.pack('<i',0))
            context.write(self.symbols['io_pending'],struct.pack('<i',0))
            return -50
        self.h.replace_payload(self.symbols['io_pending'],struct.pack('<i',1),
                               reason='pending asynchronous storage request')
        self.h.stub(self.symbols['kernel_timed_sleep_task'],complete_without_waking,
                    label='completion arrives at the sleep boundary without waking the worker')
        self.assertEqual(self.call('wait_for',0),0)
        self.assertEqual(timeouts,[10])
        self.assertEqual(self.h.read(self.symbols['io_fault'],4),bytes(4))

    def render_report(self):
        """The screen for the QR the camera encoded. The painter's own pixels are checked on the
        host (tests/paint_check.c) and on the built image by the bug-report guides."""
        import numpy as np
        self.assertTrue(struct.unpack('<I',self.h.read(self.symbols['qr_pixels'],4))[0])
        image=np.zeros((480,720,3),dtype=np.uint8)
        image[24:432,:240]=panel_reference(self.h.read,self.symbols,True)
        image[:,240:]=qr_reference(self.h.read,self.symbols)
        return Image.fromarray(image)

    def test_foreground_publishes_retained_content_and_exit_hint_revisions(self):
        """Each visible pass publishes the one painter; only a changed exit hint moves the revision."""
        painters=[]
        self.h.stub(self.symbols['x70_osd_image_in_group'],0,label='opaque foreground backdrop; revision assertions follow')
        self.h.stub(self.symbols['x70_canvas_help_bar'],0,label='isolated footer submission; native footer covered by walkthrough')
        self.h.stub(self.symbols['x70_screen_cache_paint'],lambda c:painters.append(c.arg(0)) or 0,
            label='painter publication boundary')
        self.h.stub(self.symbols['report_usb_disables_on_exit'],0,label='declared existing USB debug preference')
        self.h.replace_payload(self.symbols['report_visible'],struct.pack('<I',1),reason='selected-entry visible panel')
        revision=lambda:struct.unpack('<I',self.h.read(self.symbols['picture_revision'],4))[0]
        hint=lambda:struct.unpack('<I',self.h.read(self.symbols['report_frame_picture']+16,4))[0]
        self.call('draw');first=revision();self.call('draw')
        self.assertEqual((revision(),hint()),(first,0))
        self.h.unstub(self.symbols['report_usb_disables_on_exit'])
        self.h.stub(self.symbols['report_usb_disables_on_exit'],1,label='declared changed exit hint')
        self.call('draw')
        self.assertEqual((revision(),hint()),(first+1,1))
        self.assertEqual(len(painters),3);self.assertEqual(len(set(painters)),1)
        self.h.replace_payload(self.symbols['report_visible'],struct.pack('<I',0),reason='selected-entry hidden panel')
        self.call('draw')
        self.assertEqual(len(painters),3)

    def test_pending_report_caches_keep_an_opaque_full_screen_backdrop(self):
        """The painter writes over stock's own opaque screen; this checks draw ordering, not LCD timing."""
        events=[];allocations=[]
        def record_image(context):
            arguments=tuple(context.arg(i) for i in range(9))
            pixels=struct.unpack('<4I',context.read(arguments[3],16))
            events.append(('image',arguments,pixels))
            return 0
        self.h.stub(self.symbols['x70_screen_cache_paint'],lambda c:events.append(('painter',c.arg(0))) or 0,
                    label='observe the painter publication after the native foreground draw')
        self.h.stub(self.symbols['x70_canvas_help_bar'],lambda c:events.append(('bar',)) or 0,
                    label='observe the footer submission')
        self.h.stub(self.symbols['x70_osd_image_in_group'],record_image,
                    label='record native image bounds and tile alpha')
        self.h.unstub(self.symbols['graphics_allocate_locked'])
        self.h.stub(self.symbols['graphics_allocate_locked'],
                    lambda c:allocations.append((c.arg(0),c.arg(1))) or 0,
                    label='observe forbidden framebuffer allocation during foreground draw')
        object_allocations=[]
        self.h.stub(self.symbols['malloc'],lambda c:object_allocations.append(c.arg(0)) or 0,
                    label='observe forbidden object heap allocation during foreground draw')

        def assert_backdrop(side):
            events.clear()
            self.call('draw')
            kinds=[event[0] for event in events]
            self.assertEqual(kinds,['image','bar','image','painter'])
            _,arguments,pixels=events[0]
            self.assertEqual((arguments[1:3],arguments[4:9]),((0,0),(2,2,2,720,480)))
            self.assertEqual(pixels,(0x000000ff,)*4)
            # The ground beside the panel is drawn after the bar, so it covers the bar there.
            _,arguments,pixels=events[2]
            self.assertEqual((arguments[1:3],arguments[4:9]),((240,0),(2,2,2,480,480)))
            self.assertEqual(pixels,(side,)*4)
            self.assertTrue(events[3][1])
            self.assertEqual((allocations,object_allocations),([],[]))

        self.call('report_ui_loading')
        self.assertEqual(self.h.read(self.symbols['report_loading'],4),struct.pack('<I',1))
        assert_backdrop(0x000000ff)

        self.h.replace_payload(self.symbols['report_phase'],struct.pack('<I',5),
                               reason='selected-entry failed report allocation fixture')
        self.h.replace_payload(self.symbols['report_error'],struct.pack('<i',-12),
                               reason='selected-entry spare allocation failure')
        self.call('report_ui_ready')
        self.assertEqual(self.h.read(self.symbols['report_visible'],4),struct.pack('<I',1))
        self.assertEqual(self.h.read(self.symbols['report_loading'],4),bytes(4))
        assert_backdrop(0x000000ff)

    def test_raster_hook_refuses_overflow_and_forwards_stock_text(self):
        stock=[]
        self.h.stub(self.symbols['ov48b_render_object_text'],lambda c:stock.append(c.arg(0)) or 7,label='observe unchanged stock text delegation')
        obj=bytearray(0xd4);address=self.h.alloc(len(obj));self.h.write(address,obj)
        self.assertEqual(self.call('x70_osd_rasterize',address),7)
        self.assertEqual(stock,[address])
        struct.pack_into('<II',obj,8,self.symbols['raster_identity'],self.symbols['fujimod_brand_raster'])
        struct.pack_into('<I',obj,0x14,1)
        struct.pack_into('<3H',obj,0x24,65535,65535,65535)
        self.h.write(address,obj)
        self.assertEqual(self.call('x70_osd_rasterize',address),0)
        self.assertEqual(stock,[address])

    def hold_link_memory(self):
        # struct report_link_memory (link_memory.h): qr, scratch, url, inline_bytes, json, link.
        qr=3918;address=self.h.alloc(0x8000)
        self.h.replace_payload(self.symbols['report_link_memory'],struct.pack('<I',address),
                               reason='selected-entry leased link memory fixture')
        self.h.replace_payload(self.symbols['report_url'],struct.pack('<I',address+2*qr),
                               reason='selected-entry leased link memory fixture')
        return address+2*qr+4096
    def report_url(self):
        address=struct.unpack('<I',self.h.read(self.symbols['report_url'],4))[0]
        return self.h.read(address,4096).split(b'\0')[0].decode()
    def test_qr_success_and_no_card_panel(self):
        import zxingcpp
        inline=self.hold_link_memory()
        self.h.replace_payload(self.symbols['report_phase'],struct.pack('<I',4),reason='selected-entry completed-report fixture')
        self.h.replace_payload(self.symbols['report_bytes'],struct.pack('<I',2048),reason='selected-entry archive size')
        self.h.replace_payload(self.symbols['report_path'],b'A:\\FUJIMOD\\REPORTS\\R1234567.TAR\0',reason='selected-entry archive path fixture')
        self.call('report_ui_ready',limit=100_000_000)
        url=self.report_url()
        self.assertTrue(url.startswith('https://fujimod.com/bug#?report='))
        from urllib.parse import parse_qs,urlparse
        import base64,json
        encoded=parse_qs(urlparse(url).fragment.lstrip('?'))['report'][0]
        link=json.loads(base64.urlsafe_b64decode(encoded+'='*(-len(encoded)%4)))
        self.assertEqual(link['v'],1);self.assertEqual(link['n'],2048)
        self.assertEqual(link['r'],'1234567')
        self.assertEqual(len(link['b']),8)
        self.assertLess(len(url),190)
        self.assertNotIn(b'\n',base64.urlsafe_b64decode(encoded+'='*(-len(encoded)%4)))
        self.assertNotIn('a',link)
        image=self.render_report()
        (MOD/'out/tests').mkdir(parents=True,exist_ok=True)
        image.save(MOD/'out/tests/native-panel.png')
        barcode=zxingcpp.read_barcode(image)
        self.assertIsNotNone(barcode);self.assertEqual(barcode.text,url)
        # Small complete TARs carry their bytes in the same typed URL descriptor.
        archive=bytes(1024)  # Valid empty TAR: two zero end blocks.
        self.h.replace_payload(self.symbols['report_bytes'],struct.pack('<I',len(archive)),reason='selected-entry inline archive size')
        self.h.write(inline,archive)
        self.call('report_ui_ready',limit=500_000_000)
        inline_url=self.report_url()
        encoded=parse_qs(urlparse(inline_url).fragment.lstrip('?'))['report'][0]
        inline_link=json.loads(base64.urlsafe_b64decode(encoded+'='*(-len(encoded)%4)))
        encoded_archive=inline_link['a']
        self.assertEqual(base64.urlsafe_b64decode(encoded_archive+'='*(-len(encoded_archive)%4)),archive)
        self.h.replace_payload(self.symbols['report_phase'],struct.pack('<I',5),reason='selected-entry failed-report fixture')
        self.h.replace_payload(self.symbols['report_error'],struct.pack('<i',-19),reason='selected-entry no-card fixture')
        self.call('report_ui_ready',limit=10_000_000)
        self.assertEqual(self.h.read(self.symbols['qr_pixels'],4),bytes(4))
