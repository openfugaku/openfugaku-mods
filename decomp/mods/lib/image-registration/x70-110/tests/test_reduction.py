"""Native reduction packet and ownership; DMA pixels are never fabricated here."""
import ctypes as C
from importlib import import_module
import struct
import unittest

stock = import_module('decomp.mods.lib.image-registration.x70-110.tests.test_stock_requests')

U=stock.U
class Description(C.Structure):
    _fields_=[(n,U) for n in ('mode','address','length','pitch','row_bytes','rows','flags')]
class Options(C.Structure):
    _fields_=[('option',U),('limit',U),('flags',U),('weights',U*3),('coefficients',U*4)]
class Request(C.Structure):
    _fields_=[('generation',U),('source',Description),('output',Description),
        ('source_allocation',stock.Buffer),('output_allocation',stock.Buffer),('options',Options)]

def request():
    # Native camera request 3, 2026-11-04. Two views share
    # one allocation; their active rows and rounded output padding are disjoint.
    return Request(101,Description(1,0x17c69b60,0,10304,640,408,0x20000),
        Description(1,0x17c69de0,0,10304,320,204,0x20000),
        stock.Buffer(0x174645c0,10304*3264),stock.Buffer(0x174645c0,10304*3264),
        Options(0,0,0,(U*3)(0,0,0),(U*4)(64,54,32,10)))

class Reduction(unittest.TestCase):
    setUpClass=classmethod(stock.StockRequests.setUpClass.__func__)
    setUp=stock.StockRequests.setUp
    tearDown=stock.StockRequests.tearDown
    call=stock.StockRequests.call
    upload=stock.StockRequests.upload
    words=stock.StockRequests.words

    def test_native_shared_allocation_packet(self):
        r=request();p=self.h.alloc(92)
        self.assertEqual(self.call('stock_registration_reduction',self.upload(r),p),0)
        self.assertEqual(self.words(p,23),[1,1,0,0x17c69b60,10304,640,408,
            0x17c69de0,10304,320,320,204,0,0,0,0,0,0,64,54,32,10,0])
        # Packed-to-L8 request retains the original five-tap options.
        r.source.row_bytes=1280;r.output.address+=640
        r.options=Options(0,64,1,(U*3)(56,32,4),(U*4)(64,54,32,10))
        r.source.flags=0x100000
        self.assertEqual(self.call('stock_registration_reduction',self.upload(r),p),0)
        self.assertEqual(self.words(p,23)[0],0)

    def test_guard_prefix_is_not_a_row_origin(self):
        r=request();r.source_allocation=stock.Buffer(0x04000000,256+672*408)
        r.output_allocation=stock.Buffer(0x05000000,256+352*204)
        r.source.address=0x04000080;r.source.pitch=672
        r.output.address=0x05000080;r.output.pitch=352
        self.assertEqual(self.call('stock_registration_reduction',self.upload(r),self.h.alloc(92)),0)

    def test_invalid_views_and_filter_options_leave_packet_unchanged(self):
        for change in ('alias','short','width','height','pitch','format','weights','coefficients','generation'):
            r=request();p=self.h.alloc(92,data=b'Z'*92)
            if change=='alias':r.output.address=r.source.address
            if change=='short':r.source_allocation.bytes=640
            if change=='width':r.output.row_bytes=319
            if change=='height':r.source.rows=407
            if change=='pitch':r.output.pitch=0
            if change=='format':r.output.flags=0
            if change=='weights':r.options.flags=1
            if change=='coefficients':r.options.coefficients[0]=65
            if change=='generation':r.generation=0
            self.assertEqual(self.call('stock_registration_reduction',self.upload(r),p),-22,change)
            self.assertEqual(self.h.read(p,92),b'Z'*92)
        r=self.upload(request());before=self.h.read(r,C.sizeof(Request))
        self.assertEqual(self.call('stock_registration_reduction',r,r),-22)
        self.assertEqual(self.h.read(r,C.sizeof(Request)),before)

    def lifecycle(self):
        self.state=0x16369c4;self.subscribed=True;self.wait_error=0
        def event(name,value=0):self.events.append(name);return value
        def stub(address,fn,label):self.h.stub(address,fn,label='Declared reduction ownership boundary: '+label)
        stub(0x9c19e0,lambda c:self.task,'current task')
        def initialize(c):
            c.write(self.state,b'\0'*0xd8);return event('initialize')
        def submit(c):
            c.write(self.state+8,c.read(c.arg(0),92))
            c.write(self.state+4,struct.pack('<I',int(self.subscribed)))
            return event('submit')
        stub(0x10d0b94,initialize,'acquire/reset')
        stub(0x10d0f80,submit,'subscription and packet retention, no pixels')
        stub(0x10d0bd4,lambda c:event('begin'),'DMA start, no completion')
        stub(0x10d0bf0,lambda c:event('wait',self.wait_error),'cancel/unsubscribe')
        stub(0x10d0bc0,lambda c:event('release'),'hardware semaphore release')
        stub(0x9c1300,lambda c:event('lock'),'critical enter')
        stub(0x9c13d8,lambda c:event('unlock'),'critical leave')

    def report(self):
        p=self.h.alloc(36);self.call('stock_registration_report_reduction',p);return self.words(p,9)

    def test_pending_ownership_callback_and_release(self):
        self.lifecycle();p=self.upload(request())
        self.assertEqual(self.call('stock_registration_start_reduction',p),0)
        self.assertEqual(self.call('stock_registration_start_reduction',p),-16)
        self.assertEqual(self.call('stock_registration_poll_reduction',101),1)
        self.assertEqual(self.call('stock_registration_cancel_reduction',102),-22)
        self.task+=1
        self.assertEqual(self.call('stock_registration_cancel_reduction',101),-1)
        self.task-=1
        callback=self.words(self.state+96,1)[0]
        self.call(callback)
        self.assertEqual(self.report()[:7],[101,3,1,1,1,0x4003,0x4003])
        self.assertEqual(self.call('stock_registration_poll_reduction',101),0)
        self.assertEqual(self.words(self.state+96,1),[0])
        self.assertEqual(self.events,['initialize','submit','begin','lock','unlock','wait','release'])
        self.assertEqual(self.report()[4],0)

    def test_silent_subscription_failure_and_unsubscribe_retry(self):
        self.lifecycle();self.subscribed=False
        self.assertEqual(self.call('stock_registration_start_reduction',self.upload(request())),-5)
        self.assertEqual(self.report()[4],1);self.assertNotIn('begin',self.events)
        self.wait_error=9
        self.assertEqual(self.call('stock_registration_cancel_reduction',101),-5)
        self.assertEqual(self.report()[4],1);self.assertNotIn('release',self.events)
        self.wait_error=0
        self.assertEqual(self.call('stock_registration_cancel_reduction',101),0)
        self.assertEqual(self.report()[4],0)

if __name__=='__main__':unittest.main()
