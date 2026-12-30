"""Context changes cannot outrun capture ownership or parameter restoration."""
import ctypes as c
import unittest

from decomp.mods.software_nd.tests.software_nd_host import load_library


class State(c.Structure):
    _fields_=[(n,c.c_uint) for n in ('phase','key','down','pending')]+[('error',c.c_int)]
class Input(c.Structure):
    _fields_=[(n,c.c_uint) for n in ('active','arming','capturing','saving','aborting','selected')]+[('disable_status',c.c_int)]+[(n,c.c_uint) for n in ('away','ready','compatible','changed')]+[('enable_status',c.c_int),('transitioning',c.c_uint)]
class ContextTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib=load_library('context')
        for name,args in {'begin':[c.c_uint],'poll':[c.POINTER(Input)],'result':[c.c_uint,c.c_int],'released':[],'forwarded':[]}.items():
            getattr(cls.lib,'software_nd_context_'+name).argtypes=[c.POINTER(State),*args]
    def setUp(self):self.s=State();self.assertEqual(self.call('begin',11),0)
    def call(self,name,*args):return getattr(self.lib,'software_nd_context_'+name)(self.s,*args)
    def poll(self,**values):return self.call('poll',Input(**values))
    def test_capture_drains_then_off_waits_for_exact_restore_and_original_release(self):
        self.assertEqual(self.poll(active=1,capturing=1,selected=1),1)
        self.assertEqual(self.poll(active=1,capturing=1,selected=1),0)
        self.call('result',1,0)
        self.assertEqual(self.poll(active=1,aborting=1,selected=1),0)
        self.assertEqual(self.poll(arming=1,selected=1),0)
        self.assertEqual(self.poll(selected=1),2);self.call('result',2,0)
        self.assertEqual(self.poll(disable_status=-115),0)
        self.assertEqual(self.poll(),0)
        self.call('released');self.assertEqual(self.poll(),3)
        self.call('result',3,0);self.assertEqual(self.s.phase,4)
        self.call('forwarded');self.assertEqual(self.s.phase,6)
        self.assertEqual(self.poll(ready=1,compatible=1),0)
        self.assertEqual(self.s.phase,6)
        self.poll(away=1);self.assertEqual(self.s.phase,7)
        self.assertEqual(self.poll(ready=1,compatible=1),4)
        self.call('result',4,0)
        self.assertEqual(self.poll(enable_status=-115),0)
        self.assertEqual(self.poll(enable_status=0,selected=1,active=1),0)
        self.assertEqual(self.s.phase,0)
    def test_invalid_exposure_can_resume_selected_without_acquisition(self):
        self.call('released');self.assertEqual(self.poll(),3)
        self.call('result',3,0);self.call('forwarded');self.poll(away=1)
        self.assertEqual(self.poll(ready=1,compatible=1),4)
        self.call('result',4,0)
        self.assertEqual(self.poll(enable_status=0,selected=1),0)
        self.assertEqual(self.s.phase,0)
    def test_mode_publication_finishes_before_context_drains_or_forwards(self):
        self.assertEqual(self.poll(active=1,selected=1,transitioning=1),0)
        self.assertEqual(self.poll(active=1,selected=1),1)
    def test_committed_save_finishes_without_abort(self):
        self.assertEqual(self.poll(active=1,saving=1,selected=1),0)
        self.assertEqual(self.poll(saving=1,arming=1,selected=1),0)
        self.assertEqual(self.poll(selected=1),2)
    def test_drive_waits_for_busy_disable_without_losing_the_release(self):
        self.s.key=23
        self.assertEqual(self.poll(selected=1),2)
        self.call('result',2,0)
        self.call('released')
        self.assertEqual(self.poll(disable_status=-16,selected=1),0)
        self.assertEqual(self.poll(disable_status=-16,selected=1,ready=1),0)
        self.assertEqual(self.poll(selected=1),2)
        self.call('result',2,0)
        self.assertEqual(self.poll(disable_status=-115),0)
        self.assertEqual(self.poll(),3)
        self.assertEqual(self.s.key,23)
    def test_busy_after_nd_relinquishes_settings_is_a_restore_failure(self):
        self.assertEqual(self.poll(selected=1),2)
        self.call('result',2,0)
        self.call('released')
        self.assertEqual(self.poll(disable_status=-16,ready=1),-16)
        self.assertEqual(self.s.phase,5)
    def test_failed_restoration_never_forwards_context(self):
        self.assertEqual(self.poll(selected=1),2);self.call('result',2,0)
        self.call('released')
        self.assertEqual(self.poll(disable_status=-5),-5)
        self.assertEqual((self.s.phase,self.s.error),(5,-5))
        self.assertEqual(self.poll(),-5)
    def test_reported_success_with_retained_resources_is_refused(self):
        self.assertEqual(self.poll(selected=1),2);self.call('result',2,0)
        self.call('released')
        self.assertEqual(self.poll(selected=1),-16)
        self.assertEqual(self.s.phase,5)
    def test_choosing_another_drive_prevents_software_nd_restore(self):
        self.s.key=23
        self.call('released');self.assertEqual(self.poll(),3)
        self.call('result',3,0);self.call('forwarded');self.poll(away=1)
        self.assertEqual(self.poll(ready=1,compatible=1,changed=1),0)
        self.assertEqual(self.s.phase,0)
    def test_an_incompatible_record_mode_does_not_resume_the_mode(self):
        self.call('released');self.assertEqual(self.poll(),3)
        self.call('result',3,0);self.call('forwarded');self.poll(away=1)
        self.assertEqual(self.poll(ready=1,compatible=0),0)
        self.assertEqual(self.s.phase,0)
    def test_second_context_does_not_replace_the_pending_request(self):
        self.assertEqual(self.call('begin',23),-16)
        self.assertEqual((self.s.key,self.s.down),(11,1))
        self.call('released');self.assertEqual(self.poll(),3)
        self.assertEqual(self.call('result',3,-28),-28)
        self.assertEqual(self.s.phase,5)
if __name__=='__main__':unittest.main()
