"""Compiled adapter, original ARM register packing and explicit lifecycle faults.

No matcher pixel law is qualified here. The native window-analysis device
receives configuration writes only; lifecycle tests substitute DMA start and
kernel handle ownership. Every substitute appears in the execution receipts.
"""
import ctypes as C
import json
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[6]
from decomp.tools import mod, mod_ninja_probe
from toolchains.arm_runtime import archive
from tools.emulator.prepare.harness import FirmwareHarness
from tools.film_sim_recipes import fixture_cfg
from tools.emulator.prepare.exr2 import NativeNode

U = C.c_uint32
class Buffer(C.Structure):
    _fields_ = [('address', U), ('bytes', U)]
class Plane(C.Structure):
    _fields_ = [('storage', Buffer), ('width', U), ('height', U)]
class DetectionOptions(C.Structure):
    _fields_ = [(name, U) for name in ('columns', 'rows', 'origin_x', 'origin_y',
        'window_width', 'window_height', 'step_x', 'step_y', 'selection', 'flags',
        'gain_x', 'gain_y', 'division')] + [('thresholds', U*3), ('metric', U*2)]
class MatchingOptions(C.Structure):
    _fields_ = [(name, U) for name in ('selection', 'flags', 'gain_x', 'gain_y')] + [
        ('thresholds', U*3), ('controls', U*16)]
class Detection(C.Structure):
    _fields_ = [('generation', U), ('source', Plane), ('output', Buffer), ('options', DetectionOptions)]
class Matching(C.Structure):
    _fields_ = [('generation', U), ('count', U), ('reference', Plane*7), ('frame', Plane*7),
        ('points', Buffer), ('output', Buffer), ('options', MatchingOptions)]

def detection():
    return Detection(101, Plane(Buffer(0x04000000, 320*240*2), 320, 240), Buffer(0x05000000, 128),
        DetectionOptions(4, 4, 24, 24, 24, 24, 64, 48, 2, 2, 64, 64, 0,
                         (U*3)(1, 8, 14), (U*2)(256, 20)))

def matching():
    r = Matching()
    r.generation, r.count = 102, 16
    width, height = 320, 240
    for i in range(5):
        for array, base in ((r.reference, 0x04000000), (r.frame, 0x04400000)):
            array[i] = Plane(Buffer(base+i*0x40000, width*height*2), width, height)
        width, height = (width+1)//2, (height+1)//2
    r.points, r.output = Buffer(0x05000000, 128), Buffer(0x05001000, 128)
    r.options = MatchingOptions(2, 2, 64, 64, (U*3)(1, 8, 14),
        (U*16)(4, 0, 0, 5, 5, 5, 5, 5, 32, 0, 16, 16, 8, 10, 160, 5070))
    return r

