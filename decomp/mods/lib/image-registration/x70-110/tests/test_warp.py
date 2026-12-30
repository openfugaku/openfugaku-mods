"""Original affine factorization/register packing and explicit ownership faults."""
import ctypes as C
from importlib import import_module
import struct
import unittest
from tools.emulator.prepare.exr2 import NativeNode

native = import_module('decomp.mods.lib.image-registration.x70-110.tests.test_native_requests')

U=native.U
class Fit(C.Structure):
    _fields_=[('status',C.c_int32),('stock_status',C.c_int32),('matrix',C.c_int32*6)]
class Request(C.Structure):
    _fields_=[('generation',U),('burst',U),('source',native.Raster),('output',native.Raster),('fit',Fit)]

def request():
    r=Request(101,32,native.Raster(native.stock.Buffer(0x04000000,10304*3264),10304,9792,3264,0,0x100000),
        native.Raster(native.stock.Buffer(0x08000000,10304*3264),10304,9792,3264,0,0x100000),
        Fit(0,1,(C.c_int32*6)(65536,0,0,65536,131072,0)))
    return r

class Warp(unittest.TestCase):
    setUpClass=classmethod(native.NativeRequests.setUpClass.__func__)
    setUp=native.NativeRequests.setUp
    tearDown=native.NativeRequests.tearDown
    call=native.NativeRequests.call
    upload=native.NativeRequests.upload
    words=native.NativeRequests.words

    def test_native_dimensions_transform_and_original_register_packers(self):
        self.h.attach(NativeNode('scaler',dict(kind='scaler',options=dict(completion_ticks=1000),
            irq=dict(core=0,line=67)),((0xfff47000,0xfff47084),)))
        r=request();p=self.h.alloc(116)
        self.assertEqual(self.call('stock_registration_warp',self.upload(r),p),0)
        packet=self.words(p,29)
        self.assertEqual(packet[:15],[1,0x04000000,5152,4896,3264,0x08000000,5152,4896,3264,0,0,32,0,0,0])
        self.assertEqual(packet[15:],[65536,0,0,0,131072,0,65536,0,0,0,0,0,0,0])
        parameters=self.h.alloc(44,data=struct.pack('<11I',1,*packet[1:11]))
        self.call(0x936a48,parameters);self.call(0x936bd4,p+60)
        registers=self.h.board.state()['bus']['devices'][-1]['state'][0]
        for offset,value in ((0x10,0x04000000),(0x14,5152),(0x18,4896|3264<<16),
                (0x20,0x08000000),(0x24,5152),(0x28,4896|3264<<16),(0x4c,131072)):
            self.assertEqual(registers[offset//4],value)
        self.assertEqual(registers[1],0) # Never start numerical scaler model.

    def test_invalid_aliases_geometry_rejected_fit_and_register_range(self):
        for change in ('overlap','width','short','format','burst','rejected','singular','range'):
            r=request();p=self.h.alloc(116,data=b'Z'*116)
            if change=='overlap':r.output.storage=r.source.storage
            if change=='width':r.source.row_bytes=9790
            if change=='short':r.output.storage.bytes=10
            if change=='format':r.source.flags=0
            if change=='burst':r.burst=24
            if change=='rejected':r.fit.status=-61
            if change=='singular':r.fit.matrix[3]=0
            if change=='range':r.fit.matrix[4]=0x7fffffff
            self.assertIn(self.call('stock_registration_warp',self.upload(r),p),(-22,-61),change)
            self.assertEqual(self.h.read(p,116),b'Z'*116)
        p=self.upload(request());before=self.h.read(p,C.sizeof(Request))
        self.assertEqual(self.call('stock_registration_warp',p,p),-22)
        self.assertEqual(self.h.read(p,C.sizeof(Request)),before)

    def lifecycle(self):
        self.configure_error=self.cancel_error=self.release_error=0
        def event(name,value=0):self.events.append(name);return value
        def configure(c):
            self.packet=self.words(c.arg(0),15);self.transform=self.h.read(self.packet[12],56)
            return event('configure',self.configure_error)
        for address,fn,label in ((0x9c19e0,lambda c:self.task,'current task'),
            (0x97a938,lambda c:event('initialize'),'acquire/reset'),(0x97ab80,configure,'subscribe/configure'),
            (0x97a9cc,lambda c:event('start'),'DMA start; no pixels or completion'),
            (0x97a978,lambda c:event('cancel',self.cancel_error),'cancel/unsubscribe'),
            (0x97a964,lambda c:event('release',self.release_error),'release semaphore')):
            self.h.stub(address,fn,label='Declared warp ownership boundary: '+label)

    def report(self):
        p=self.h.alloc(36);self.call('stock_registration_report_warp',p);return self.words(p,9)

    def test_persistent_transform_owner_completion_and_release_retries(self):
        self.lifecycle();p=self.upload(request())
        self.assertEqual(self.call('stock_registration_start_warp',p),0)
        self.assertEqual(self.call('stock_registration_poll_warp',101),1)
        self.assertEqual(self.call('stock_registration_start_warp',p),-16)
        self.task+=1;self.assertEqual(self.call('stock_registration_cancel_warp',101),-1);self.task-=1
        self.assertEqual(self.call('stock_registration_cancel_warp',102),-22)
        self.assertEqual(self.h.read(self.packet[12],56),self.transform)
        self.call(self.packet[14]);self.cancel_error=7
        self.assertEqual(self.call('stock_registration_poll_warp',101),-5)
        self.assertEqual(self.report()[4],1);self.assertNotIn('release',self.events)
        self.cancel_error=0;self.release_error=9
        self.assertEqual(self.call('stock_registration_poll_warp',101),-5)
        self.assertEqual(self.report()[4],1)
        self.release_error=0
        self.assertEqual(self.call('stock_registration_poll_warp',101),0)
        self.assertEqual(self.report()[:7],[101,5,1,1,0,0x4003,0x4003])
        self.configure_error=11
        self.assertEqual(self.call('stock_registration_start_warp',p),-5)
        self.assertEqual(self.report()[4],1)
        self.assertEqual(self.call('stock_registration_cancel_warp',101),0)

if __name__=='__main__':unittest.main()
