"""Auto uses exact publication tokens and new feedback in the candidate's Tv plane."""
import ctypes as c
import unittest

from decomp.mods.software_nd.tests.software_nd_host import load_library

CANDIDATES=21
UI_CANDIDATES=5
class Feedback(c.Structure):
    _fields_=[(n,c.c_uint) for n in ('available','generation','feedback_generation')]+[(n,c.c_int) for n in ('status','residual')]
class Auto(c.Structure):
    _fields_=[(n,c.c_uint) for n in ('phase','generation','mask','index','token','baseline','manual','selected','cancel','finalizing','finalizations')]+[('error',c.c_int),('tv',c.c_int*CANDIDATES),('candidates',Feedback*CANDIDATES)]
class AutoTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib=load_library('auto', 'planner')
        for name,args in {'begin':[c.c_uint,c.c_int,c.c_uint,c.POINTER(c.c_int)],'requested':[c.c_uint,c.c_int],'completed':[c.c_uint,c.c_uint,c.c_uint],'feedback':[c.c_uint,c.c_uint,c.c_int,c.c_int,c.c_int],'cancel':[c.c_int]}.items():
            getattr(cls.lib,'software_nd_auto_'+name).argtypes=[c.POINTER(Auto),*args]
    def setUp(self):self.s=Auto();self.counter=20;self.token=0x20d0000
    def call(self,name,*args):return getattr(self.lib,'software_nd_auto_'+name)(self.s,*args)
    def begin(self,manual=1,mask=31,tvs=None):
        tvs=tvs or [591,691,797,897,997]+[1097+100*i for i in range(CANDIDATES-UI_CANDIDATES)]
        return self.call('begin',7,manual,mask,(c.c_int*CANDIDATES)(*tvs))
    def publish(self):
        self.token+=1;self.counter+=2
        self.assertEqual(self.call('requested',self.token,0),0)
        self.assertEqual(self.call('completed',self.token,7,self.counter),0)
    def feedback(self,residual,status=0):
        self.counter+=2
        return self.call('feedback',7,self.counter,self.s.tv[self.s.index],status,residual)
    def test_manual_sweep_republishes_and_confirms_selected_candidate(self):
        self.assertEqual(self.begin(),1)
        for index,residual in [(4,-188),(3,-71),(2,44),(1,152),(0,245)]:
            self.assertEqual(self.s.index,index);self.publish();self.assertEqual(self.feedback(residual),1)
        self.assertEqual((self.s.index,self.s.finalizing),(2,1))
        self.publish();self.assertEqual(self.feedback(44),2)
        self.assertEqual((self.s.phase,self.s.selected),(4,2))
    def test_automatic_program_selects_lowest_nonoverexposed_strength(self):
        self.begin(manual=0)
        for value in (-188,-71,44,152,245):self.publish();self.assertEqual(self.feedback(value),1)
        self.assertEqual(self.s.index,3)
        self.publish();self.assertEqual(self.feedback(-71),2)
    def test_automatic_long_shutter_can_select_strength_above_ui_range(self):
        self.begin(manual=0,mask=(1<<CANDIDATES)-1)
        # Auto evaluates high to low, then chooses the lowest strength with
        # usable non-overexposed feedback. This fixture needs eight stops.
        residuals=[80]*8+[-5]+[-30]*(CANDIDATES-9)
        for index in range(CANDIDATES-1,-1,-1):
            self.assertEqual(self.s.index,index)
            self.publish()
            result=self.feedback(residuals[index])
            self.assertEqual(result,1)
        self.assertEqual((self.s.index,self.s.selected),(8,8))
        self.publish();self.assertEqual(self.feedback(-5),2)
        self.assertEqual((self.s.phase,self.s.selected),(4,8))
    def test_exact_completion_new_counter_and_matching_tv_are_required(self):
        self.begin();self.call('requested',0x20d0001,0)
        self.assertEqual(self.call('completed',0x20d0002,7,30),0)
        self.assertEqual(self.s.phase,2)
        self.assertEqual(self.call('feedback',7,32,997,0,0),0)
        self.call('completed',0x20d0001,7,30)
        for counter,tv in [(30,997),(28,997),(32,897)]:self.assertEqual(self.call('feedback',7,counter,tv,0,0),0)
        self.assertEqual(self.s.phase,3)
        self.assertEqual(self.call('feedback',7,32,997,0,0),1)
    def test_cancel_drains_issued_settings_before_restoration(self):
        self.begin();self.call('requested',0x20d0001,0)
        self.assertEqual(self.call('cancel',-125),0)
        self.assertEqual(self.s.phase,2)
        self.assertEqual(self.call('completed',0x20d0002,7,30),0)
        self.assertEqual(self.call('completed',0x20d0001,7,30),3)
        self.assertEqual((self.s.phase,self.s.error),(5,-125))
    def test_generation_change_restores_and_never_resolves(self):
        self.begin();self.call('requested',0x20d0001,0)
        self.assertEqual(self.call('completed',0x20d0001,8,30),3)
        self.assertEqual((self.s.phase,self.s.error),(5,-116))
    def test_unavailable_candidates_are_skipped_and_zero_stops_can_resolve(self):
        self.assertEqual(self.begin(mask=1),1);self.assertEqual(self.s.index,0)
        self.publish();self.assertEqual(self.feedback(0),2);self.assertEqual(self.s.selected,0)
    def test_candidate_mask_rejects_bits_above_internal_range(self):
        self.assertEqual(self.begin(mask=1<<CANDIDATES),-22)
    def test_all_overexposed_or_impossible_refuse_without_ready(self):
        for status in (2,3):
            self.setUp();self.begin()
            for i in range(UI_CANDIDATES):
                self.publish();result=self.feedback(250,status)
                self.assertEqual(result,1 if i<4 else -34)
            self.assertEqual(self.s.phase,6)
    def test_rejected_publication_and_counter_wrap(self):
        self.begin();self.assertEqual(self.call('requested',0x20d0001,-16),-16)
        self.assertEqual(self.s.phase,6)
        self.setUp();self.begin(mask=1);self.call('requested',0x20d0001,0)
        self.call('completed',0x20d0001,7,0xfffffffe)
        self.assertEqual(self.call('feedback',7,0,591,0,0),2)
if __name__=='__main__':unittest.main()
