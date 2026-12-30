"""Execute the linked mod and verified stock table generator on the Rust CPU.

The isolated setting tests substitute only the stock Apply boundary; full
native input, capture and playback belong to the illustrated walkthrough.
"""
from pathlib import Path
import json
import struct
import unittest
from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture


class JPEGMaxTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('jpeg-max')
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name:s['st_value'] for s in
                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def setUp(self):
        self.f = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'))
        self.s = self.symbols
        self.assertEqual(self.f.get(self.s['jpeg_max_status']), 0)
        self.applied = []
        self.enabled_during_stock = []
        def stock_apply(context):
            key = context.arg(1)
            self.applied.append((context.arg(0), key))
            # Stock Apply reads its value back through the current gate,
            # which reports the extension only while this flag is set.
            self.enabled_during_stock.append(
                struct.unpack('<I', context.read(self.s['jpeg_max_enabled'], 4))[0])
            # Explicit stock Apply substitution, not a UI/capture completion.
            if key<4:
                context.write(self.s['ui_input_settings']+0x60, struct.pack('<I',1 if key in (0,2) else 0))
            context.write(self.s['ui_input_settings']+0x6c, struct.pack('<I',2 if key in (2,3) else 1 if key==4 else 0))
            return 0
        self.f.h.stub(self.s['x70_settings_apply_stock'], stock_apply,
            label='Isolated stock quality Apply sink; walkthrough runs real stock controller')

    def call(self, name, *args):
        return self.f.call(self.s[name], args)

    def enable(self):
        self.call('ui_apply_setting', 400, 6)
        self.assertEqual(self.applied[-1], (400,0))
        self.assertEqual(self.call('ui_setting_current_value', 400), 6)

    def enable_raw(self):
        self.call('ui_apply_setting', 400, 7)
        self.assertEqual(self.applied[-1], (400,2))
        self.assertEqual(self.call('ui_setting_current_value', 400), 7)

    def channel(self, *, kind=1, width=4896, attempts=10, enabled=1):
        request = self.f.h.alloc(0x140)
        channel = request+0xa0
        for offset,value in ((4,attempts),(8,1),(12,kind),(0xa0,width),(0xa4,3264),(0xc4,enabled)):
            self.f.put(request+offset, value & 0xffffffff)
        self.f.put(self.s['metadata_request_state']+0x28, request)
        return request,channel

    def tables(self, channel, quality=31, option=1, alternate=0):
        self.call('metadata_prepare_tables', channel, quality, option, alternate)
        return b''.join(self.f.h.read(self.s[name],64) for name in
                       ('metadata_primary_table','metadata_secondary_table'))

    def test_native_tables_retain_every_stock_record(self):
        node=self.s['ui_jpeg_quality_menu_node']
        children=self.f.get(node+0x18); records=self.f.get(node+0x1c)
        self.assertEqual(struct.unpack('<16I', self.f.h.read(children,64)),
            (0,0,1,0,2,0,3,0,4,0,6,0,7,0,0x7ffffffe,0))
        self.assertEqual(self.f.h.read(records,160),self.f.h.read(self.s['ui_jpeg_quality_records'],160))
        self.assertEqual(self.f.get(records+160),self.s['jpeg_max_label'])
        self.assertEqual(self.f.get(records+164),self.s['jpeg_max_label'])
        self.assertEqual(self.f.get(self.s['ui_jpeg_quality_fn_node']+0x18),children)
        q=self.s['ui_jpeg_quality_q_node']
        self.assertEqual(self.f.get(q+0x18),children)
        q_records=self.f.get(q+0x1c)
        self.assertEqual(self.f.h.read(q_records,160),self.f.h.read(self.s['ui_jpeg_quality_q_records'],160))
        self.assertEqual(self.f.get(records+180),self.s['jpeg_ultra_fine_sidebar'])
        self.assertEqual(self.f.get(records+184),self.s['jpeg_max_label'])
        self.assertEqual(self.f.get(q_records+160),self.s['jpeg_ultra_fine_q'])
        self.assertEqual(self.f.get(records+192),self.s['jpeg_max_raw_label'])
        self.assertEqual(self.f.get(records+196),self.s['jpeg_max_raw_label'])
        self.assertEqual(self.f.get(records+212),self.s['jpeg_ultra_fine_raw_sidebar'])
        self.assertEqual(self.f.get(records+216),self.s['jpeg_max_raw_label'])
        self.assertEqual(self.f.get(q_records+192),self.s['jpeg_ultra_fine_raw_q'])
        for name, width, height in (('jpeg_ultra_fine_sidebar',36,36),
                                   ('jpeg_ultra_fine_q',80,48),
                                   ('jpeg_ultra_fine_raw_sidebar',36,36),
                                   ('jpeg_ultra_fine_raw_q',80,48)):
            resource = self.s[name]
            self.assertEqual(self.call('ov48b_bitmap_width',resource),width)
            self.assertEqual(self.call('ov48b_bitmap_height',resource),height)
            self.assertEqual(self.call('ov48b_bitmap_kind',resource),1)

    def test_max_never_stores_extra_key_in_stock_setting_and_stock_choices_clear_it(self):
        for key in range(5):
            self.enable()
            self.call('ui_apply_setting',400,key)
            self.assertEqual(self.f.get(self.s['jpeg_max_enabled']),0)
            self.assertEqual(self.applied[-1],(400,key))
            self.assertEqual(self.f.get(self.s['jpeg_max_value']),key)
        self.assertTrue(all(key<5 for _,key in self.applied))

    def test_ultra_fine_raw_applies_stock_fine_raw_and_is_a_distinct_extension_choice(self):
        self.enable_raw()
        settings=self.s['ui_input_settings']
        self.assertEqual(self.f.get(settings+0x60),1)
        self.assertEqual(self.f.get(settings+0x6c),2)
        self.assertEqual(self.f.get(self.s['jpeg_max_enabled']),1)
        self.assertEqual(self.f.get(self.s['jpeg_max_value']),7)
        self.assertTrue(self.call('FM_StillJpeg_ultrafineSelected'))
        self.call('ui_apply_setting',400,2)
        self.assertEqual(self.applied[-1],(400,2))
        self.assertEqual(self.f.get(self.s['jpeg_max_enabled']),0)
        self.assertEqual(self.f.get(self.s['jpeg_max_value']),2)

    def test_choosing_an_active_extension_again_keeps_stock_fine_underneath(self):
        settings=self.s['ui_input_settings']
        for key, stock, raw in ((6,0,0),(6,0,0),(7,2,2),(7,2,2),(6,0,0)):
            self.call('ui_apply_setting',400,key)
            self.assertEqual(self.applied[-1],(400,stock))
            # The stock read-back must see stock FINE (or FINE+RAW), not the
            # extension key that stock maps to NORMAL.
            self.assertEqual(self.enabled_during_stock[-1],0)
            self.assertEqual(self.f.get(self.s['jpeg_max_enabled']),1)
            self.assertEqual(self.f.get(self.s['jpeg_max_value']),key)
            self.assertEqual((self.f.get(settings+0x60),self.f.get(settings+0x6c)),(1,raw))
            self.assertEqual(self.call('ui_setting_current_value',400),key)

    def test_stock_aggregate_availability_key_is_not_a_max_choice(self):
        # Stock SHOOTING MENU (5,0x3d) asks (400,5). Reusing key 5
        # recursively called MAX status -> FINE -> parent -> MAX status.
        parent=self.call('ui_setting_availability',5,0x3d)
        aggregate=self.call('ui_setting_availability',400,5)
        self.assertEqual(parent,aggregate)
        self.assertIn(parent,(0,1,2,3))
        self.assertEqual(self.call('ui_setting_availability',400,6),
                         self.call('ui_setting_availability',400,0))
        self.assertEqual(self.call('ui_setting_availability',400,7),
                         self.call('ui_setting_availability',400,2))

    def native_preview(self,q=False):
        node=self.f.h.alloc(0x24)
        self.f.put(node,0xad if q else 1)
        self.f.put(node+8,5 if q else 400)
        if q:
            child=self.f.h.alloc(0x24);self.f.put(child+8,400)
            children=self.f.h.alloc(16,data=struct.pack('<4I',0x3d,child,0x7ffffffe,0))
            self.f.put(node+0x18,children)
        self.f.put(self.s['menu_cursor'],node)
        self.f.put(self.s['menu_cursor']+8,0)
        self.f.put(self.s['menu_cursor']+0x1368,1)
        if not getattr(self,'_input_stub',False):
            self.f.h.stub(self.s['ui_input_swap_state'],0,
                label='Isolated stock input-image copy boundary; native walkthrough verifies actual restore')
            self._input_stub=True

    def test_menu_and_q_cancel_restore_the_external_flag_and_accept_keeps_it(self):
        for q in (False,True):
            for accepted in (False,True):
                with self.subTest(q=q,accepted=accepted):
                    self.f.put(self.s['menu_cursor']+0x1368,0)
                    self.call('ui_apply_setting',400,0)
                    self.native_preview(q)
                    self.enable()
                    self.call('ui_menu_update_input_state',2,0xad if q else 1,
                              0x1f if accepted else 0x1c,5 if q else 400)
                    self.assertEqual(self.f.get(self.s['jpeg_max_enabled']),int(accepted))
                    self.assertEqual(self.f.get(self.s['jpeg_max_value']),6 if accepted else 0)

    def test_preview_snapshot_survives_multiple_choices_and_restores_max(self):
        self.enable()
        self.native_preview()
        self.call('ui_apply_setting',400,1)
        self.call('ui_apply_setting',400,2)
        self.assertEqual(self.f.get(self.s['jpeg_max_enabled']),0)
        self.call('ui_menu_update_input_state',2,1,0x1c,400)
        self.assertEqual(self.f.get(self.s['jpeg_max_enabled']),1)
        self.assertEqual(self.f.get(self.s['jpeg_max_value']),6)

    def test_settings_writer_never_captures_a_menu_or_q_preview(self):
        def encoded():
            file=self.s['x70_stock_choice_settings']
            output=self.f.h.alloc(2048)
            writer=self.f.h.alloc(36,data=struct.pack('<9I',output,2048,0,0,1,0,0,0,0))
            self.assertEqual(self.f.call(self.f.get(file+12),(writer,)),0)
            length=self.call('x70_json_finish',writer)
            return json.loads(self.f.h.read(output,length))
        for q in (False,True):
            self.f.put(self.s['menu_cursor']+0x1368,0)
            self.enable()
            committed=encoded()
            self.native_preview(q)
            self.call('ui_apply_setting',400,1)
            self.assertEqual(encoded(),committed)
            self.call('ui_menu_update_input_state',2,0xad if q else 1,0x1c,5 if q else 400)
            self.assertEqual(encoded(),committed)
            self.native_preview(q)
            self.call('ui_apply_setting',400,1)
            self.call('ui_menu_update_input_state',2,0xad if q else 1,0x1f,5 if q else 400)
            self.assertEqual(encoded()['current']['values'],[{'setting':'image_quality'}])

    def test_foreground_hook_targets_the_main_size_call_not_the_preview_call(self):
        manifest=modtest.load_manifest(self.build)
        hooks=[word for word in manifest['words'] if word['name']=='jpeg_current_output_allocation']
        self.assertEqual([int(word['address'],16) for word in hooks],[0x1198364])
        # The main branch opens mode 10; the later call at 0x11983a8 opens
        # mode 12. The nonmatching C lists these branches in reverse order.
        self.assertEqual(self.f.get(0x1198388),0xe3a0200a)
        self.assertEqual(self.f.get(0x11983cc),0xe3a0200c)

    def allocation_records(self, entries):
        address=self.s['record_group_object_records']
        data=b''.join(struct.pack('<hHIIhH7I',frame,0,0x22,mode,code,0,
            0,base,size,0,0,0,1<<21) for frame,mode,code,base,size in entries)
        self.f.h.write(address,data+bytes(44))

    def test_output_allocation_changes_only_ultra_primary_output_records(self):
        state=self.f.h.alloc(0x2b00)
        context=self.f.h.alloc(0x80)
        self.f.put(context,state)
        self.f.put(state+0x510,1)
        self.f.put(state+0x4f4,1)
        for key in (0,1,2,3,4,6,7):
            self.call('ui_apply_setting',400,key)
            for operation,variant in ((0x22,10),(0x22,11),(0x22,12),(0x21,10)):
                stock=self.call('record_background_operation_memory_size',context,operation,variant)
                actual=self.call('jpeg_output_allocation',context,operation,variant)
                expected=33786368 if key in (6,7) and operation==0x22 and variant in (10,11) else stock
                self.assertEqual(actual,expected,(key,operation,variant))
            stock=self.call('conversion_lookup_buffer_size',0,1,1)
            actual=self.call('jpeg_current_output_allocation',0,1,1)
            self.assertEqual(actual,33786368 if key in (6,7) else stock)

        self.f.put(state+0x610,1)
        self.assertEqual(self.call('jpeg_output_allocation',context,0x22,10),0)

    def test_output_bound_tracks_each_owned_burst_allocation_and_preserves_neighbors(self):
        allocation=33786368; output=(allocation-0x120c0-64)&~7
        self.allocation_records(((1,10,1,0x50000000,allocation),
                                 (2,11,17,0x53000000,allocation)))
        self.assertEqual(self.call('jpeg_owned_output_capacity',0x500120c0),output)
        self.assertEqual(self.call('jpeg_owned_output_capacity',0x130120c0),output)
        self.assertEqual(self.call('jpeg_owned_output_capacity',0x52000000),(33786368-32*1024*1024-64)&~7)
        self.assertEqual(self.call('jpeg_owned_output_capacity',0x55400000),0)
        self.enable();request,channel=self.channel()
        encoder=self.f.h.alloc(0x20);target=self.f.h.alloc(4)
        self.f.put(request+0x10,encoder);self.f.put(request+0x14,target)
        self.f.put(channel+0xc,0x500120c0)
        self.f.put(channel+0x10,12000000);self.f.put(channel+0x14,10800000)
        before=self.f.h.read(self.s['record_group_object_records'],132)
        self.assertEqual(self.tables(channel),bytes([1])*128)
        self.assertEqual(self.f.get(channel+0x10),output)
        self.assertEqual(self.f.get(channel+0x14),output)
        self.assertEqual(self.f.get(encoder+4),output*9//10)
        self.assertEqual(self.f.get(target),(output*9//10)*95//100)
        self.assertEqual(self.f.h.read(self.s['record_group_object_records'],132),before)
        # A whole-file ceiling also clamps a larger preexisting request.
        self.f.put(channel+0x10,output+4096)
        self.call('jpeg_prepare_output_bound',request,output)
        self.assertEqual(self.f.get(channel+0x10),output)
        self.assertEqual(self.f.get(channel+0x14),output)
        self.f.put(request+8,2)
        from emulator.firmwares.x70_110.jpeg_quantization import table_bytes
        self.assertEqual(self.tables(channel,23),table_bytes(23))
        # Release/reuse is identified by the live copied descriptor, never a
        # previous destination or a session-wide scratch buffer.
        self.allocation_records(((2,11,17,0x53000000,allocation),))
        self.assertEqual(self.call('jpeg_owned_output_capacity',0x500120c0),0)
        self.assertEqual(self.call('jpeg_owned_output_capacity',0x530120c0),output)

    def test_only_owned_primary_output_receives_ultra_fine_tables(self):
        from emulator.firmwares.x70_110.jpeg_quantization import table_bytes
        self.enable_raw()
        self.allocation_records(((1,10,1,0x50000000,33786368),))
        _,preview=self.channel(kind=1,width=1920)
        self.f.put(preview+0xc,0x57000000)
        self.assertEqual(self.tables(preview,31),table_bytes(31))
        _,primary=self.channel(kind=1,width=2496)
        self.f.put(primary+0xc,0x500120c0)
        self.assertEqual(self.tables(primary,31),bytes([1])*128)

    def test_output_bound_rejects_ambiguous_and_out_of_dram_records(self):
        self.allocation_records(((1,10,1,0x50000000,33786368),
                                 (2,11,17,0x50000000,33786368)))
        self.assertEqual(self.call('jpeg_owned_output_capacity',0x500120c0),0)
        self.allocation_records(((1,10,1,0x5ff00000,33786368),))
        self.assertEqual(self.call('jpeg_owned_output_capacity',0x5ff120c0),0)
        self.allocation_records(((1,12,1,0x50000000,33786368),))
        self.assertEqual(self.call('jpeg_owned_output_capacity',0x500120c0),0)
        self.allocation_records(())
        self.assertEqual(self.call('jpeg_owned_output_capacity',0x500120c0),0)

    def test_fine_normal_and_raw_formats_retain_the_stock_output_bound(self):
        self.allocation_records(((1,10,1,0x50000000,33786368),))
        for key in (0,1,2,3,4):
            self.call('ui_apply_setting',400,key)
            request,channel=self.channel()
            self.f.put(channel+0xc,0x500120c0)
            self.f.put(channel+0x10,12000000)
            self.f.put(channel+0x14,10800000)
            self.tables(channel)
            self.assertEqual(self.f.get(channel+0x10),12000000)
            self.assertEqual(self.f.get(channel+0x14),10800000)

    def test_actual_capacity_error_keeps_the_stock_retry_instead_of_failing_the_shot(self):
        self.enable();request,channel=self.channel()
        self.f.put(channel+0x10,33786368)
        self.f.put(channel+0x14,33786368)
        self.f.put(channel+0x18,0)
        self.f.put(channel+0x1c,2)
        retries=[]
        def submit(context):
            retries.append(context.arg(0));return 0
        self.f.h.stub(self.s['metadata_submit_compression'],submit,
            label='Explicit next encoder-submission boundary after real stock retry decision')
        self.assertEqual(self.call('metadata_retry_compression_result',request),1)
        self.assertEqual(retries,[request])
        self.assertEqual(self.f.get(request+8),2)
        self.assertEqual(self.f.get(request+0x2c),33786368)
        from emulator.firmwares.x70_110.jpeg_quantization import table_bytes
        self.assertEqual(self.tables(channel,23),table_bytes(23))

    def test_remaining_count_charges_one_cluster_rounded_raf_for_every_ultra_shot(self):
        self.enable()
        allocation_unit=[512]
        self.f.h.stub(self.s['system_get_property9'],lambda context: allocation_unit[0],
            label='Explicit filesystem allocation unit for native shot-count arithmetic')
        for cluster in (512,4096,32768):
            allocation_unit[0]=cluster
            extent=((33786368-1)//cluster+1)*cluster
            for capacity in (0,extent-1,extent,2*extent-1,2*extent,3*extent,9*extent+11,1<<35,1<<40):
                count=self.call('dcfu_calculate_record_capacity',0,0,capacity&0xffffffff,capacity>>32,
                    0,0,4896,3264,1,0,0,9999,0,0,0)
                self.assertEqual(count,min(capacity//extent,9999),(cluster,capacity))
            self.assertEqual(self.f.get(self.s['jpeg_remaining_extent']),extent)
        allocation_unit[0]=0
        self.assertEqual(self.call('jpeg_counted_extent',0,0,1,0,0,0,0,0,0),0)

    def test_raw_plus_jpeg_remaining_count_replaces_only_its_jpeg_extent(self):
        cluster=32768
        extent=((33786368-1)//cluster+1)*cluster
        auxiliary={1:24000000,2:26000000}
        self.f.h.stub(self.s['system_get_property9'],cluster,
            label='Declared FAT allocation unit')
        self.f.h.stub(self.s['dcfu_compute_auxiliary_buffer_extent'],
            lambda context: auxiliary[context.arg(0)],
            label='Original RAW extent boundary')
        capacity=8*1024*1024*1024
        for kind,raw_extent in ((3,auxiliary[1]),(4,auxiliary[2])):
            self.call('ui_apply_setting',400,2)
            stock=self.call('dcfu_calculate_record_capacity',kind,0,capacity&0xffffffff,capacity>>32,
                0,0,4896,3264,1,0,0,9999,0,0,0)
            self.enable_raw()
            count=self.call('dcfu_calculate_record_capacity',kind,0,capacity&0xffffffff,capacity>>32,
                0,0,4896,3264,1,0,0,9999,0,0,0)
            self.assertEqual(count,capacity//(extent+raw_extent))
            self.assertLess(count,stock)
            self.assertEqual(self.f.get(self.s['jpeg_remaining_extent']),extent)
        self.call('ui_apply_setting',400,0)
        hooks=[word for word in modtest.load_manifest(self.build)['words']
               if word['name']=='jpeg_counted_extent']
        self.assertEqual([int(word['address'],16) for word in hooks],
            [0x11ee0e0,0x11ee118,0x11ee1c0,0x11ee220])

    def test_stock_count_estimates_and_raw_branches_are_unchanged(self):
        calls=[]
        def extent(context):
            calls.append(tuple(context.arg(i) for i in range(9)))
            return 20000000 if context.arg(5) else 16000000
        self.f.h.stub(self.s['dcfu_calculate_property_extent'],extent,
            label='Original per-quality file-size estimate boundary')
        self.f.h.stub(self.s['dcfu_compute_auxiliary_buffer_extent'],34000000,
            label='Original RAW estimate boundary')
        self.f.h.stub(self.s['system_get_property9'],32768,label='Declared FAT allocation unit')
        for key in (0,1,2,3,4):
            self.call('ui_apply_setting',400,key)
            self.assertEqual(self.call('jpeg_counted_extent',1,2,3,4,0,1,0,0,0),20000000)
            self.assertEqual(calls[-1],(1,2,3,4,0,1,0,0,0))
        for kind in (1,2):
            capacity=8*1024*1024*1024
            arguments=(kind,0,capacity&0xffffffff,capacity>>32,
                0,0,4896,3264,1,0,0,9999,0,0,0)
            self.call('ui_apply_setting',400,0)
            stock=self.call('dcfu_calculate_record_capacity',*arguments)
            self.enable()
            self.assertEqual(self.call('dcfu_calculate_record_capacity',*arguments),stock)
        for kind,raw_extent in ((3,34000000),(4,34000000)):
            capacity=8*1024*1024*1024
            arguments=(kind,0,capacity&0xffffffff,capacity>>32,
                0,0,4896,3264,1,0,0,9999,0,0,0)
            self.call('ui_apply_setting',400,2)
            stock=self.call('dcfu_calculate_record_capacity',*arguments)
            self.enable_raw()
            extent=((33786368-1)//32768+1)*32768
            self.assertEqual(self.call('dcfu_calculate_record_capacity',*arguments),
                capacity//(extent+raw_extent))
            self.assertNotEqual(self.call('dcfu_calculate_record_capacity',*arguments),stock)
        hooks=[word for word in modtest.load_manifest(self.build)['words']
               if word['name']=='jpeg_counted_extent']
        self.assertEqual([int(word['address'],16) for word in hooks],
            [0x11ee0e0,0x11ee118,0x11ee1c0,0x11ee220])

    def test_overflow_retries_use_stock_tables_instead_of_repeating_all_ones(self):
        from emulator.firmwares.x70_110.jpeg_quantization import table_bytes
        self.enable(); request,channel=self.channel()
        self.allocation_records(((1,10,1,0x50000000,33786368),))
        self.f.put(channel+0xc,0x500120c0)
        self.assertEqual(self.tables(channel,31),bytes([1])*128)
        self.assertEqual(self.f.get(request+0x28),16)
        for attempt,scale in enumerate((45,66,97,143,211,255,312,462,684),2):
            self.f.put(request+8,attempt)
            self.assertEqual(self.tables(channel,scale),table_bytes(scale))
        self.assertEqual(self.f.get(self.s['jpeg_max_encodes']),1)
        self.assertEqual(self.f.get(channel+0x28),self.s['metadata_primary_table'])
        self.assertEqual(self.f.get(channel+0x2c),self.s['metadata_secondary_table'])

    def test_makernote_identity_preserves_stock_qualities_and_rejects_bad_bounds(self):
        # The MakerNote reader is called with the stock parser's validated byte count.
        tiff=self.f.h.alloc(512)
        state=self.f.h.alloc(0x100)
        parser=self.f.h.alloc(0x20)
        self.f.put(parser+0x14,state)
        self.f.put(state+0x34,512)
        self.f.put(state+0x54,tiff)
        for big in (False,True):
            self.f.h.write(state+0x5c,bytes([big]))
            endian='>' if big else '<'
            for name,expected in ((b'ULTRA  \0',6),(b'FINE   \0',0),(b'NORMAL \0',0)):
                self.f.h.write(tiff+16,struct.pack(endian+'HHHII',1,0x1000,2,8,64))
                self.f.h.write(tiff+64,name)
                self.f.h.write(state+0x71,b'\0')
                self.call('jpeg_parse_quality',tiff+16,tiff,parser,14)
                self.assertEqual(self.f.h.read(state+0x71,1),bytes([expected]))
            self.f.h.write(tiff+16,struct.pack(endian+'HHHII',1,0x1000,2,8,510))
            self.f.h.write(state+0x71,b'\0')
            self.call('jpeg_parse_quality',tiff+16,tiff,parser,14)
            self.assertEqual(self.f.h.read(state+0x71,1),b'\0')

    def test_playback_identity_follows_the_file_instead_of_the_shooting_setting(self):
        def decode(context):
            context.write(context.arg(0)+0x8c,struct.pack('<I',37))
            return 0
        self.f.h.stub(self.s['playback_decode_exif_metadata'],decode,
            label='Isolated EXIF-to-display boundary; native playback is checked by walkthroughs')
        source=self.f.h.alloc(0x20)
        destination=self.f.h.alloc(0x100)
        self.enable()
        for quality,active,display_class in ((6,1,1),(2,0,37),(3,0,37),(6,1,1)):
            self.f.h.write(source+0x18,bytes([quality]))
            self.call('jpeg_decode_metadata',destination,source)
            self.assertEqual(self.f.get(self.s['jpeg_ultra_fine_playback']),active)
            self.assertEqual(self.f.get(destination+0x8c),display_class)

    def set_playback_identity(self, ultra):
        if not hasattr(self,'_playback_source'):
            self.f.h.stub(self.s['playback_decode_exif_metadata'],0,
                label='Isolated parsed-file boundary for native artwork routing')
            self._playback_source=self.f.h.alloc(0x20)
            self._playback_destination=self.f.h.alloc(0x100)
        self.f.h.write(self._playback_source+0x18,bytes([6 if ultra else 2]))
        self.call('jpeg_decode_metadata',self._playback_destination,self._playback_source)

    def test_quality_artwork_retains_aperture_f_and_ordinary_fine(self):
        forwarded=[]
        def draw(context):
            forwarded.append(context.read(context.arg(0),0x5c))
            return 0
        self.f.h.stub(self.s['FM_StockDisplay_next'],draw,
            label='Native packet output sink; walkthroughs execute the full renderer')
        self.f.put(self.s['frame_policy']+0xce08,4)
        packet=self.f.h.alloc(0x5c)
        original=bytearray(0x5c)
        struct.pack_into('<I',original,12,5)
        struct.pack_into('<hhHHHH',original,16,231,323,0,0,60,30)
        for resource,ultra,expected in ((0xff000192,1,0xff000192),
                (0xff0001ab,0,0xff0001ab),
                (0xff0001ab,1,self.s['jpeg_ultra_fine_size_l'])):
            self.set_playback_identity(ultra)
            struct.pack_into('<I',original,4,resource)
            self.f.h.write(packet,bytes(original))
            self.call('jpeg_quality_packet',packet,0)
            result=bytearray(original);struct.pack_into('<I',result,4,expected)
            self.assertEqual(forwarded[-1],bytes(result))
            self.assertEqual(self.f.h.read(packet,0x5c),bytes(original))

    def test_fn_caption_uses_native_font_template_and_restores_catalog_offer(self):
        forwarded=[]
        def draw(context):
            forwarded.append((context.read(context.arg(0),0x5c),
                int.from_bytes(context.read(self.s['x70_resources_catalog_offer'],4),'little')))
            return 0
        self.f.h.stub(self.s['FM_StockDisplay_next'],draw,
            label='Native caption packet boundary; walkthrough checks rendered glyphs')
        packet=self.f.h.alloc(0x5c)
        original=bytearray(self.f.h.read(self.s['jpeg_quality_info_value'],0x5c))
        struct.pack_into('<I',original,4,self.s['jpeg_max_label'])
        struct.pack_into('<I',original,12,7)
        self.f.h.write(packet,bytes(original))
        self.call('jpeg_quality_packet',packet,0)
        expected=bytearray(original);struct.pack_into('<I',expected,4,0xc91)
        self.assertEqual(forwarded[0][0],bytes(expected))
        callback=forwarded[0][1]
        self.assertNotEqual(callback,0)
        text=self.f.call(callback,(0xc91,0))
        self.assertEqual(self.f.h.read(text,20),'ULTRAFINE\0'.encode('utf-16le'))
        self.assertEqual(self.f.call(callback,(0xc92,0)),0)
        self.assertEqual(self.f.h.read(self.f.call(callback,(0xc93,0)),28),
                         'ULTRAFINE+RAW\0'.encode('utf-16le'))
        self.assertEqual(self.f.get(self.s['x70_resources_catalog_offer']),0)
        self.assertEqual(self.f.h.read(packet,0x5c),bytes(original))

        raw_original=bytearray(original)
        struct.pack_into('<I',raw_original,4,self.s['jpeg_max_raw_label'])
        self.f.h.write(packet,bytes(raw_original))
        self.call('jpeg_quality_packet',packet,0)
        expected_raw=bytearray(raw_original);struct.pack_into('<I',expected_raw,4,0xc93)
        self.assertEqual(forwarded[-1][0],bytes(expected_raw))
        self.assertNotEqual(forwarded[-1][1],0)
        raw_text=self.f.call(forwarded[-1][1],(0xc93,0))
        self.assertEqual(self.f.h.read(raw_text,28),'ULTRAFINE+RAW\0'.encode('utf-16le'))
        self.assertEqual(self.f.get(self.s['x70_resources_catalog_offer']),0)
        self.assertEqual(self.f.h.read(packet,0x5c),bytes(raw_original))

    def test_unclassified_crop_gets_quality_in_the_native_info_value_slot(self):
        forwarded=[]
        def draw(context):
            forwarded.append(context.read(context.arg(0),0x5c))
            return 0
        self.f.h.stub(self.s['FM_StockDisplay_next'],draw,
            label='Native canvas output sink for information-slot routing')
        state=self.f.h.alloc(0x200)
        self.f.put(self.s['menu_session'],state)
        self.f.put(state+0xa8,0)
        self.f.put(self.s['frame_policy']+0xce08,4)
        self.set_playback_identity(True)
        packet=self.f.h.alloc(0x5c)
        original=bytearray(self.f.h.read(self.s['jpeg_quality_info_plate'],0x5c))
        self.f.h.write(packet,bytes(original))
        self.call('jpeg_quality_packet',packet,0)
        self.assertEqual(forwarded[0],bytes(original))
        self.assertEqual(struct.unpack_from('<I',forwarded[1],4)[0],self.s['jpeg_ultra_fine_message'])
        self.assertEqual(struct.unpack_from('<hh',forwarded[1],16),(231,323))
        self.assertEqual(forwarded[1][24:],self.f.h.read(self.s['jpeg_quality_info_value']+24,0x5c-24))
        self.assertEqual(self.f.h.read(packet,0x5c),bytes(original))
        forwarded.clear()
        self.set_playback_identity(False)
        self.call('jpeg_quality_packet',packet,0)
        self.assertEqual(forwarded,[bytes(original)])
        # Dimension classes 3..8 have stock's own QUAL value; ULTRAFINE
        # replaces that value's artwork instead of adding a second one.
        self.set_playback_identity(True)
        for kind in (3,5,6,8):
            with self.subTest(playback_kind=kind):
                self.f.put(state+0xa8,kind)
                self.assertEqual(self.info_plate_draws(forwarded,4),(bytes(original),[bytes(original)]))
        # The REC information screen (ov48b_draw_landscape_status_panel)
        # classifies IMAGE SIZE 0..11 and draws the (L) U badge itself;
        # menu_session is the playback context and reads 0 in REC.
        sizes=[]
        self.f.h.stub(self.s['fm_stock_overlay_setting_value_with_overrides'],lambda context: sizes[-1],
            label='Isolated stock IMAGE SIZE value read by the information screen')
        self.f.put(state+0xa8,0)
        self.enable()
        for size,added in ((0,False),(5,False),(11,False),(12,True)):
            with self.subTest(rec_size=size):
                sizes.append(size)
                plate,drawn=self.info_plate_draws(forwarded,3)
                self.assertEqual(drawn[0],plate)
                self.assertEqual(len(drawn),2 if added else 1)
                if added:
                    self.assertEqual(struct.unpack_from('<I',drawn[1],4)[0],self.s['jpeg_ultra_fine_message'])

    def info_plate_draws(self, forwarded, mode):
        forwarded.clear()
        self.f.put(self.s['frame_policy']+0xce08,mode)
        packet=self.f.h.alloc(0x5c)
        original=bytes(self.f.h.read(self.s['jpeg_quality_info_plate'],0x5c))
        self.f.h.write(packet,original)
        self.call('jpeg_quality_packet',packet,0)
        return original,list(forwarded)

    def test_fine_normal_thumbnail_secondary_remote_and_movie_tables_remain_stock(self):
        from emulator.firmwares.x70_110.jpeg_quantization import table_bytes, quant_table
        for enabled,kind,width,attempts,scale,alternate in (
            (False,1,4896,10,31,0),(False,1,4896,10,80,0),
            (True,0,160,10,31,0),(True,2,1920,10,31,0),
            (True,1,640,10,31,0),(True,1,4896,-10,31,0),
            (False,1,4896,10,31,1)):
            with self.subTest(enabled=enabled,kind=kind,width=width,attempts=attempts,alternate=alternate):
                self.call('ui_apply_setting',400,0)
                if enabled:
                    self.enable()
                self.f.put(self.s['ui_input_settings']+0x60,1)
                self.f.put(self.s['ui_input_settings']+0x6c,0)
                _,channel=self.channel(kind=kind,width=width,attempts=attempts)
                expected=table_bytes(scale) if not alternate else bytes(quant_table(scale).tolist()+quant_table(scale,chroma=True,alternate=True).tolist())
                self.assertEqual(self.tables(channel,scale,alternate=alternate),expected)

    def test_wrong_channel_and_disabled_channel_do_not_receive_max_tables(self):
        from emulator.firmwares.x70_110.jpeg_quantization import table_bytes
        self.enable(); _,other=self.channel()
        self.channel() # Active request belongs to a different channel.
        self.assertEqual(self.tables(other),table_bytes(31))
        self.f.put(other+0x24,0)
        self.assertEqual(self.tables(other,80),table_bytes(31))


if __name__=='__main__':
    unittest.main()
