"""Capture owner ordering using the maintained C controller; no camera access."""
import ctypes as c
import unittest

from decomp.mods.software_nd.tests.software_nd_host import load_library


class Input(c.Structure):
    _fields_=[(n,c.c_uint) for n in ('requests','processed','views','page','ui_idle')]+[('error',c.c_int),('accepted',c.c_uint)]
class Sequence(c.Structure):
    _fields_=[(n,c.c_uint) for n in ('phase','target','frames','requests','processed','views')]+[('error',c.c_int),('attempts',c.c_uint)]

class SequenceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib=load_library('sequence')
        cls.lib.software_nd_sequence_begin.argtypes=(c.POINTER(Sequence),c.c_uint,c.POINTER(Input))
        cls.lib.software_nd_sequence_poll.argtypes=(c.POINTER(Sequence),c.POINTER(Input))
        cls.lib.software_nd_sequence_finish.argtypes=(c.POINTER(Sequence),c.c_int)
    def setUp(self):
        self.s=Sequence();self.i=Input(12,26,9,0x4a,1,0)
    def begin(self,n):return self.lib.software_nd_sequence_begin(self.s,n,self.i)
    def poll(self):return self.lib.software_nd_sequence_poll(self.s,self.i)
    def test_every_strength_needs_exactly_its_sources_and_one_final_accept(self):
        for n in (2,4,8,16):
            self.setUp();self.assertEqual(self.begin(n),0);actions=[]
            for frame in range(1,n+1):
                self.assertEqual(self.poll(),0)
                self.i.requests+=1;actions.append(self.poll());self.assertEqual(actions[-1],1)
                self.i.processed+=1;self.i.page=0xa4;self.i.accepted=frame
                actions.append(self.poll());self.assertEqual(actions[-1],2 if frame in (1,n) else 3)
                self.i.views+=1;self.i.page=0x4a
                actions.append(self.poll());self.assertEqual(actions[-1],5 if frame==n else 4)
            self.assertEqual(actions.count(2),2)
            self.assertEqual(actions.count(3),n-2)
            self.assertEqual(actions.count(4),n-1)
            self.assertEqual(actions.count(5),1)
            self.assertEqual((self.s.phase,self.s.frames),(8,n))
            self.assertEqual(self.poll(),0)
            self.assertEqual(self.lib.software_nd_sequence_finish(self.s,0),0)
            self.assertEqual((self.s.phase,self.s.frames),(6,n))
            self.assertEqual(self.poll(),0)
    def test_one_source_plan_saves_first_review_and_waits_for_native_completion(self):
        self.assertEqual(self.begin(1),0)
        self.i.requests+=1;self.assertEqual(self.poll(),1)
        self.i.processed+=1;self.i.page=0xa4;self.i.accepted=1
        self.assertEqual(self.poll(),2)
        self.assertEqual(self.s.phase,5)
        self.assertEqual(self.poll(),0)
        self.i.page=0x4a;self.i.ui_idle=0;self.assertEqual(self.poll(),0)
        self.i.ui_idle=1;self.assertEqual(self.poll(),5)
        self.assertEqual(self.lib.software_nd_sequence_finish(self.s,0),0)
        self.assertEqual((self.s.phase,self.s.frames),(6,1))
    def test_processing_or_a_stale_review_page_cannot_accept_a_frame(self):
        self.begin(2);self.i.requests+=1;self.assertEqual(self.poll(),1)
        self.i.page=0xa4;self.assertEqual(self.poll(),0)
        self.i.processed+=1;self.i.page=0x4a;self.assertEqual(self.poll(),0)
        self.i.page=0xa4;self.i.accepted=1;self.assertEqual(self.poll(),2)
        self.i.page=0x4a;self.assertEqual(self.poll(),0)
        self.i.views+=1;self.assertEqual(self.poll(),4)
    def test_native_failure_never_becomes_success_or_releases_ownership(self):
        self.begin(4);self.i.error=-5;self.assertEqual(self.poll(),-5)
        self.i.error=0;self.assertEqual(self.poll(),-5)
        self.assertEqual(self.begin(2),-16)
    def test_release_failure_is_not_reported_as_a_completed_capture(self):
        self.assertEqual(self.lib.software_nd_sequence_finish(self.s,0),-22)
        self.s.phase=8
        self.assertEqual(self.lib.software_nd_sequence_finish(self.s,-5),-5)
        self.assertEqual((self.s.phase,self.s.error),(7,-5))
    def test_extra_native_acquisition_is_an_error(self):
        self.begin(4);self.i.requests+=2
        self.assertEqual(self.poll(),-5)
        self.assertEqual(self.s.phase,7)
    def test_invalid_strength_and_active_rearm_are_refused(self):
        for n in (0,3,32):self.assertEqual(self.begin(n),-22)
        self.assertEqual(self.begin(2),0);self.assertEqual(self.begin(4),-16)
    def test_admitted_start_does_not_depend_on_display_page(self):
        self.i.page=0x92;self.assertEqual(self.begin(2),0)
    def attempt(self,accepted):
        self.i.requests+=1;self.assertEqual(self.poll(),1)
        self.i.processed+=1;self.i.page=0xa4;self.i.accepted=accepted
        action=self.poll()
        if action>=0:
            self.i.views+=1;self.i.page=0x4a
            following=self.poll()
            self.assertEqual(following,5 if accepted==self.s.target else 4)
        return action
    def test_rejected_frames_do_not_shorten_the_requested_stack(self):
        self.begin(4)
        self.assertEqual(self.attempt(1),2)
        for accepted in (1,2,2,2,3):self.assertEqual(self.attempt(accepted),3)
        self.assertEqual(self.attempt(4),2)
        self.assertEqual((self.s.frames,self.s.attempts,self.s.phase),(4,7,8))
    def test_rejection_budget_stops_without_saving_an_incomplete_average(self):
        self.begin(2);self.assertEqual(self.attempt(1),2)
        for _ in range(6):self.assertEqual(self.attempt(1),3)
        self.assertEqual(self.attempt(1),-61)
        self.assertEqual((self.s.frames,self.s.attempts,self.s.phase),(1,8,7))

if __name__=='__main__':unittest.main()
