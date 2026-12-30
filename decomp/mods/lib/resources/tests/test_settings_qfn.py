"""Stock settings entry gates serve Q/Fn before ordinary popup staging.

Uses the Q/Fn owner's fixture with its raw receiver descriptor. Tests call
actual ARM entry points instead of the fixture's explicit apply shim.
"""
import struct
import unittest
from . import test_qfn as qfn
from decomp.mods.lib.tests import modtest


class SettingsQFnTests(unittest.TestCase):
    setUp=qfn.QFnTests.setUp
    start_fixture=qfn.QFnTests.start_fixture
    tearDown=qfn.QFnTests.tearDown
    call=qfn.QFnTests.call
    var=qfn.QFnTests.var
    hashes=qfn.QFnTests.hashes
    context=qfn.QFnTests.context
    @classmethod
    def setUpClass(cls):
        modtest.runtime(qfn.LIB / 'tests/qfn-fixture')
        qfn.QFnTests.setUpClass.__func__(cls)
    def popup(self):
        # Fn view is an ordinary index from the popup detector's perspective;
        # an active receiver must consume Apply before that detector stages it.
        cursor=bytearray(0x136c)
        struct.pack_into('<I',cursor,0,self.symbols['qfn_fixture_node'])
        struct.pack_into('<I',cursor,0x1368,1)
        self.h.write(0xc90900,cursor)
    def test_native_fn_apply_previews_and_cancel_leaves_no_popup_stage(self):
        self.popup();self.context(menu=0x9f)
        self.call(0x1082800,self.id,0)
        self.assertNotIn(self.symbols['dispatch_apply'],self.receipts[-1]['result']['executed'])
        self.assertEqual(self.var('qfn_fixture_value'),1)
        self.assertEqual(self.var('qfn_fixture_effect'),0)
        self.assertEqual(self.call(0x108e1d0,self.id),0)
        self.assertNotIn(self.symbols['dispatch_current'],self.receipts[-1]['result']['executed'])
        self.context(2,menu=0x9f,kind=0x1c)
        self.assertEqual(self.call(0x108e1d0,self.id),1)
        self.assertEqual(self.var('qfn_fixture_effect'),1)
        self.assertEqual(self.var('qfn_fixture_commits'),0)
        self.assertEqual(self.before,self.hashes())
    def test_native_q_apply_commits_once_through_receiver(self):
        self.context()
        self.call(0x1082800,self.id,0)
        self.call(0x1082800,self.id,0)
        self.assertEqual(self.call(0x108e1d0,self.id),0)
        self.assertEqual(self.var('qfn_fixture_value'),1)
        self.assertEqual(self.var('qfn_fixture_previews'),1)
        self.context(2,accept=1);self.context(2,accept=1)
        self.assertEqual(self.var('qfn_fixture_commits'),1)
        self.assertEqual(self.var('qfn_fixture_value'),0)
        self.assertEqual(self.before,self.hashes())


if __name__=='__main__':unittest.main(verbosity=2)
