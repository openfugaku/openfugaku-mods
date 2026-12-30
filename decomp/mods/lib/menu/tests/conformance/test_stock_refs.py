"""Stock table identity and publication regressions; no camera access."""
from copy import deepcopy
from pathlib import Path
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[6]
from decomp.mods.lib.menu.tests.conformance.stock_refs import (RESET, SETUP, StockReferenceError, descriptor_path,
                                                               NativeProof, TABS, SHOOTING, shooting, publication_ready, reset_descriptor,
                                                               confirmation_pixels,sd_presence,animation_snapshot,
                                                               no_card_requested,ERR_NO_CARD,NO_CARD_RESOURCE,RECORD_EVENT_REQUEST)


def scene():
    return dict(pending_render=0,ui_pending=0,ui_busy=0,initialized=1,display_suppression=0,
                batch_busy=0,batch_callback=0,commands_dirty=0,display_pending=0,
                sender_token=22,consumer_token=22,packet_token=22,
                sender_command=0x417c,copied_command=0x417c,current_page=0x17c,
                menu_pointer=RESET,cursor=0,subcursor=0,ui_mode=5,
                tasks={'main_ui':{'status':0x12},'uilib':{'status':0x12}},
                graphics=dict(busy=False,command_pending=False,status=0,
                              started=1160,completed=1160,acknowledgments=1160))


class PublicationTests(unittest.TestCase):
    def test_idle_hud_or_stale_error_cannot_qualify_shutter_no_card(self):
        self.assertFalse(no_card_requested([],after_instructions=100))
        self.assertFalse(no_card_requested([dict(event=ERR_NO_CARD,instructions=99)],after_instructions=100))
        self.assertFalse(no_card_requested([dict(event=NO_CARD_RESOURCE,instructions=101)],after_instructions=100))
        self.assertTrue(no_card_requested([dict(event=ERR_NO_CARD,instructions=101)],after_instructions=100))

    def test_stock_request_observer_keeps_error_enum_out_of_text_resources(self):
        from fujimod.emulator.registers import R0
        walk=NativeProof.__new__(NativeProof)
        walk.board=type('Board',(),{'instructions':101})();walk.record_requests=[];walk.resources=[]
        walk.witness=type('Witness',(),{'RETURNS':()})()
        class Cpu:
            def reg_read(self,register):
                self_test.assertEqual(register,R0)
                return 0x901
        self_test=self
        walk.observe(Cpu(),0,RECORD_EVENT_REQUEST|0x40000000)
        self.assertEqual(walk.record_requests,[dict(event=0x901,instructions=101)])
        self.assertEqual(walk.resources,[])
        self.assertEqual(NO_CARD_RESOURCE,0xbc6)

    def test_empty_white_confirmation_plate_does_not_qualify(self):
        from PIL import Image
        from io import BytesIO
        output=BytesIO();Image.new('RGB',(720,480),'white').save(output,format='PNG')
        self.assertFalse(confirmation_pixels(output.getvalue()))

    def test_themed_confirmation_requires_prompt_and_action_glyphs(self):
        from PIL import Image,ImageDraw,ImageFont
        from io import BytesIO
        font=ImageFont.load_default(size=20)
        for background,foreground in (('white','black'),((237,227,220),'black'),
                                      ((13,7,22),'black'),((228,228,224),(26,26,26)),
                                      ('black','white')):
            with self.subTest(background=background):
                image=Image.new('RGB',(720,480),background);draw=ImageDraw.Draw(image)
                draw.rectangle((158,240,608,287),fill=(191,191,191))
                draw.rectangle((158,288,608,336),fill=(140,242,60))
                output=BytesIO();image.save(output,format='PNG')
                self.assertFalse(confirmation_pixels(output.getvalue()))
                draw.text((150,90),'RESET SHOOTING MENU OK?',font=font,fill=foreground)
                draw.text((150,138),'RESET SETTINGS TO DEFAULT',font=font,fill=foreground)
                output=BytesIO();image.save(output,format='PNG')
                self.assertFalse(confirmation_pixels(output.getvalue()))
                draw.text((365,252),'OK',font=font,fill=foreground)
                output=BytesIO();image.save(output,format='PNG')
                self.assertTrue(confirmation_pixels(output.getvalue()));image.close()
        output=BytesIO();Image.new('RGB',(720,480),'black').save(output,format='PNG')
        self.assertFalse(confirmation_pixels(output.getvalue()))

    def test_completed_background_cannot_qualify_during_popup_slide(self):
        after=scene();copy={'completed_job':1160}
        self.assertFalse(publication_ready(after,copy,None,animation=1))
        self.assertTrue(publication_ready(after,copy,None,animation=0))

    def test_full_copy_cannot_qualify_while_confirmation_is_building(self):
        after=scene();returned=deepcopy(after)
        after.update(batch_busy=1,commands_dirty=1,sender_token=23,packet_token=0)
        after['tasks']['uilib']['status']=1
        self.assertFalse(publication_ready(after,{'completed_job':1160},returned))

    def test_native_return_does_not_qualify_a_preparatory_copy(self):
        after=scene();after['tasks']['uilib']['status']=1;returned=deepcopy(after)
        returned['graphics']['started']=1161
        self.assertFalse(publication_ready(after,{'completed_job':1160},returned))
        self.assertFalse(publication_ready(after,{'completed_job':1161},returned))
        self.assertTrue(publication_ready(after,{'completed_job':1162},returned))
        after['cursor']=1
        self.assertFalse(publication_ready(after,{'completed_job':1162},returned))

    def test_empty_plate_receipt_has_wrong_packet_and_copy_already_started_at_return(self):
        after=scene();after['tasks']['uilib']['status']=1
        returned=deepcopy(after)
        returned.update(copied_command=0x8000,packet_token=0)
        self.assertFalse(publication_ready(after,{'completed_job':1160},returned))
        self.assertFalse(publication_ready(after,{'completed_job':1161},returned))

    def test_equal_tokens_do_not_finish_a_different_copied_command(self):
        after=scene();after['copied_command']=0x8000
        self.assertFalse(publication_ready(after,{'completed_job':1161},None))

    def test_missing_copy_and_unconsumed_packet_are_rejected(self):
        after=scene()
        self.assertFalse(publication_ready(after,None,None))
        after['consumer_token']=21
        self.assertFalse(publication_ready(after,{'completed_job':1160},None))


