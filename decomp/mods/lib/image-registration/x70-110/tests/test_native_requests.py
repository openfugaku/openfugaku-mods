"""Native shared-pitch request ABI with original packers and explicit DMA boundary.

These controls reproduce recorded camera geometry. No device arithmetic or
matching success is fabricated; image DMA start is substituted explicitly.
"""
import ctypes as C
from importlib import import_module
import struct
import unittest

stock = import_module('decomp.mods.lib.image-registration.x70-110.tests.test_stock_requests')

U=stock.U
class Raster(C.Structure):
    _fields_=[('storage',stock.Buffer)]+[(n,U) for n in ('pitch','row_bytes','rows','mode','flags')]
class Images(C.Structure):
    _fields_=[('reference',Raster),('frame',Raster),('reduced',stock.Buffer)]+[
        (n,U) for n in ('reduced_mode','reduced_flags','levels')]
class Detection(C.Structure):
    _fields_=[('generation',U),('source',Raster),('output',stock.Buffer),('options',stock.DetectionOptions)]
class Matching(C.Structure):
    _fields_=[('generation',U),('count',U),('images',Images),('points',stock.Buffer),
        ('output',stock.Buffer),('options',stock.MatchingOptions)]

def matching():
    r=Matching();r.generation=102;r.count=256
    r.images=Images(Raster(stock.Buffer(0x05ce7000,10304*3264),10304,9792,3264,0,0x100000),
        Raster(stock.Buffer(0x0c35d6c0,10304*3264),10304,9792,3264,0,0x100000),
        stock.Buffer(0x174645c0,10304*3264),1,0x20000,5)
    r.points=stock.Buffer(0x1745e9c0,2048);r.output=stock.Buffer(0x1745fdc0,2048)
    r.options=stock.matching().options;r.options.controls[10]=192;return r

def detection():
    m=matching();o=stock.detection().options
    o.columns=o.rows=16;o.origin_x=196;o.origin_y=200
    o.window_width=144;o.window_height=108;o.step_x=152;o.step_y=107
    return Detection(101,m.images.reference,m.points,o)

