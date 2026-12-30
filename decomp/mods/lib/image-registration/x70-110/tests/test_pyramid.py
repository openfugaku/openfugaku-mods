"""Chained native driver ownership and border preparation, no image arithmetic."""
import ctypes as C
from importlib import import_module
import struct
import unittest

reduction = import_module('decomp.mods.lib.image-registration.x70-110.tests.test_reduction')
native = import_module('decomp.mods.lib.image-registration.x70-110.tests.test_native_requests')

U=reduction.U
class Generation(C.Structure):
    _fields_=[('generation',U),('bank',U),('images',native.Images),
        ('first',reduction.Options),('later',reduction.Options)]

class Pyramid(unittest.TestCase):
    setUpClass=classmethod(reduction.Reduction.setUpClass.__func__)
    setUp=reduction.Reduction.setUp
    tearDown=reduction.Reduction.tearDown
    lifecycle=reduction.Reduction.lifecycle
    upload=reduction.Reduction.upload
    call=native.NativeRequests.call
    words=reduction.Reduction.words

    def request(self,bank=0):
        full=self.h.alloc(704*240,align=32,data=b'\x80'*(704*240))
        other=self.h.alloc(704*240,align=32,data=b'\x90'*(704*240))
        scratch=self.h.alloc(704*240,align=32,data=b'\xa5'*(704*240))
        images=native.Images(native.Raster(native.stock.Buffer(full,704*240),704,640,240,0,0x100000),
            native.Raster(native.stock.Buffer(other,704*240),704,640,240,0,0x100000),
            native.stock.Buffer(scratch,704*240),1,0x20000,5)
        options=reduction.Options(0,0,0,(U*3)(0,0,0),(U*4)(64,54,32,10))
        return Generation(101,bank,images,options,options)

    def report(self):
        p=self.h.alloc(36);self.call('stock_registration_report_pyramid',p);return self.words(p,9)

    def test_both_banks_chain_complete_extend_only_owned_rows(self):
        self.lifecycle()
        for bank in (0,1):
            r=self.request(bank);images=r.images;scratch=images.reduced.address
            expected=bytearray(b'\xa5'*(704*240));p=self.upload(r)
            self.assertEqual(self.call('stock_registration_start_pyramid',p),0)
            self.assertEqual(self.call('stock_registration_start_pyramid',p),-16)
            self.assertEqual(self.call('stock_registration_cancel_pyramid',100),-22)
            self.assertEqual(self.call('stock_registration_poll_pyramid',101),1)
            self.task+=1
            self.assertEqual(self.call('stock_registration_poll_pyramid',101),-1)
            self.task-=1
            widths=(160,80,48,32);heights=(120,60,30,15);padded=(160,96,64,32)
            previous=None
            for level,(width,height,pad) in enumerate(zip(widths,heights,padded,strict=True),1):
                packet=self.words(self.state+8,23)
                self.assertEqual(packet[5:7],[640,240] if level==1 else [padded[level-2],heights[level-2]])
                if previous is not None:self.assertEqual(packet[3],previous)
                self.assertEqual(packet[10:12],[width,height])
                offset=packet[7]-scratch
                for row in range(height):
                    # Explicit completed-DMA fixture, never a hardware model.
                    data=bytes((level*17+row+x)%256 for x in range(width))
                    self.h.write(packet[7]+row*704,data)
                    expected[offset+row*704:offset+row*704+pad]=data+data[-1:]*(pad-width)
                if height%2:
                    expected[offset+height*704:offset+height*704+pad]=expected[offset+(height-1)*704:offset+(height-1)*704+pad]
                self.call(packet[22])
                self.assertEqual(self.call('stock_registration_poll_pyramid',101),0 if level==4 else 1)
                self.assertEqual(self.h.read(scratch,704*240),bytes(expected))
                previous=packet[7]
            self.assertEqual(self.report()[:5],[101,4,5,1,0])
            for raster,value in ((images.reference,128),(images.frame,144)):
                self.assertEqual(self.h.read(raster.storage.address,704*240),bytes([value])*(704*240))

    def test_prevalidation_refuses_later_bad_filter_without_starting(self):
        self.lifecycle();r=self.request();r.later.coefficients[0]=65
        self.assertEqual(self.call('stock_registration_start_pyramid',self.upload(r)),-22)
        self.assertEqual(self.events,[])
        self.assertEqual(self.report()[4],0)

    def test_failure_retains_until_cancel_and_direct_owner_is_not_adopted(self):
        self.lifecycle();r=self.request();self.subscribed=False
        self.assertEqual(self.call('stock_registration_start_pyramid',self.upload(r)),-5)
        self.assertEqual(self.report()[4],1)
        self.wait_error=7
        self.assertEqual(self.call('stock_registration_cancel_pyramid',101),-5)
        self.assertEqual(self.report()[4],1)
        self.wait_error=0
        self.assertEqual(self.call('stock_registration_cancel_pyramid',101),0)
        self.subscribed=True
        self.assertEqual(self.call('stock_registration_start_reduction',self.upload(reduction.request())),0)
        self.assertEqual(self.call('stock_registration_start_pyramid',self.upload(r)),-16)
        self.assertEqual(self.report()[4],0)
        self.assertEqual(self.call('stock_registration_cancel_reduction',101),0)

if __name__=='__main__':unittest.main()