class NavigationTests(unittest.TestCase):
    def test_second_menu_after_identical_remembered_rec_reaches_shooting(self):
        # Native fresh walk: the hidden saved-menu state changes while the
        # visible MOVIE pointer/cursor/active triplet returns to its old value.
        current=dict(pointer=0xa973c0,cursor=3,active=0,rec=4)
        keys=[];menus=0
        class Walk:
            board=object()
            def key(self,name,**options):
                nonlocal menus
                keys.append(name)
                if name=='menu':
                    menus+=1
                    current.update(pointer=0xa962ac if menus==1 else SHOOTING,
                                   cursor=0,active=1,rec=23)
                elif current['pointer']==0xa962ac:
                    current.update(pointer=0xa973c0,cursor=3)
                else:current.update(active=0,rec=4)
        with patch('decomp.mods.lib.menu.tests.conformance.stock_refs.state',lambda _board:dict(current)), \
             patch('emulator.viewer.x70_110.inputs.current_menu',return_value={'parent_pointer':0xa973c0}):
            shooting(Walk())
        self.assertEqual(keys,['menu','back','back','menu'])

    def test_crossing_last_shooting_tab_rebuilds_hidden_setup_visibility(self):
        menu=dict(pointer=TABS,cursor=4,item_statuses=[0]*5+[3]*6)
        walk=NativeProof.__new__(NativeProof);walk.board=object();keys=[]
        def key(name,**options):
            keys.append(name)
            menu.update(cursor=8,item_statuses=[3]*8+[0]*3)
        walk.key=key
        with patch('emulator.viewer.x70_110.inputs.current_menu',lambda _board:dict(menu)):
            walk.row(8)
        self.assertEqual(keys,['down'])


class AuditTests(unittest.TestCase):
    def test_card_absence_is_gpio_high_and_separate_from_captured_storage(self):
        BootControls=type('BootControls',(),{'gpio_input_pin':lambda self,port,pin:1})
        class Board:
            devices=[BootControls()]
            _factory_options={'storage_profile':'captured','sd_card_profile':None,'sd_card_present':False}
            def read_memory(self,address,size,core):return (3).to_bytes(size,'little')
        evidence=sd_presence(Board())
        self.assertFalse(evidence['present'])
        self.assertEqual(evidence['level'],1)
        self.assertIsNone(evidence['native_controller'])
        self.assertEqual(evidence['media_status'],3)

    def test_animation_uses_frame_not_duration_or_enabled_as_progress(self):
        memory=bytearray(0x50)
        memory[0:4]=(1).to_bytes(4,'little')
        memory[0xa:0xc]=(8).to_bytes(2,'little')
        memory[0x18:0x1a]=(3).to_bytes(2,'little')
        class Board:
            def read_memory(self,address,size,core):
                offset=address-0x184c0c8
                return memory[offset:offset+size]
        evidence=animation_snapshot(Board())
        self.assertEqual((evidence['enabled'],evidence['frame'],evidence['duration']),(1,3,8))


class StockTableTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from tools.emulator.prepare.harness import FirmwareHarness
        from tools.firmware_registry import firmware_for_source
        cls.harness=FirmwareHarness(firmware=firmware_for_source(__file__), sections=('section4','section5'),ram_fixture=(),fetch_guard=True)

    @classmethod
    def tearDownClass(cls):
        cls.harness=None

    def test_reset_root_slot_92_has_node_id_73_and_real_category_resources(self):
        node=reset_descriptor(self.harness.board)
        self.assertEqual((node['pointer'],node['menu_id'],node['setting_id'],node['setup_row']),
                         (RESET,73,0x58,3))
        for row,resource in ((0,2321),(1,2322)):
            result=self.harness.call(0xf5a964,args=(92,row,1),max_instructions=1000)
            self.assertTrue(result['returned'],result['failure'])
            self.assertEqual(result['return_value'],resource)
            self.assertEqual(result['transactions'],[])
            self.assertEqual(result['irq_events'],[])
        self.assertEqual(descriptor_path(self.harness.board,SETUP,RESET),(RESET,))

    def test_descriptor_bound_does_not_silently_accept_an_unreachable_target(self):
        with self.assertRaisesRegex(StockReferenceError,'exceeds bound'):
            descriptor_path(self.harness.board,SETUP,0x1234,max_nodes=1)


if __name__ == '__main__':
    unittest.main()