class NativeRequests(unittest.TestCase):
    setUpClass=classmethod(stock.StockRequests.setUpClass.__func__)
    setUp=stock.StockRequests.setUp
    tearDown=stock.StockRequests.tearDown
    words=stock.StockRequests.words
    upload=stock.StockRequests.upload
    lifecycle=stock.StockRequests.lifecycle

    def call(self,name,*args,cpu=0):
        # Full-resolution row-intersection validation visits strided views;
        # retain the same explicit bound used by the layout contract tests.
        address=self.symbols.get(name,name)
        result=self.h.call(address,args,cpu=cpu,max_instructions=20_000_000,record_stores=False)
        self.receipts.append(result)
        self.assertTrue(result['returned'],result['failure']);self.assertIsNone(result['failure'])
        value=result['return_value'];return value if value<0x80000000 else value-0x100000000

    def test_native_packets_reproduce_recorded_geometry_and_addresses(self):
        d=detection();p=self.h.alloc(156)
        self.assertEqual(self.call('stock_registration_native_detect',self.upload(d),p),0)
        self.assertEqual(self.words(p,23),[5152,3264,0x05ce7000,0x1745e9c0,16,16,196,200,
            144,108,152,107,2,256,64,64,0,1,8,14,256,20,256])
        m=matching();p=self.h.alloc(236)
        self.assertEqual(self.call('stock_registration_native_match',self.upload(m),p),0)
        w=self.words(p,59)
        self.assertEqual(w[:18],[5152,3264,0x05ce7000,0x174645c0,0x17464f60,0x17c69b60,
            0x17c69de0,0,0,0x0c35d6c0,0x174659e0,0x17466380,0x17c6af80,0x17c6b200,0,0,
            0x1745e9c0,0x1745fdc0])
        self.assertEqual(w[18:],[2,256,64,64,0,1,8,14]+list(m.options.controls)+[256]+[0]*16)

    def test_native_command_keeps_active_width_separate_from_pitch(self):
        self.lifecycle()
        for name,r,operation in (('detection',detection(),1),('matching',matching(),2)):
            self.assertEqual(self.call('stock_registration_start_native_'+name,self.upload(r)),0)
            command=self.words(self.command,15)
            self.assertEqual(command[:6],[operation,2,0x05ce7000,4896,3264,10304])
            self.assertEqual(command[8:11],[4896,3264,10304])
            self.call(command[14]);self.assertEqual(self.call('stock_registration_poll',r.generation),0)

    def test_exact_same_views_and_single_level_identity(self):
        m=matching();m.images.frame=m.images.reference
        for level in (0,4):
            m.options.controls[0]=level;m.images.levels=max(2,level+1)
            p=self.h.alloc(236)
            self.assertEqual(self.call('stock_registration_native_match',self.upload(m),p),0)
            w=self.words(p,59)
            self.assertEqual(w[2:9],w[9:16])
            self.assertEqual(w[2+level+1:9],[0]*(6-level))

    def test_bad_formats_padding_windows_and_overlapping_outputs_refuse(self):
        for field,value in (('flags',0),('pitch',10305),('row_bytes',20000),('rows',8193)):
            d=detection();setattr(d.source,field,value);p=self.h.alloc(156,data=b'Z'*156)
            self.assertEqual(self.call('stock_registration_native_detect',self.upload(d),p),-22)
            self.assertEqual(self.h.read(p,156),b'Z'*156)
        d=detection();d.options.origin_x=4800;p=self.h.alloc(156,data=b'Z'*156)
        self.assertEqual(self.call('stock_registration_native_detect',self.upload(d),p),-22)
        for change in ('overlap','short','format','levels'):
            m=matching()
            if change=='overlap':m.output=m.images.reduced
            if change=='short':m.images.reduced.bytes=32
            if change=='format':m.images.reduced_flags=0
            if change=='levels':m.images.levels=4
            p=self.h.alloc(236,data=b'Z'*236)
            self.assertEqual(self.call('stock_registration_native_match',self.upload(m),p),-22)
            self.assertEqual(self.h.read(p,236),b'Z'*236)

    def test_packet_cannot_overwrite_request_or_retained_image(self):
        for kind,r in (('detect',detection()),('match',matching())):
            address=self.upload(r);before=self.h.read(address,C.sizeof(r))
            self.assertEqual(self.call('stock_registration_native_'+kind,address,address),-22)
            self.assertEqual(self.h.read(address,C.sizeof(r)),before)
            # The aliased destination is refused before any image access.
            output=r.source.storage.address if kind=='detect' else r.images.reference.storage.address
            self.assertEqual(self.call('stock_registration_native_'+kind,address,output),-22)

    def test_camera_observed_empty_border_domain_refuses_before_acquiring_engine(self):
        # Camera receipt, 2026-11-04: c10=128/160/192
        # rejects every point on a 320x240 fixture; smaller margins work.
        self.lifecycle();m=matching()
        m.images.reference=Raster(stock.Buffer(0x04000000,704*240),704,640,240,0,0x100000)
        m.images.frame=Raster(stock.Buffer(0x08000000,704*240),704,640,240,0,0x100000)
        m.images.reduced=stock.Buffer(0x10000000,704*240)
        for margin in (120,128,160,192):
            m.options.controls[10]=margin
            self.assertEqual(self.call('stock_registration_start_native_matching',self.upload(m)),-22)
        self.assertEqual(self.events,[])
        m.options.controls[10]=16
        self.assertEqual(self.call('stock_registration_start_native_matching',self.upload(m)),0)
        self.assertEqual(self.call('stock_registration_cancel',m.generation),0)

if __name__=='__main__':unittest.main()
