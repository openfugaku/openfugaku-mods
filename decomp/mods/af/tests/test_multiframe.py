"""Built ARM PD retry protocol through FirmwareHarness with explicit providers.

Hardware jobs, RAW completion and RTOS waits are declared here; stock memory
and buffer-clearing routines execute. Whole-firmware measurements use the
shared benchmark separately. No camera/USB actions or generated evidence.
"""
import json
import os
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source


class MultiFrame(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        directory = (Path(os.environ['AF_PD_BUILD_DIR']) if 'AF_PD_BUILD_DIR' in os.environ else
                     modtest.runtime('af'))
        cls.manifest = json.loads((directory / 'manifest.json').read_text())
        cls.symbols = {s['name']: int(s['address'], 16) for s in cls.manifest['symbols']}
        cls.payloads = [(int(r['address'], 16), (directory / r['file']).read_bytes()) for r in cls.manifest['regions']]
        with (directory / 'mods.elf').open('rb') as stream:
            cls.private = {s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
                           if s.name in ('pd', 'pd_raw')}

    def fixture(self, enabled=1, frames=3, mode=6, state=2, flags=0x100, category=2, count=1, processing=0, paired=0):
        h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5'), ram_fixture=(), payloads=self.payloads)
        s = self.symbols
        def put(address, data):
            if any(base <= (address & ~0x40000000) < base + len(payload) for base, payload in self.payloads):
                h.replace_payload(address & ~0x40000000, data, reason='Explicit multi-frame fixture input')
            else:
                h.write(address, data)
        def call(name, *args):
            result = h.call(s[name], args, max_instructions=1000000, record_stores=True)
            self.assertTrue(result['returned'], result)
            return result['return_value']
        put(s['af_candidate'], struct.pack('<i', enabled))
        put(s['af_candidate'] + 28, struct.pack('<i', frames))
        put(s['af_candidate'] + 136, struct.pack('<i', paired))
        self.assertEqual(call('af_setup', s['af_candidate']), 0)
        buffers, areas, parameters, completion, correlation, combine, selection = [h.alloc(size) for size in
            (0x37500, 0x1b98, 0x1d4, 40, 16, 24, 0x74)]
        groups = [buffers + 0x2310, buffers + 0x2f10]
        put(areas, struct.pack('<iiB', category, mode, count))
        put(areas+12, struct.pack('<I',processing))
        put(0x15f7c24, struct.pack('<4I', 0x1249a3c, parameters, areas, buffers))
        output = h.alloc(0x50)
        put(output, struct.pack('<5I',0x44071800,0x44071800,5120,329,1))
        put(0x15ecb38,struct.pack('<I',1))
        put(0x15ecbb8,struct.pack('<I',output))
        # Opaque packet words are distinct cookies, not simulated drive
        # settings. The provider checks preservation outside the three
        # fields that a stationary private RAW retry is allowed to change.
        raw_packet = list(range(0x31,0x45))
        raw_packet[13:15] = [1,25]
        raw_packet[19] = output
        put(0x162e0a8,struct.pack('<20I',*raw_packet))
        put(completion, struct.pack('<10I', 80, 0, 10, 41, 0, 1, 1, 1, 1, 0))
        put(combine, struct.pack('<6I', parameters, mode, *groups, buffers+0x2290, selection))
        control = dict(time=0, fresh=True, succeed_at=2, job_count=0, timeout=False, samples=[], dispatches=[],
                       frame_cost=7, saturation=5, first_state=state, flags=flags, corrupt=False,
                       scaling_categories=[], extra_a_state=2, cancel_retires=True,
                       extra_defocus=0, extra_lines=2,
                       first_target=120 if paired else 0,
                       submissions=[], cancellations=0)
        h.stub(self.symbols['FM_TimerClock_milliseconds'], lambda _c: control['time'])
        def sleep(c):
            control['time'] += 10
            if control['fresh']:
                c.write(self.private['pd_raw'], struct.pack('<I', c.u32(self.private['pd_raw'])+1))
                c.write(self.private['pd']+8,bytes(4))
            return 0
        h.stub(0x9c1a10, sleep)
        h.stub(0x9df298, 0)
        h.stub(0x1347f6c, 0)
        h.stub(0x12fdcf8, 0)
        def submit(c):
            packet = struct.unpack('<20I',c.read(c.arg(2),0x50))
            self.assertEqual(packet[13:15],(0,0))
            self.assertEqual(packet[:13]+packet[15:19],tuple(raw_packet[:13]+raw_packet[15:19]))
            self.assertNotEqual(packet[19],output)
            control['submissions'].append((c.arg(2),c.arg(1)))
            return 0
        h.stub(0x12f78e4,submit)
        def cancel(c):
            control['cancellations'] += 1
            if control['cancel_retires']:
                c.write(self.private['pd']+8,bytes(4))
            return 0
        h.stub(0x12f7954,cancel)
        h.stub(0x92fa38, 0)
        h.stub(0x9c20d0, lambda c: 0xffffffce if control['timeout'] else 0)
        def extract(c):
            words = struct.unpack('<31I', c.read(c.arg(1), 124))
            control['job_count'] += 1
            curve, totals, saturation = words[11:14]
            c.write(curve, struct.pack('<41I', *([control['frame_cost']] * 41)))
            c.write(totals, struct.pack('<2I', 1000, 1200))
            c.write(saturation, struct.pack('<2I', control['saturation'], control['saturation']))
            if control['corrupt']:
                c.write(completion, struct.pack('<I', 79))
            return 0
        h.stub(0x12129dc, extract)
        def loader(c):
            handler, payload = c.arg(1), c.arg(2)
            control['dispatches'].append(handler)
            if handler == 0x134cb5c:
                control['scaling_categories'].append(c.u32(payload))
            if handler == 0x134a20c:
                group = c.u32(payload+12)
                control['samples'].append((c.u32(group+0x24), c.u32(group+0x868)))
                status = control['extra_a_state'] if group == groups[0] and control['job_count'] else 2
                c.write(group+0xb54, struct.pack('<I', status))
                c.write(group+0xb58, struct.pack('<i', control['extra_defocus']))
                c.write(group+0xab8, struct.pack('<I', control['extra_lines']))
            elif handler == 0x134ac34:
                attempts = control['dispatches'].count(handler)
                status = control['first_state'] if attempts == 1 else (0 if attempts >= control['succeed_at'] else 2)
                c.write(selection+4, struct.pack('<I', status))
                c.write(selection+0x38, struct.pack('<I', control['flags']))
                c.write(selection+0xc,struct.pack('<h',control['first_target']))
            return 0
        h.stub(0x1347f5c, loader)
        call('FM_FocusExr2_exposed')
        call('FM_FocusExr2_measureStart', buffers)
        for index, group in enumerate(groups):
            if mode == 0 and index == 1 or mode == 1 and index == 0:
                continue
            for job in range(8):
                request = h.alloc(124)
                words = [0]*31
                words[:2] = [0x44071800]*2
                words[11] = group+0x24+(job//4)*0x3e8+(job%4)*200
                words[12] = group+0x860+(job%4)*0x94+(job//4)*16
                words[13] = words[12]+8
                put(request, struct.pack('<31I', *words))
                call('FM_FocusExr2_job', 0x1348064, request)
            put(correlation, struct.pack('<IIHHI', parameters, completion, 150, 0, group))
            call('FM_FocusExr2_groupRead', 7, 0x134a20c, correlation, 16)
        control['job_count'] = 0
        control['samples'].clear()
        return h, put, call, control, buffers, groups, combine, selection

    def diag(self, h):
        return struct.unpack('<10I', h.read(self.symbols['af_pd'], 40))

    def test_verified_hook_words(self):
        expected = {0x134817c:0xebffff16, 0x13484c4:0xebfb2944, 0x1348628:0xebfffe4b,
                    0x1348740:0xebfffe05, 0x1348030:0xebd9e826,
                    0x12fde60:0xebffffa4,0x12fdf30:0xebffff70}
        actual = {int(w['address'],16):int(w['old'],16) for w in self.manifest['words']}
        self.assertEqual({a:actual[a] for a in expected}, expected)
        h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0','section4','section5'), ram_fixture=())
        for address, word in expected.items():
            self.assertEqual(h.read(address,4), struct.pack('<I',word))

    def test_disabled_success_marginal_and_other_failures_do_not_retry(self):
        for config in ({'enabled':0}, {'state':0}, {'state':1}, {'flags':0x40}, {'flags':0x300},
                       {'category':4}, {'count':6}):
            with self.subTest(config=config):
                h, put, call, control, buffers, groups, combine, selection = self.fixture(**config)
                before = [h.read(g,0xb90) for g in groups]
                call('FM_FocusExr2_combine',7,0x134ac34,combine,24)
                self.assertEqual(control['job_count'],0)
                self.assertEqual([h.read(g,0xb90) for g in groups],before)

    def test_two_three_frames_and_once_per_frame_b_scaling(self):
        for frames, mode in ((2,6),(3,6),(3,0),(3,1)):
            h, put, call, control, buffers, groups, combine, selection = self.fixture(frames=frames,mode=mode)
            control['succeed_at'] = frames
            call('FM_FocusExr2_combine',7,0x134ac34,combine,24)
            group_count = 2 if mode == 6 else 1
            self.assertEqual(control['job_count'],8*group_count*(frames-1))
            self.assertEqual(control['samples'],[(7*n,5) for n in range(2,frames+1) for _ in range(group_count)])
            self.assertEqual(control['dispatches'].count(0x134cb5c),frames-1 if mode == 6 else 0)
            self.assertEqual(self.diag(h)[:3],(frames,frames-1,1))
            self.assertEqual(h.read(selection+4,4),bytes(4))

    def test_pair_keeps_first_result_when_sum_fails_confidence(self):
        for defocus,status,lines in ((0,2,2),(161,0,2),(0,0,1)):
            h,put,call,control,buffers,groups,combine,selection=self.fixture(frames=2,state=0,flags=0,paired=1)
            control.update(extra_defocus=defocus,extra_a_state=status,extra_lines=lines)
            call('FM_FocusExr2_combine',7,0x134ac34,combine,24)
            self.assertEqual(control['job_count'],8)
            self.assertEqual(h.read(selection+4,4),bytes(4))
            self.assertEqual(self.diag(h)[7],0)

    def test_pair_uses_full_stock_qualified_sum_and_restores_mode(self):
        h,put,call,control,buffers,groups,combine,selection=self.fixture(frames=2,state=0,flags=0,paired=1)
        control.update(extra_a_state=0,extra_defocus=30)
        call('FM_FocusExr2_combine',7,0x134ac34,combine,24)
        self.assertEqual(self.diag(h)[7],1)
        self.assertEqual(h.read(combine+4,4),struct.pack('<I',6))

    def test_pair_refines_a_without_a_first_frame_b_capture(self):
        h,put,call,control,buffers,groups,combine,selection=self.fixture(frames=2,state=0,flags=0,paired=1,mode=0)
        put(combine+4,struct.pack('<I',6))
        control.update(extra_a_state=0,extra_defocus=30)
        call('FM_FocusExr2_combine',7,0x134ac34,combine,24)
        self.assertEqual(control['job_count'],8)
        self.assertEqual(self.diag(h)[7],1)
        self.assertEqual(h.read(combine+4,4),struct.pack('<I',6))

    def test_pair_leaves_b_only_requests_stock(self):
        h,put,call,control,buffers,groups,combine,selection=self.fixture(frames=2,state=0,flags=0,paired=1,mode=1)
        call('FM_FocusExr2_combine',7,0x134ac34,combine,24)
        self.assertEqual(control['job_count'],0)

    def test_rec_first_area_failure_and_caf_callback_scope(self):
        h,put,call,control,buffers,groups,combine,selection = self.fixture(category=0,count=6,processing=2)
        call('FM_FocusExr2_combine',7,0x134ac34,combine,24)
        self.assertEqual(self.diag(h)[2],1)
        self.assertEqual(control['job_count'],16)
        self.assertEqual(control['scaling_categories'],[0])
        h,put,call,control,buffers,groups,combine,selection = self.fixture()
        put(0x15f7c24,bytes(4))
        call('FM_FocusExr2_measureStart',buffers)
        call('FM_FocusExr2_combine',7,0x134ac34,combine,24)
        self.assertEqual(control['job_count'],0)

    def test_usable_extra_group_a_stops_before_group_b(self):
        h,put,call,control,buffers,groups,combine,selection = self.fixture()
        control['extra_a_state'] = 0
        call('FM_FocusExr2_combine',7,0x134ac34,combine,24)
        self.assertEqual(control['job_count'],8)
        self.assertEqual(control['samples'],[(14,5)])
        self.assertEqual(control['scaling_categories'],[])
        self.assertEqual(self.diag(h)[:3],(2,1,1))

    def test_no_fresh_frame_timeout_shape_and_overflow_restore_original(self):
        for field,value,reason in (('fresh',False,1),('timeout',True,3),('corrupt',True,2),('frame_cost',0x20000000,4)):
            h,put,call,control,buffers,groups,combine,selection = self.fixture()
            control[field] = value
            before = [h.read(g,0xb90) for g in groups]
            call('FM_FocusExr2_combine',7,0x134ac34,combine,24)
            self.assertEqual([h.read(g,0xb90) for g in groups],before)
            self.assertEqual(h.read(selection+4,4),struct.pack('<I',2))
            self.assertEqual(self.diag(h)[5],reason)
            self.assertLessEqual(self.diag(h)[4],80)

    def test_late_raw_callback_preserves_pending_request_across_next_press(self):
        h,put,call,control,buffers,groups,combine,selection = self.fixture()
        control.update(fresh=False,cancel_retires=False)
        call('FM_FocusExr2_combine',7,0x134ac34,combine,24)
        self.assertEqual(control['cancellations'],1)
        self.assertEqual(len(control['submissions']),1)
        request,done = control['submissions'][0]
        packet = h.read(request,0x50)
        output = struct.unpack_from('<I',packet,0x4c)[0]
        output_before = h.read(output,0x50)
        self.assertEqual(h.read(self.private['pd']+8,4),struct.pack('<I',1))
        self.assertEqual(self.diag(h)[5],1)
        self.assertEqual(self.diag(h)[4],80)

        call('FM_FocusExr2_measureStart',buffers)
        call('FM_FocusExr2_combine',7,0x134ac34,combine,24)
        self.assertEqual(h.read(self.symbols['af_pd']+40,4),struct.pack('<I',8))
        self.assertEqual(len(control['submissions']),1)
        self.assertEqual(h.read(request,0x50),packet)
        self.assertEqual(h.read(output,0x50),output_before)

        # Publish a declared late completion, then execute the actual saved
        # callback. A subsequent press can use private storage only afterward.
        call('FM_FocusExr2_exposed')
        result = h.call(done,(0,),max_instructions=1000000,record_stores=True)
        self.assertTrue(result['returned'],result)
        self.assertEqual(h.read(self.private['pd']+8,4),bytes(4))
        call('FM_FocusExr2_measureStart',buffers)
        self.assertEqual(h.read(self.symbols['af_pd']+40,4),bytes(4))


if __name__ == '__main__':
    unittest.main()