class StockRequests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.out = Path(__file__).resolve().parents[1]/'out/tests'
        cls.region = (0x02000000, 0x10000)
        wrappers = (
            'stock_registration_stack_align', 'stock_registration_stack_drain',
            'stock_registration_stack_wait', 'stock_registration_detect',
            'stock_registration_match', 'stock_registration_start_detection',
            'stock_registration_start_matching', 'stock_registration_poll',
            'stock_registration_cancel', 'stock_registration_report',
            'stock_registration_fit', 'stock_registration_options',
            'stock_registration_compact', 'stock_registration_retouch',
            'stock_registration_pyramid', 'stock_registration_native_detect',
            'stock_registration_native_match', 'stock_registration_start_native_detection',
            'stock_registration_start_native_matching', 'stock_registration_reduction',
            'stock_registration_start_reduction', 'stock_registration_poll_reduction',
            'stock_registration_cancel_reduction', 'stock_registration_report_reduction',
            'stock_registration_start_pyramid', 'stock_registration_poll_pyramid',
            'stock_registration_cancel_pyramid', 'stock_registration_report_pyramid',
            'stock_registration_warp', 'stock_registration_start_warp',
            'stock_registration_poll_warp', 'stock_registration_cancel_warp',
            'stock_registration_report_warp',
        )
        request = mod_ninja_probe.Request(
            libraries=('image-registration/x70-110',),
            units=(mod_ninja_probe.SourceUnit('stock-registration-test-client',
                str(Path(__file__).with_name('probe')), ('client.c',),
                include_libraries=('image-registration/x70-110',)),),
            target='x70-110', mode='runtime', region=cls.region,
            target_symbols=True, extern=wrappers, archive=str(archive()),
        )
        cls.build = mod_ninja_probe.build(request, root=ROOT/'out/tests/image-registration-probe')
        cls.manifest = json.loads((cls.build/'manifest.json').read_text())
        if cls.manifest['mode'] != 'probe':
            raise AssertionError('Stock request fixture must use a noninstallable probe')
        cls.elf = mod.read_elf((cls.build/'mods.elf').read_bytes())
        cls.image, _ = mod.region_image(cls.elf, *cls.region)
        cls.symbols = {name: symbol['value'] for name, symbol in cls.elf['symbols'].items()}

    def setUp(self):
        self.h = FirmwareHarness(firmware='x70-110', sections=('kernel0', 'section4', 'section5'),
            ram_fixture=(), payloads=[(self.region[0], self.image)], fetch_guard=True)
        self.h.attach(NativeNode('registration_windows', dict(kind='window-analysis',
            options=dict(arithmetic='y16_gradients_and_local_tracking', ticks_per_window=3),
            routes='routing'), ((0xfff42000,0xfff42840),)))
        self.receipts = []
        self.events = []
        self.prepare_error = self.wait_error = 0
        self.task = 0x1234

    def tearDown(self):
        self.out.mkdir(parents=True, exist_ok=True)
        (self.out/(self._testMethodName+'.json')).write_text(json.dumps(dict(
            limits=__doc__, calls=self.receipts, events=self.events), indent=2)+'\n')
        self.h.board.close()

    def call(self, name, *args, cpu=0):
        address = self.symbols.get(name, name)
        result = self.h.call(address, args, cpu=cpu, max_instructions=100000, record_stores=True)
        self.receipts.append(result)
        self.assertTrue(result['returned'], result['failure'])
        self.assertIsNone(result['failure'])
        value = result['return_value']
        return value if value < 0x80000000 else value - 0x100000000

    def words(self, address, n):
        return list(struct.unpack('<'+'I'*n, self.h.read(address, 4*n)))

    def upload(self, value):
        return self.h.alloc(C.sizeof(value), align=8, data=bytes(value))

    def registers(self):
        return self.h.board.state()['bus']['devices'][-1]['state']['registers']

    def test_detector_packet_and_original_stock_register_writes(self):
        r = detection()
        p = self.h.alloc(0x9c, data=b'\x5a'*0x9c)
        self.assertEqual(self.call('stock_registration_detect', self.upload(r), p), 0)
        expected = [320, 240, 0x4000000, 0x5000000, 4, 4, 24, 24, 24, 24, 64, 48,
                    2, 256, 64, 64, 0, 1, 8, 14, 256, 20, 16] + [0]*16
        self.assertEqual(self.words(p, 39), expected)
        self.call(0x10d0738, p)  # Original argument-preserving wrapper and packer.
        regs = self.registers()
        expected_registers = {0x10:0x4000000, 0x48:0x5000000, 0x50:319<<16|239,
            0x60:3<<16|3, 0x64:24<<16|24, 0x68:23<<16|23, 0x6c:63<<16|47,
            0x70:2<<16|256, 0x74:64<<16|64, 0x78:1<<16|8<<8|14,
            0x84:256<<16|20, 0x9c:15}
        for offset, value in expected_registers.items():
            self.assertEqual(regs[offset//4], value, hex(offset))
        self.assertEqual(regs[0], 0)  # No engine start or fake point output.
        self.assertEqual(regs[0x800//4:0x840//4], [0]*16)

    def test_matching_packet_original_stock_registers_and_size_appropriate_tuning(self):
        r = matching()
        p = self.h.alloc(0xec)
        self.assertEqual(self.call('stock_registration_match', self.upload(r), p), 0)
        w = self.words(p,59)
        self.assertEqual(w[:2], [320,240])
        self.assertEqual(w[2:9], [0x4000000+i*0x40000 for i in range(5)]+[0,0])
        self.assertEqual(w[9:16], [0x4400000+i*0x40000 for i in range(5)]+[0,0])
        self.assertEqual(w[16:26], [0x5000000,0x5001000,2,256,64,64,0,1,8,14])
        self.assertEqual(w[26:42], list(r.options.controls))
        self.assertEqual(w[42:], [16]+[0]*16)
        self.call(0x10d0748, p)
        regs = self.registers()
        expected = {0x50:319<<16|239, 0x70:2<<16|256, 0x74:64<<16|64,
            0x78:1<<16|8<<8|14, 0x88:0x40055555, 0x8c:32,
            0x90:16, 0x94:16<<24|8<<16|10, 0x98:160<<16|5070, 0x9c:15}
        for offset,value in expected.items():
            self.assertEqual(regs[offset//4], value, hex(offset))
        self.assertEqual(regs[0], 0)
        config = fixture_cfg()
        self.assertEqual(config[0x471c], r.options.controls[0])
        self.assertEqual(list(config[0x471d:0x4726]), list(r.options.controls)[1:10])

    def lifecycle(self):
        self.command = self.h.alloc(60, align=8)
        def stub(address, callback, label):
            self.h.stub(address, callback, label='Declared lifecycle-only boundary: '+label)
        def event(name, value=0):
            self.events.append(name)
            return value
        stub(0x9c19e0, lambda c:self.task, 'current task')
        stub(0x10d097c, lambda c:event('initialize',1), 'acquire/reset')
        def parameters(c):
            c.write(c.arg(0), struct.pack('<I',self.command))
            return event('get-command')
        stub(0x10d0a0c, parameters, 'command storage')
        # These two configuration wrappers and both MMIO packers stay original.
        stub(0x10d0a2c, lambda c:event('prepare-'+str(c.arg(0)),self.prepare_error), 'kernel subscription')
        def begin(c):
            self.assertEqual((c.arg(0),c.arg(1)), (self.words(self.command,15)[0],2))
            return event('begin')
        stub(0x10d0780, begin, 'DMA start; no fabricated pixels')
        stub(0x10d09a8, lambda c:event('wait',self.wait_error), 'cancel/unsubscribe')
        stub(0x10d0770, lambda c:event('release'), 'release hardware semaphore')

    def report(self):
        p = self.h.alloc(36)
        self.call('stock_registration_report',p)
        return self.words(p,9)

    def test_lifecycle_holds_buffers_until_completion_and_owner_release(self):
        self.lifecycle()
        p = self.upload(detection())
        self.assertEqual(self.call('stock_registration_start_detection',p),0)
        command = self.words(self.command,15)
        self.assertEqual(command[:14], [1,2,0x4000000,320,240,640,2,0x5000000,320,240,640,0,16,0])
        self.assertEqual(self.call('stock_registration_poll',101),1)
        self.assertEqual(self.call('stock_registration_cancel',100),-22)
        self.assertEqual(self.call('stock_registration_start_detection',p),-16)
        self.task += 1
        self.assertEqual(self.call('stock_registration_cancel',101),-1)
        self.task -= 1
        self.call(command[14])
        self.assertEqual(self.report()[:7], [101,1,16,1,1,0x4003,0x4003])
        self.assertEqual(self.call('stock_registration_poll',101),0)
        self.assertEqual(self.report()[4],0)
        self.assertEqual(self.events, ['initialize','get-command','prepare-1','begin','wait','release'])

    def test_prepare_failure_cancel_failure_and_cross_core_completion(self):
        self.lifecycle()
        self.prepare_error = 17
        p = self.upload(matching())
        self.assertEqual(self.call('stock_registration_start_matching',p),-5)
        self.assertEqual(self.report()[4],1)
        self.assertNotIn('begin',self.events)
        self.wait_error = 19
        self.assertEqual(self.call('stock_registration_cancel',102),-5)
        self.assertNotIn('release',self.events)
        self.wait_error = 0
        self.assertEqual(self.call('stock_registration_cancel',102),0)
        self.prepare_error = 0
        self.assertEqual(self.call('stock_registration_start_matching',p),0)
        self.call(self.words(self.command,15)[14],cpu=1)
        self.assertEqual(self.call('stock_registration_poll',102),-5)
        self.assertEqual(self.call('stock_registration_cancel',102,cpu=1),-1)
        self.assertEqual(self.call('stock_registration_cancel',102),0)

    def test_original_subscription_windows_completion_reset_and_handle_release(self):
        # Keep all original driver code from initialize to completion/wait.
        # Substitute only the kernel resource interfaces and the final start;
        # that start is observed without letting an unqualified pixel model run.
        events = []
        self.h.stub(0x9319c8, lambda c:events.append('acquire') or 0,
            label='Declared hardware semaphore/clock acquisition')
        self.h.stub(0x9c19e0, lambda c:0x1234,label='Declared initiating task')
        def subscribe(c):
            self.assertEqual(c.arg(0),0x3c)
            self.assertEqual(c.arg(1),0x10d0700)
            c.write(c.arg(2),struct.pack('<I',0xab))
            events.append('subscribe')
            return 0
        self.h.stub(0x919510,subscribe,label='Declared kernel boot-handle subscription')
        self.h.stub(0x919634,lambda c:events.append(('unsubscribe',c.arg(0))) or 0,
            label='Declared successful kernel boot-handle unsubscribe')
        self.h.stub(0x9c1300,lambda c:0,label='Declared kernel critical-section enter')
        self.h.stub(0x9c13d8,lambda c:0,label='Declared kernel critical-section leave')
        self.h.stub(0x10d0780,lambda c:events.append(('start',c.arg(0),c.arg(1))) or 0,
            label='Observe DMA start arguments; no pixels or IRQ synthesized')
        self.h.stub(0x10d0770,lambda c:events.append('release') or 0,
            label='Declared hardware semaphore/clock release')
        self.assertEqual(self.call('stock_registration_start_matching',self.upload(matching())),0)
        regs = self.registers()
        self.assertEqual(regs[0x104//4],0x10001)
        self.assertEqual(regs[0x184//4],0x10001)
        self.assertEqual(regs[0x1a8//4],16*8*4)
        self.assertEqual(regs[0x1f8//4],0x10000000)
        self.assertEqual(self.words(0x152b6dc,14),[2,2,0x4000000,320,240,640,2,0x4400000,320,240,640,0,16,0])
        self.assertEqual(self.call('stock_registration_poll',102),1)
        self.call(0x10d0700)  # Explicit external completion, not an emulated hardware IRQ.
        self.assertEqual(self.report()[:7],[102,2,16,1,1,0x4003,0x4003])
        self.assertEqual(self.registers()[0],0x10000)
        self.assertEqual(self.call('stock_registration_poll',102),0)
        self.assertEqual(events,['acquire','subscribe',('start',2,2),('unsubscribe',0xab),'release'])

    def test_invalid_spans_grid_fields_and_pyramid_leave_packets_untouched(self):
        for kind, changes in (
            ('detect', [('generation',0), ('source.storage.address',0x44000000),
                ('source.storage.bytes',153599), ('options.window_width',257),
                ('options.origin_x',300), ('options.thresholds.0',8),
                ('output.address',0x4000000), ('output.bytes',127)]),
            ('match', [('count',0), ('count',513), ('reference.1.width',156),
                ('frame.4.storage.address',0x4400000), ('options.controls.0',7),
                ('options.controls.8',64), ('options.controls.13',16), ('options.controls.10',192),
                ('output.address',0x5000000), ('points.bytes',127)])):
            for field,value in changes:
                with self.subTest(kind=kind,field=field):
                    r = detection() if kind=='detect' else matching()
                    parts = field.split('.')
                    obj = r
                    for part in parts[:-1]: obj = obj[int(part)] if part.isdigit() else getattr(obj,part)
                    if parts[-1].isdigit(): obj[int(parts[-1])] = value
                    else: setattr(obj,parts[-1],value)
                    size = 0x9c if kind=='detect' else 0xec
                    packet = self.h.alloc(size, data=b'\x5a'*size)
                    self.assertEqual(self.call('stock_registration_'+kind,self.upload(r),packet),-22)
                    self.assertEqual(self.h.read(packet,size),b'\x5a'*size)

if __name__=='__main__':
    unittest.main()
