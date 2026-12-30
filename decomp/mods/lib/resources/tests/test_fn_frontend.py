"""Presentation reads admit a declaration-owned Fn view without cursor writes."""
import unittest
import struct
from decomp.mods.lib.resources.tests import test_fn_declaration


class FnFrontendTests(test_fn_declaration.DeclaredFnTests):
    def test_native_caption_offer_survives_the_packet_call_and_later_stack_use(self):
        self.prepare_fn();self.open(0xa6)
        binding=self.call('x70_qfn_fn_active_binding')
        self.h.replace_payload(self.symbols['rendering'],struct.pack('<I',binding),
            reason='Owning native Fn draw scope for the retained caption lifetime regression')
        text=self.word(self.symbols['fn_fixture_label']+4)
        label=self.h.read(text,64).split(b'\0',1)[0].decode('ascii')
        expected=label.encode('utf-16le')+b'\0\0'
        offers=[]
        def retain(context):
            offers.append(context.u32(self.symbols['caption']))
            return 0
        self.h.stub(self.symbols['FM_StockDisplay_stock'],retain,
            label='Explicit native raster boundary retaining the offered caption address')
        packet=self.h.read(0x1c62218+92,92)
        self.call('FM_StockDisplay_draw',self.h.alloc(92,data=packet))
        self.assertEqual(len(offers),1)
        self.assertNotEqual(offers[0],0)
        self.assertEqual(self.h.read(offers[0],len(expected)),expected)
        self.assertEqual(self.call('fn_fixture_clobber_stack'),261120)
        self.assertEqual(self.h.read(offers[0],len(expected)),expected)

    def test_native_title_packet_uses_each_binding_label_only_during_owned_draw(self):
        self.prepare_fn();self.open(0xa6)
        binding=self.call('x70_qfn_fn_active_binding')
        # Use the actual title sprite offered by ov48_draw_option_panel_01b02214,
        # not a packet manufactured with the frontend's resource constant.
        packet=self.h.read(0x1c62218+92,92)
        self.assertEqual(struct.unpack_from('<I',packet,4)[0],0xd2d)
        argument=self.h.alloc(92,data=packet)
        offers=[]
        def raster(context):
            pointer=context.u32(self.symbols['caption'])
            words=[]
            if pointer:
                for index in range(129):
                    value=int.from_bytes(context.read(pointer+2*index,2),'little')
                    if not value:break
                    words.append(value)
            offers.append((context.read(context.arg(0),92),''.join(chr(value) for value in words)))
            return 0
        self.h.stub(self.symbols['FM_StockDisplay_stock'],raster,
            label='native title raster boundary; walkthrough executes original renderer')
        for label in ('ASPECT RATIO','SURROUND VIEW','SELECT CUSTOM SETTING'):
            text=self.h.alloc(len(label)+1,data=label.encode()+b'\0')
            self.h.replace_payload(self.symbols['fn_fixture_label']+4,struct.pack('<I',text),
                reason='consumer label resource for the shared native Fn title regression')
            self.call('x70_qfn_fn_frontend_prepare',binding)
            self.h.replace_payload(self.symbols['rendering'],struct.pack('<I',binding),
                reason='owning native Fn draw scope, matching draw_fn')
            self.call('FM_StockDisplay_draw',argument)
            self.assertEqual(offers[-1],(packet,label))
            self.assertEqual(self.word(self.symbols['caption']),0)
            self.assertEqual(self.call('x70_qfn_fn_catalog',0xd2d,0),0)
        self.h.replace_payload(self.symbols['rendering'],bytes(4),
            reason='outside the owning Fn draw, preserve stock title')
        self.call('FM_StockDisplay_draw',argument)
        self.assertEqual(offers[-1],(packet,''))
        self.assertEqual(self.h.read(argument,92),packet)

    def test_distinct_column_resource_uses_logical_keys_and_preserves_popup_q_names(self):
        self.call('fn_fixture_enable_columns',1)
        popup=self.call('x70_menu_item_node',self.owner)
        records=self.word(popup+28)
        original=self.h.read(records,4*32)
        q_names=self.h.read(self.symbols['fn_fixture_q_records'],4*32)
        self.prepare_fn()
        self.assertEqual(self.var('fn_fixture_column_calls'),4)
        self.assertEqual(struct.unpack('<4I',self.h.read(self.symbols['fn_fixture_column_keys'],16)),
            (0x7ffffffd,0,1,2))
        expected=(self.symbols['fn_fixture_blank'],0xff0003e2,0xff0003e3,self.symbols['fn_fixture_base'])
        for index,column in enumerate(expected):
            old=struct.unpack_from('<8I',original,index*32)
            new=struct.unpack('<8I',self.h.read(records+index*32,32))
            self.assertEqual(new[:5],old[:5])
            self.assertEqual(new[5:7],(column,old[1]))
            self.assertEqual(new[7],old[7])
        self.assertEqual(self.h.read(self.symbols['fn_fixture_q_records'],4*32),q_names)

    def test_stock_column_packet_is_exact_and_text_column_keeps_full_plate(self):
        self.call('fn_fixture_enable_columns',1)
        self.prepare_fn();self.open(0xa6)
        binding=self.call('x70_qfn_fn_active_binding')
        self.h.replace_payload(self.symbols['rendering'],struct.pack('<I',binding),
            reason='declared native Fn draw scope; physical proof executes stock rendering')
        records=self.word(self.symbols['x70_qfn_fn_view']+28)
        offers=[]
        def raster(context):
            pointer=context.u32(self.symbols['caption'])
            text=context.read(pointer,10).decode('utf-16le').split('\0')[0] if pointer else None
            offers.append((context.read(context.arg(0),92),text))
            return 0
        self.h.stub(self.symbols['FM_StockDisplay_stock'],raster,
            label='declared packet raster boundary; complete-copy proof runs the original body')
        packet=bytearray(self.h.read(0x1b5db80+45*92,92))
        struct.pack_into('<I',packet,4,self.word(records+32+20))
        self.call('FM_StockDisplay_draw',self.h.alloc(92,data=packet))
        self.assertEqual(offers[-1],(packet,None))
        for template,word in ((45,5),(7,6)):
            packet=bytearray(self.h.read(0x1b5db80+template*92,92))
            struct.pack_into('<I',packet,4,self.word(records+3*32+word*4))
            self.call('FM_StockDisplay_draw',self.h.alloc(92,data=packet))
        self.assertEqual([offer[1] for offer in offers],[None,'BASE','HIGH'])

    def test_caption_columns_reuse_the_existing_popup_resources(self):
        popup=self.call('x70_menu_item_node',self.owner)
        records=self.word(popup+28)
        original=self.h.read(records,4*32)
        self.prepare_fn()
        prepared=self.h.read(records,4*32)
        for index in range(4):
            old=struct.unpack_from('<8I',original,index*32)
            new=struct.unpack_from('<8I',prepared,index*32)
            self.assertEqual(new[:5],old[:5])
            self.assertEqual(new[5:7],(old[1],old[1]))
            self.assertEqual(new[7],old[7])
        self.assertEqual(self.word(self.symbols['x70_qfn_fn_view']+28),records)

    def test_fixed_native_icon_scales_as_a_sprite_inside_the_sidebar(self):
        self.prepare_fn();self.open(0xa6)
        binding=self.call('x70_qfn_fn_active_binding')
        self.h.replace_payload(self.symbols['rendering'],struct.pack('<I',binding),
            reason='Owning Fn draw scope for the fixed icon sidebar regression')
        records=self.word(self.symbols['x70_qfn_fn_view']+28)
        source=0x207 # Captured Toy Camera native glyph resource.
        for word in (5,6):
            self.h.replace_payload(records+32+word*4,struct.pack('<I',source),
                reason='One native language icon in the declared caption and sidebar')
        measurements=[]
        def measure(context):
            measurements.append((context.arg(0),context.arg(3),context.arg(4)))
            context.write(context.arg(5),struct.pack('<H',52))
            return 1
        self.h.stub(self.symbols['ov48b_maximum_text_width'],measure,
            label='Captured fixed native icon width: 52 pixels at 30x30 cells')
        offers=[]
        self.h.stub(self.symbols['FM_StockDisplay_stock'],
            lambda context: offers.append(context.read(context.arg(0),92)) or 0,
            label='Packet raster boundary; the single native guide verifies the pixels')
        for row in (7,45):
            packet=bytearray(self.h.read(0x1b5db80+row*92,92))
            struct.pack_into('<I',packet,4,source)
            self.call('FM_StockDisplay_draw',self.h.alloc(92,data=packet))
        self.assertEqual(measurements,[(source,30,30)])
        column=offers[-1]
        self.assertEqual(struct.unpack_from('<I',column,4)[0],source)
        self.assertEqual(struct.unpack_from('<i',column,12)[0],7)
        self.assertEqual(struct.unpack_from('<hh',column,16),(475,220))
        self.assertEqual(struct.unpack_from('<HHh',column,24),(0,0,0))
        self.assertEqual(struct.unpack_from('<HHiHH',column,48),(30,30,30,76,76))
        self.assertEqual(column[60:],packet[60:])

    def test_native_packet_offer_keeps_stock_geometry_and_native_glyphs(self):
        self.prepare_fn();self.open(0xa6)
        binding=self.call('x70_qfn_fn_active_binding')
        self.call('x70_qfn_fn_frontend_prepare',binding)
        self.h.replace_payload(self.symbols['rendering'],struct.pack('<I',binding),
            reason='declared UILIB Fn draw scope; physical proof executes the owning stock draw callback')
        records=self.word(self.symbols['x70_qfn_fn_view']+28)
        source=self.word(records+32+4) # LOW, after the hidden blank
        packet=bytearray(self.h.read(0x1b5db80+45*92,92))
        struct.pack_into('<I',packet,4,source)
        argument=self.h.alloc(92,data=packet)
        offers=[]
        def raster(context):
            text=context.u32(self.symbols['caption'])
            offers.append((context.read(context.arg(0),92),context.read(text,8)))
            return 0
        self.h.stub(self.symbols['FM_StockDisplay_stock'],raster,
            label='declared native packet raster boundary; full-board proof executes the original renderer')
        before=self.h.read(0xc90900,0x136c)
        self.call('FM_StockDisplay_draw',argument)
        expected=bytearray(packet);struct.pack_into('<I',expected,4,0x504)
        offered=offers[0][0]
        self.assertEqual(offers[0][1],'LOW\0'.encode('utf-16le'))
        self.assertEqual(struct.unpack_from('<i',offered,12)[0],7)
        self.assertEqual(struct.unpack_from('<H',offered,28)[0],0)
        self.assertEqual(struct.unpack_from('<H',offered,24)[0],520-5-struct.unpack_from('<h',packet,16)[0])
        self.assertEqual(struct.unpack_from('<HH',offered,48),
                         (self.call('ov48b_resource_cell_width',0x504),
                          self.call('ov48b_resource_cell_height',0x504)))
        # The text band uses the measured ruler edge; row position/height, palette,
        # clipping and the immutable caller's packet remain native.
        for start,end in ((0,12),(16,24),(26,28),(30,48),(56,92)):
            self.assertEqual(offered[start:end],expected[start:end])
        self.assertEqual(self.h.read(argument,92),packet)
        self.assertEqual(self.h.read(0xc90900,0x136c),before)
        self.assertEqual(self.word(self.symbols['caption']),0)

    def test_none_column_keeps_all_glyphs_at_normal_font_proportions(self):
        text=self.h.alloc(5,data=b'NONE\0')
        self.h.replace_payload(self.symbols['fn_fixture_base']+4,struct.pack('<I',text),
            reason='Four-letter declaration column matching the guideline NONE label')
        self.call('fn_fixture_enable_columns',1)
        self.prepare_fn();self.open(0xa6)
        binding=self.call('x70_qfn_fn_active_binding')
        self.h.replace_payload(self.symbols['rendering'],struct.pack('<I',binding),
            reason='Owning native Fn draw scope for the ruler font regression')
        records=self.word(self.symbols['x70_qfn_fn_view']+28)
        packet=bytearray(self.h.read(0x1b5db80+45*92,92))
        struct.pack_into('<I',packet,4,self.word(records+3*32+20))
        offers=[]
        def raster(context):
            glyphs=context.u32(self.symbols['caption'])
            offers.append((context.read(context.arg(0),92),context.read(glyphs,10)))
            return 0
        self.h.stub(self.symbols['FM_StockDisplay_stock'],raster,
            label='Native raster boundary; affected walkthrough checks the rendered NONE label')
        self.call('FM_StockDisplay_draw',self.h.alloc(92,data=packet))
        offered,glyphs=offers[0]
        self.assertEqual(glyphs,'NONE\0'.encode('utf-16le'))
        self.assertEqual(struct.unpack_from('<h',offered,28)[0],0)
        self.assertEqual(struct.unpack_from('<HH',offered,48),
                         (self.call('ov48b_resource_cell_width',0x504),
                          self.call('ov48b_resource_cell_height',0x504)))
        self.assertEqual(offered[56:60],packet[56:60])
        self.assertEqual(struct.unpack_from('<H',offered,24)[0],40)

    def test_widest_label_sets_background_selection_and_text_to_one_edge(self):
        self.call('fn_fixture_enable_columns',1)
        self.prepare_fn();self.open(0xa6)
        binding=self.call('x70_qfn_fn_active_binding')
        self.h.replace_payload(self.symbols['rendering'],struct.pack('<I',binding),
            reason='Owned Fn draw scope for shared ruler geometry regression')
        measured=[]
        widths={'':0,'NONE':82,'WIDEST':118}
        def measure(context):
            glyphs=context.u32(self.symbols['caption'])
            label=''
            if glyphs:
                for index in range(129):
                    value=int.from_bytes(context.read(glyphs+index*2,2),'little')
                    if not value:break
                    label+=chr(value)
            measured.append(label)
            context.write(context.arg(5),struct.pack('<H',widths[label]))
            return 1
        self.h.stub(self.symbols['ov48b_maximum_text_width'],measure,
            label='Native font measurement boundary; native walkthrough verifies actual widths')
        offers=[]
        self.h.stub(self.symbols['FM_StockDisplay_stock'],
            lambda context: offers.append(context.read(context.arg(0),92)) or 0,
            label='Native packet raster boundary for ruler tiles, selection plate and labels')
        edges=[]
        self.h.stub(self.symbols['ov48_draw_option_panel_01b02214'],
            lambda context: edges.append(context.u32(self.symbols['column_right'])) or 0,
            label='Stock panel boundary records the measured edge in its owning draw scope')
        records=self.word(self.symbols['x70_qfn_fn_view']+28)
        for label in ('NONE','WIDEST'):
            with self.subTest(label=label):
                text=self.h.alloc(len(label)+1,data=label.encode()+b'\0')
                self.h.replace_payload(self.symbols['fn_fixture_base']+4,struct.pack('<I',text),
                    reason='Explicit column label, including an offscreen widest choice')
                self.call('draw_fn')
                edge=edges[-1]
                self.assertEqual(edge,475+widths[label]+5)
                self.assertEqual(self.word(self.symbols['caption']),0)
                self.h.replace_payload(self.symbols['column_right'],struct.pack('<I',edge),
                    reason='Measured edge installed by draw_fn before the native panel draw')
                # Every stock dark ruler tile, plus the white selected-row plate.
                for row in (8,10,24,28,32,36,40,44,48,52,56,60,64,68):
                    original=self.h.read(0x1b5db80+row*92,92)
                    argument=self.h.alloc(92,data=original)
                    self.call('FM_StockDisplay_draw',argument)
                    offered=offers[-1]
                    x=struct.unpack_from('<h',offered,16)[0]
                    width=struct.unpack_from('<H',offered,24)[0]
                    self.assertEqual(x+width,edge)
                    self.assertEqual(offered[:24],original[:24])
                    self.assertEqual(offered[26:],original[26:])
                    self.assertEqual(self.h.read(argument,92),original)
                packet=bytearray(self.h.read(0x1b5db80+45*92,92))
                struct.pack_into('<I',packet,4,self.word(records+3*32+20))
                self.call('FM_StockDisplay_draw',self.h.alloc(92,data=packet))
                self.assertEqual(struct.unpack_from('<H',offers[-1],24)[0],widths[label])
                self.assertEqual(struct.unpack_from('<h',offers[-1],28)[0],0)
        self.assertEqual(measured,['','NONE','','WIDEST'])
        self.h.replace_payload(self.symbols['rendering'],bytes(4),
            reason='Outside owned Fn scope, stock geometry must be unchanged')
        original=self.h.read(0x1b5db80+8*92,92)
        self.call('FM_StockDisplay_draw',self.h.alloc(92,data=original))
        self.assertEqual(offers[-1],original)

    def test_sidebar_bounds_long_labels_while_selected_caption_stays_complete(self):
        name=self.h.alloc(32,data=b'Kodachrome 64\0')
        self.h.replace_payload(self.symbols['options'],struct.pack('<I',name),
            reason='consumer-shaped long choice label in the declared menu fixture')
        self.prepare_fn();self.open(0xa6)
        binding=self.call('x70_qfn_fn_active_binding')
        self.call('x70_qfn_fn_frontend_prepare',binding)
        self.h.replace_payload(self.symbols['rendering'],struct.pack('<I',binding),
            reason='declared UILIB Fn draw scope; physical proof executes the stock callback')
        records=self.word(self.symbols['x70_qfn_fn_view']+28)
        source=self.word(records+32+4)
        offered=[]
        def raster(context):
            pointer=context.u32(self.symbols['caption'])
            words=[]
            for index in range(129):
                value=int.from_bytes(context.read(pointer+2*index,2),'little')
                if not value:break
                words.append(value)
            offered.append(''.join(chr(value) for value in words))
            return 0
        self.h.stub(self.symbols['FM_StockDisplay_stock'],raster,
            label='declared native packet raster boundary; full-board proof runs original code')
        for row in (45,7):
            packet=bytearray(self.h.read(0x1b5db80+row*92,92))
            struct.pack_into('<I',packet,4,source)
            self.call('FM_StockDisplay_draw',self.h.alloc(92,data=packet))
        self.assertEqual(offered,['Kod','Kodachrome 64'])

    def test_caption_reads_current_text_during_its_synchronous_packet_offer(self):
        self.prepare_fn();self.open(0xa6)
        binding=self.call('x70_qfn_fn_active_binding')
        self.call('x70_qfn_fn_frontend_prepare',binding)
        self.h.replace_payload(self.symbols['rendering'],struct.pack('<I',binding),
            reason='Declared Fn drawing scope; packet text must remain current')
        records=self.word(self.symbols['x70_qfn_fn_view']+28)
        packet=bytearray(self.h.read(0x1b5db80+7*92,92))
        struct.pack_into('<I',packet,4,self.word(records+32+4))
        argument=self.h.alloc(92,data=packet)
        offered=[]
        def raster(context):
            pointer=context.u32(self.symbols['caption'])
            offered.append(context.read(pointer,8).decode('utf-16le'))
            return 0
        self.h.stub(self.symbols['FM_StockDisplay_stock'],raster,
            label='Synchronous native text consumer; full-board guides execute rasterization')
        for label in ('ONE','TWO'):
            text=self.h.alloc(4,data=label.encode()+b'\0')
            self.h.replace_payload(self.symbols['options'],struct.pack('<I',text),
                reason='Live choice label update after preparation, with the resource ID retained')
            self.call('FM_StockDisplay_draw',argument)
            self.assertEqual(self.word(self.symbols['caption']),0)
        self.assertEqual(offered,['ONE\0','TWO\0'])

    def test_closed_owned_fn_redraw_restores_rec_through_the_existing_gate(self):
        self.h.stub(self.symbols['overlay_current_event_reset_alias'],0x29,
            label='Actual shooting scene at native Fn activation')
        self.prepare_fn();self.open(0xa6)
        self.h.replace_payload(self.symbols['owned_scene'],struct.pack('<I',1),
            reason='declared prior native Fn draw; physical proof executes draw_fn')
        self.assertEqual(self.call('x70_qfn_fn_return_scene',0xe2),0xe2)
        self.close(0xa6,0x1f)
        before=self.h.read(0xc90900,0x136c)
        for scene in (0xe2,0xea):
            self.h.replace_payload(self.symbols['owned_scene'],struct.pack('<I',1),
                reason='independent closed owned Fn redraw case')
            self.assertEqual(self.call('x70_qfn_fn_return_scene',scene),0x29)
            self.assertEqual(self.h.read(0xc90900,0x136c),before)
            self.assertEqual(self.call('x70_qfn_fn_return_scene',scene),0x29)
            self.assertEqual(self.call('x70_qfn_fn_return_scene',0x29),0x29)
            self.assertEqual(self.call('x70_qfn_fn_return_scene',scene),scene)

    def test_closed_owned_fn_returns_the_native_clean_or_portrait_scene(self):
        for selected in (0x29,0x2a,0x2b,0x2c,0x2d,0x2e):
            self.h.stub(self.symbols['overlay_current_event_reset_alias'],selected,
                label='Actual native shooting scene before opening Fn')
            self.prepare_fn();self.open(0xa6)
            binding=self.call('x70_qfn_fn_active_binding')
            self.call('x70_qfn_fn_frontend_prepare',binding)
            self.close(0xa6,0x1c)
            for requested in (0xe2,0xea,1,0x29):
                self.h.replace_payload(self.symbols['owned_scene'],struct.pack('<I',1),
                    reason='independent closed owned Fn presentation')
                self.assertEqual(self.call('x70_qfn_fn_return_scene',requested),selected)
                self.assertEqual(self.call('x70_qfn_fn_return_scene',requested),selected)
                self.assertEqual(self.call('x70_qfn_fn_return_scene',selected),selected)
                self.assertEqual(self.call('x70_qfn_fn_return_scene',requested),requested)
            self.h.remove(self.symbols['overlay_current_event_reset_alias'])

    def test_fn_restore_survives_redraw_then_native_alias_resolution(self):
        self.h.stub(self.symbols['overlay_current_event_reset_alias'],0x2c,
            label='Information-off shooting scene before native Fn opens')
        self.prepare_fn();self.open(0xa6);self.close(0xa6,0x1c)
        self.h.remove(self.symbols['overlay_current_event_reset_alias'])
        self.h.stub(self.symbols['overlay_current_event_reset_alias'],0xe2,
            label='Cached Fn scene requested by native redraw')
        self.h.stub(self.symbols['overlay_resolve_event_alias'],1,
            label='Native alias result observed during the full-board Fn close')
        self.h.replace_payload(self.symbols['owned_scene'],struct.pack('<I',1),
            reason='Previously rendered owning Fn selector')
        pending=self.call('x70_menu_overlay_redraw_scene')
        self.assertEqual(pending,0xe2)
        self.assertEqual(self.word(self.symbols['owned_scene']),1)
        self.assertEqual(self.call('x70_menu_overlay_resolve_scene',pending),0x2c)
        self.assertEqual(self.word(self.symbols['owned_scene']),1)
        self.assertEqual(self.call('x70_qfn_fn_return_scene',1),0x2c)
        self.assertEqual(self.call('x70_qfn_fn_return_scene',0x2c),0x2c)
        self.assertEqual(self.word(self.symbols['owned_scene']),0)

    def test_display_level_change_ends_the_fn_scene_handoff(self):
        address=0xca6cf0+0xf0
        self.h.write(address,struct.pack('<I',2))
        self.h.stub(self.symbols['overlay_current_event_reset_alias'],0x2c,
            label='Information-off entry scene for the independent native display-level change')
        self.prepare_fn();self.open(0xa6);self.close(0xa6,0x1c)
        self.h.replace_payload(self.symbols['owned_scene'],struct.pack('<I',1),
            reason='Previously rendered owning Fn selector')
        self.h.write(address,struct.pack('<I',8))
        self.assertEqual(self.call('x70_qfn_fn_return_scene',1),1)
        self.assertEqual(self.word(self.symbols['owned_scene']),0)

    def test_owned_alias_presentation_keeps_native_header_cursor_and_setting(self):
        self.prepare_fn()
        self.open(0xa6)
        before = self.h.read(0xc90900,0x136c)
        alias = self.h.read(self.symbols['x70_qfn_fn_view'],36)
        self.assertEqual(self.call('x70_qfn_fn_frontend_index',0xa6),0x9a)
        self.assertEqual(self.call('x70_menu_cards_select_index'),0x9a)
        self.assertEqual(self.call('get_current_overlay_mode',stock=True),0x9a)
        self.assertEqual(self.call('ov48_query_kind4_code_a6',stock=True),0)
        self.assertEqual(self.call('ov48_query_kind4_code_9a',stock=True),1)
        self.assertEqual(self.call(0x8a126c,stock=True),0xa6)
        self.assertEqual(self.h.read(0xc90900,0x136c),before)
        self.assertEqual(self.h.read(self.symbols['x70_qfn_fn_view'],36),alias)
        self.assertEqual(self.call('ui_setting_current_value',self.id),1)
        self.close(0xa6,0x1c)

    def test_stock_indices_closed_alias_and_disabled_declaration_pass_through(self):
        for index in (1,0x29,0x4c,0x9a,0xa6):
            self.assertEqual(self.call('x70_qfn_fn_frontend_index',index),index)
        self.prepare_fn()
        self.open(0xa6)
        for index in (1,0x29,0x4c,0x9a):
            self.assertEqual(self.call('x70_qfn_fn_frontend_index',index),index)
        self.call('fn_fixture_disable',1)
        self.assertEqual(self.call('x70_qfn_fn_frontend_index',0xa6),0xa6)
        self.call('fn_fixture_disable',0)
        self.close(0xa6,0x1c)
        self.assertEqual(self.call('x70_qfn_fn_frontend_index',0xa6),0xa6)


if __name__=='__main__':
    unittest.main()
