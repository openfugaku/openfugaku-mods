"""Production native bindings keep stock prefixes and use declaration maps."""
import struct
import unittest
from decomp.mods.lib.resources.tests import test_fn_declaration

class NativeBackendTests(test_fn_declaration.DeclaredFnTests):
    fixture='qfn-native-fixture'
    # The stock Q/Fn catalog uses the same boot budget as NativeFixture.
    fixture_init_max_instructions=20_000_000
    def setUp(self):
        super().setUp()
        self.symbols['fn_fixture_assignment_node']=self.symbols['x70_qfn_native_assignment_node']
    def test_native_q_rebuild_and_unassignment_keep_stock_layout(self):
        self.assertEqual(self.call('x70_qfn_q_assigned',0),self.owner)
        self.call(0x107f4ec,stock=True)
        children=self.word(0xa9c524+0x18)
        key,node=struct.unpack('<2I',self.h.read(children,8))
        self.assertEqual(key,214)
        self.assertEqual(self.word(node+8),self.id)
        self.assertEqual(self.word(node+4),11)
        self.assertEqual(self.word(node+20),0xa9c524)
        self.assertEqual(self.call('x70_qfn_q_assign',0,0),0)
        self.call(0x107f4ec,stock=True)
        self.assertNotEqual(self.word(self.word(children+4)+8),self.id)
    def test_native_code_and_catalog_prefixes_are_byte_identical(self):
        table=self.word(0xb55580+5*4)
        self.assertEqual(self.h.read(table,214*16),self.h.read(0xa72404,214*16))
        catalog=self.word(0xa9c77c+0x18)
        records=self.word(0xa9c77c+0x1c)
        self.assertEqual(self.h.read(catalog,29*8),self.h.read(0xa9f210,29*8))
        self.assertEqual(self.h.read(records,29*32),self.h.read(0xa809e4,29*32))
        before=self.hashes()
        self.assertEqual(self.call('x70_qfn_native_bind'),0)
        self.assertEqual(self.hashes(),before)

    def test_editor_reads_assigned_tile_artwork_without_reopening_quick_menu(self):
        self.assertEqual(self.call('x70_qfn_q_assign',7,self.owner),0)
        children=self.word(0xa7eabc+0x18)
        node=self.word(children+7*8+4)
        assignment_id=self.word(node+8)
        key=self.call('ui_setting_current_value',assignment_id)
        self.assertEqual(key,31)
        # The original editor renderer requests record word 4, not 0 or 1.
        resource=self.call('ui_menu_read_child_record_word',0x69,assignment_id,key,4,stock=True)
        self.assertEqual(resource,self.symbols['fn_fixture_label'])
        self.assertNotEqual(resource,0)
        # The editor's checked lookup call resolves the committed MID value
        # immediately, even though the normal Q grid has never been rebuilt.
        lookup='x70_qfn_native_q_editor_resource'
        value=self.word(self.symbols['fn_fixture_q_records']+2*32)
        self.assertNotEqual(value,0)
        self.assertEqual(self.call(lookup,0x69,assignment_id,key,4),value)
        # Its ordinary assignment label and stock records retain stock lookup.
        for word in (0,1):
            expected=self.call('ui_menu_read_child_record_word',0x69,assignment_id,key,word,stock=True)
            self.assertEqual(self.call(lookup,0x69,assignment_id,key,word,stock=True),expected)

    def test_editor_resolves_declarations_and_replaced_stock_operations(self):
        children = self.word(self.symbols['ui_qfn_slot_picker_node'] + 0x18)
        node = self.word(children + 4)
        assignment_id = self.word(node + 8)
        lookup = 'x70_qfn_native_q_assignment_binding'
        expected = self.call(lookup, assignment_id, 31)
        self.assertNotEqual(expected, 0)
        self.assertEqual(self.word(expected + 8), self.owner)
        self.assertEqual(self.call(lookup, assignment_id, 0), 0)
        self.assertEqual(self.call('x70_qfn_replace_stock', 0x26, 0x1f, self.owner), 0)
        self.assertEqual(self.call('x70_qfn_native_bind'), 0)
        self.assertEqual(self.call(lookup, assignment_id, 0), expected)
        self.assertEqual(self.call(lookup, 0, 0), 0)

if __name__=='__main__':unittest.main()
