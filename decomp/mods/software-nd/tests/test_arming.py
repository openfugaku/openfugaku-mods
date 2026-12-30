"""Exact native request identities gate capture and lock restoration."""
import ctypes as c
import unittest

from decomp.mods.software_nd.tests.software_nd_host import load_library


class Arming(c.Structure):
    _fields_=[(n,c.c_uint) for n in ('phase','generation','half_token','settings_token','half_down','full_requested')]+[('error',c.c_int)]

class ArmingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib=load_library('arming')
        for name in ('half','requested','completed','full','release','settings_requested','settings_completed','restore','invalidate','meter','metered'):
            function=getattr(cls.lib,'software_nd_arm_'+name)
            extra={'half':[c.c_uint],'requested':[c.c_uint,c.c_int],
                   'completed':[c.c_uint,c.c_uint],'settings_requested':[c.c_uint,c.c_int],
                   'settings_completed':[c.c_uint,c.c_uint],'metered':[c.c_uint,c.c_int]}.get(name,[])
            function.argtypes=[c.POINTER(Arming),*extra]
    def setUp(self):self.s=Arming()
    def call(self,name,*args):return getattr(self.lib,'software_nd_arm_'+name)(self.s,*args)
    def half(self):
        self.assertEqual(self.call('half',7),0)
        self.assertEqual(self.call('requested',0x20b0004,0),0)
    def lock(self):
        self.half()
        self.assertEqual(self.call('completed',0x20b0004,7),1)
        self.assertEqual(self.call('settings_requested',0x20d0010,0),0)
    def test_full_press_waits_for_both_exact_completions(self):
        self.half();self.assertEqual(self.call('full'),0)
        self.assertEqual(self.call('completed',0x20b0003,7),0)
        self.assertEqual(self.call('completed',0x20d0004,7),0)
        self.assertEqual(self.s.phase,1)
        self.assertEqual(self.call('completed',0x20b0004,7),1)
        self.assertEqual(self.call('full'),0)
        self.call('settings_requested',0x20d0010,0)
        self.assertEqual(self.call('settings_completed',0x20d000f,7),0)
        self.assertEqual(self.s.phase,2)
        self.assertEqual(self.call('settings_completed',0x20d0010,7),2)
        self.assertEqual(self.s.phase,4)
    def test_late_full_press_starts_once_and_internal_s1_does_not_replace_plan(self):
        self.lock();self.assertEqual(self.call('settings_completed',0x20d0010,7),0)
        self.assertEqual(self.s.phase,3)
        self.assertEqual(self.call('full'),2)
        frozen=bytes(self.s)
        self.assertEqual(self.call('full'),0)
        self.assertEqual(self.call('requested',0x20b0005,0),0)
        self.assertEqual(self.call('completed',0x20b0005,8),0)
        self.assertEqual(bytes(self.s),frozen)
    def test_half_release_before_full_discards_plan_and_exact_restore_is_required(self):
        self.lock();self.assertEqual(self.call('release'),0)
        self.assertEqual(self.s.phase,7)
        self.assertEqual(self.call('settings_completed',0x20d000f,7),0)
        self.assertEqual(self.call('settings_completed',0x20d0010,7),3)
        self.assertEqual(self.s.phase,5)
        self.call('settings_requested',0x20d0011,0)
        self.assertEqual(self.call('settings_completed',0x20d0010,7),0)
        self.assertEqual(self.call('settings_completed',0x20d0011,8),4)
        self.assertEqual(self.s.phase,0)
        self.assertEqual(self.call('half',8),0)
    def test_release_after_pending_full_does_not_discard_committed_shot(self):
        self.half();self.call('full')
        self.assertEqual(self.call('release'),0)
        self.assertEqual(self.call('completed',0x20b0004,7),1)
        self.call('settings_requested',0x20d0010,0)
        self.assertEqual(self.call('settings_completed',0x20d0010,7),2)
    def test_auto_waits_for_metering_then_exact_final_lock_with_pending_full(self):
        self.half();self.call('completed',0x20b0004,7)
        self.assertEqual(self.call('meter'),0);self.assertEqual(self.s.phase,8)
        self.assertEqual(self.call('full'),0)
        self.assertEqual(self.call('release'),0);self.assertEqual(self.s.phase,8)
        self.assertEqual(self.call('metered',7,0),1)
        self.assertEqual(self.s.phase,2)
        self.call('settings_requested',0x20d0011,0)
        self.assertEqual(self.call('settings_completed',0x20d0011,7),2)
    def test_auto_release_and_invalidation_drain_before_restoration(self):
        for invalidate in (False,True):
            self.setUp();self.half();self.call('completed',0x20b0004,7);self.call('meter')
            if invalidate:self.assertEqual(self.call('invalidate'),0)
            else:self.assertEqual(self.call('release'),0)
            self.assertEqual(self.s.phase,9)
            self.assertEqual(self.call('metered',7,-116 if invalidate else 0),3)
            self.assertEqual(self.s.phase,5)
            self.call('settings_requested',0x20d0012,0)
            self.assertEqual(self.call('settings_completed',0x20d0012,8),4)
    def test_stale_half_or_lock_generation_cannot_arm(self):
        self.half();self.assertEqual(self.call('completed',0x20b0004,8),-116)
        self.assertEqual(self.s.phase,6)
        self.setUp();self.lock()
        self.assertEqual(self.call('settings_completed',0x20d0010,8),-116)
        self.assertEqual(self.s.phase,6)
    def test_failed_native_enqueues_never_start_acquisition(self):
        self.call('half',7)
        self.assertEqual(self.call('requested',0x20b0004,-5),-5)
        self.assertEqual(self.call('full'),0)
        self.setUp();self.half();self.call('completed',0x20b0004,7)
        self.assertEqual(self.call('settings_requested',0x20d0010,-16),-16)
        self.assertEqual(self.call('full'),0)
    def test_setting_change_invalidates_armed_generation_and_requires_restore(self):
        self.lock();self.call('settings_completed',0x20d0010,7)
        self.assertEqual(self.call('invalidate'),3)
        self.assertEqual((self.s.phase,self.s.error),(5,-116))
        self.assertEqual(self.call('full'),0)

if __name__=='__main__':unittest.main()
