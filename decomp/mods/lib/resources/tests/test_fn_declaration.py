"""Fn bridges an automatic MOD declaration to native stock cursor code.

The promotion regression explicitly substitutes the declaration's commit
callback; stock cursor dispatch and snapshot copying still execute as ARM.
"""
import struct
import unittest
from decomp.mods.lib.resources.tests import test_fn

class DeclaredFnTests(test_fn.NativeFnTests):
    fixture='fn-declaration-fixture'
    assignment_node_symbol='x70_qfn_native_assignment_node'
    owner_symbol='fn_fixture_declaration'
    assignment_name=b'aspect_ratio\0'
    def check_assignment_label(self, resource):
        # A declaration without menu artwork lists a row label held in its
        # adapter (qfn_menu.c), so stock's assignment list draws icon slot
        # then name; the plain label stays the binding's label.
        adapter=self.symbols['fn_fixture_adapter']
        self.assertNotEqual(resource,self.symbols['fn_fixture_label'])
        self.assertTrue(adapter<=resource<adapter+0x400)
        self.assertEqual(self.word(resource),0x58545852)
        self.assertEqual(struct.unpack('<h',self.h.read(resource+18,2))[0],1)
    def test_native_input_acceptance_promotes_callback_effects_but_cancel_does_not(self):
        # A real virtual-ID UI close, with an explicit callback boundary
        # standing in for a native-backed mod's setting change. Stock's
        # complete snapshot copy must preserve the accepted native field.
        active, saved = 0xca6cf0+0x58, 0xca6cf0+0x73c+0x58
        calls=[]
        def native_effect(context):
            calls.append(context.arg(0))
            context.write(active,struct.pack('<I',1))
            return 0
        self.h.stub(self.symbols['changed'],native_effect,
                    label='Declared changed callback changing native image-size input')
        for kind,expected in ((0x1c,0),(0x1f,1)):
            self.h.write(active,bytes(4));self.h.write(saved,bytes(4))
            self.prepare_fn();self.open(0xa6)
            # ui_dispatch_menu_cursor_and_save_event opens the receiver after
            # cursor construction and closes it before the cursor teardown.
            self.call('x70_qfn_controller_open',1,0xa6,0x1f,self.id,stock=True)
            self.call('ui_apply_setting',self.id,0)
            # The isolated routine boundary has no key scanner: declare the
            # same MENU/OK or DISP/BACK action the controller reads on the UI.
            self.h.write(self.symbols['frame_policy'],struct.pack('<I',1 if kind==0x1f else 9))
            self.call('x70_qfn_controller_close',2,0xa6,kind,self.id,stock=True)
            self.close(0xa6,kind)
            self.assertEqual(self.word(saved),expected)
        self.assertEqual(calls,[0])

    def test_auto_identity_and_existing_popup_are_frontend_owned(self):
        self.assertEqual(self.call('x70_menu_item_setting',self.owner),self.id)
        popup=self.call('x70_menu_item_node',self.owner)
        self.assertEqual(self.h.read(popup,36),self.h.read(self.symbols['fn_fixture_popup'],36))
        header=struct.unpack('<8IH2x',self.h.read(popup,36))
        self.assertEqual(header[1],0) # existing STD popup, not a DIRECT scroller
        self.assertEqual(header[5],0xa9cc2c)
        keys=struct.unpack('<10I',self.h.read(header[6],40))[::2]
        self.assertEqual(keys,(0x7ffffffd,0,1,2,0x7ffffffe))
        self.assertEqual(self.call('x70_qfn_assigned',5),self.owner)
        self.assertEqual(self.var('x70_menu_status'),0)

if __name__=='__main__':unittest.main()
