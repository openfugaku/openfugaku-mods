"""Native failed-PD recovery: preserve validity, one step, and stock framing."""
import json
from pathlib import Path
import struct
import sys
import unittest

from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source

# Stock configuration_adjust_direction_word (0x9e4884,
# app/settings/configuration_mode_limit_lookup.c): forward=1/reverse=0 adds the
# cfg 190f8 offset, forward=0/reverse=1 subtracts it, anything else is identity.
# 21 is the donor fixture's declared offset.
FRAME_OFFSET = 21
def stock_adjust(c):
    value = c.arg(0) & 0xffff
    value -= 0x10000 if value & 0x8000 else 0
    if c.arg(1) == 1 and c.arg(2) == 0: value += FRAME_OFFSET
    elif c.arg(1) == 0 and c.arg(2) == 1: value -= FRAME_OFFSET
    value &= 0xffff
    return (value - 0x10000 if value & 0x8000 else value) & 0xffffffff
# Stock S1 limits captured on the X70.
STOCK_UPPER, STOCK_LOWER = 1146, -256


class PdEstimate(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        directory = modtest.runtime('af')
        cls.manifest = json.loads((directory/'manifest.json').read_text())
        cls.symbols = {s['name']:int(s['address'],16) for s in cls.manifest['symbols']}
        cls.payloads = tuple((int(r['address'],16),(directory/r['file']).read_bytes()) for r in cls.manifest['regions'])

    def fixture(self, anchor=False, limits=(STOCK_UPPER, STOCK_LOWER)):
        h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0','section4','section5'),ram_fixture=(),payloads=self.payloads)
        s = self.symbols
        schema = next(v for v in self.manifest['symbols'] if v['name']=='af_schema')
        for offset in range(0,schema['size'],24):
            name,_,_,_,field,_ = struct.unpack('<IiiiIi',h.read(s['af_schema']+offset,24))
            key = h.read(name,48).split(b'\0')[0].decode()
            if key=='pd_estimate_recovery' or (anchor and key=='anchor_recovery'):
                h.replace_payload(s['af_candidate']+field,struct.pack('<i',1),reason='Declared AF configuration fixture')
        result=h.call(s['af_setup'],(s['af_candidate'],),max_instructions=100000)
        self.assertTrue(result['returned'],result)
        self.assertEqual(result['return_value'],0)
        work=h.alloc(0xa60c0)
        h.write(0x162db70,struct.pack('<I',work))
        h.write(0x162dbac,b'\1')
        h.write(0x162fd48,struct.pack('<I',2))
        h.write(0x162dff4,struct.pack('<I',4))
        h.write(0x162e132,struct.pack('<h',500))
        h.write(0x162e134,struct.pack('<I',2))
        for group in range(2):
            base=work+0x60+0x2334+group*0xc00
            h.write(base+0x820,struct.pack('<I',41))
            for line in range(4): h.write(base+0x83c+line*0x94+0x84,struct.pack('<IIii',0x80,0,32767,0))
        h.write(0x162db9c,struct.pack('<hh',*limits))
        h.stub(0x9e4884,stock_adjust,label='Declared stock command/internal frame conversion')
        h.stub(0x124acf4,0) # Stock decision supplies the explicit state above.
        return h,work

    def lines(self,h,work,values,group=0):
        for line,(flags,shift,fixed) in enumerate(values):
            h.write(work+0x60+0x2334+group*0xc00+0x83c+line*0x94+0x84,struct.pack('<IIii',flags,0,shift,fixed))

    def decide(self,h):
        result=h.call(self.symbols['x70_af_decide'],(),max_instructions=100000)
        self.assertTrue(result['returned'],result)
        return struct.unpack('<I',h.read(0x162dff4,4))[0]

    def test_unscaled_truncation_and_one_step_with_anchor_enabled(self):
        h,work=self.fixture(anchor=True)
        self.lines(h,work,[(0,100,-100*65536-32768),(0,868,-100*65536-32768),
                           (4,100,-100*65536-32768),(0x44,868,-100*65536-32768)])
        self.assertEqual(self.decide(h),0)
        self.assertEqual(struct.unpack('<h',h.read(0x162dba4,2))[0],400)
        self.assertEqual(struct.unpack('<I',h.read(0x162dba8,4))[0],2)
        h.write(0x162dbac,b'\2');h.write(0x162dff4,struct.pack('<I',4))
        self.assertEqual(self.decide(h),4)
        self.assertEqual(struct.unpack('<I',h.read(self.symbols['af_pd_estimate']+8,4))[0],1)

    def test_b_fallback_when_a_does_not_agree(self):
        h,work=self.fixture()
        self.lines(h,work,[(0,100,65536),(0,869,65536)])
        self.lines(h,work,[(0,-100,-10*65536),(0,-150,-20*65536)],group=1)
        self.assertEqual(self.decide(h),0)
        self.assertEqual(struct.unpack('<h',h.read(0x162dba4,2))[0],485)
        self.assertEqual(struct.unpack('<I',h.read(self.symbols['af_pd_estimate']+12,4))[0],1)

    def test_valid_marginal_later_and_motion_lines_stay_stock(self):
        for state,count,flags in [(0,1,0),(1,1,0),(2,2,0),(2,1,0x200)]:
            with self.subTest(state=state,count=count,flags=flags):
                h,work=self.fixture()
                self.lines(h,work,[(flags,100,-100*65536),(flags,110,-100*65536)])
                h.write(0x162fd48,struct.pack('<I',state));h.write(0x162dbac,bytes([count]))
                self.assertEqual(self.decide(h),4)

    def test_no_agreement_or_single_line_stays_stock(self):
        for values in [[(0,100,65536)],[(0,100,65536),(0,869,65536)],
                       [(4,100,65536),(0x44,110,65536)],
                       [(0,100,65536),(0x40,110,65536)]]:
            h,work=self.fixture();self.lines(h,work,values)
            self.assertEqual(self.decide(h),4)


def target(h):
    return struct.unpack('<h',h.read(0x162dba4,2))[0]


class PdEstimateFocusLimits(unittest.TestCase):
    """The default-on estimate never commands a target beyond the stock limits.

    Stock s54_decide_s1_hybrid_outcome converts its target to frame 1, clamps
    it to [lower, upper] (hybrid +0xd2/+0xd0) and converts back; the estimate
    uses the same bound (limits.c). Limits are read per press, so the macro
    and normal ranges are whatever the stock limit query published."""

    setUpClass = classmethod(PdEstimate.setUpClass.__func__)
    fixture = PdEstimate.fixture
    lines = PdEstimate.lines
    decide = PdEstimate.decide

    def estimate(self, origin, defocus, direction=2, limits=(STOCK_UPPER, STOCK_LOWER)):
        h,work=self.fixture(limits=limits)
        h.write(0x162e132,struct.pack('<h',origin))
        h.write(0x162e134,struct.pack('<I',direction))
        h.write(0x162dba4,struct.pack('<h',321)) # stock's own outcome-4 target
        self.lines(h,work,[(0,100,defocus*65536),(0,110,defocus*65536)])
        return h,self.decide(h)

    def log(self,h):
        values=struct.unpack('<5I2i2Ii',h.read(self.symbols['af_pd_estimate'],40))
        return dict(spent=values[0],estimates=values[2],target=values[5],
                    clamped=values[7],declined=values[8],unbounded=values[9])

    def test_in_range_and_at_limits_are_unchanged(self):
        for origin,defocus,expected in [(500,-100,400),(500,STOCK_UPPER-500,STOCK_UPPER),
                                        (0,STOCK_LOWER,STOCK_LOWER),(-26,-93,-119)]:
            with self.subTest(origin=origin,defocus=defocus):
                h,outcome=self.estimate(origin,defocus)
                self.assertEqual(outcome,0)
                self.assertEqual(target(h),expected)
                self.assertEqual(self.log(h)['clamped'],0)

    def test_beyond_each_limit_drives_to_that_limit_and_remeasures(self):
        for origin,defocus,expected in [(500,1000,STOCK_UPPER),(500,STOCK_UPPER-499,STOCK_UPPER),
                                        (-100,-500,STOCK_LOWER),(0,STOCK_LOWER-1,STOCK_LOWER)]:
            with self.subTest(origin=origin,defocus=defocus):
                h,outcome=self.estimate(origin,defocus)
                self.assertEqual(outcome,0) # stock outcome 0: drive, then a stock PD measurement
                self.assertEqual(target(h),expected)
                log=self.log(h)
                self.assertEqual((log['clamped'],log['estimates'],log['spent']),(1,1,1))
                self.assertEqual(log['unbounded'],origin+defocus)
                # The second failure belongs to stock: contrast, no second estimate.
                h.write(0x162dbac,b'\2');h.write(0x162dff4,struct.pack('<I',4))
                self.assertEqual(self.decide(h),4)
                self.assertEqual(target(h),expected)

    def test_limits_apply_in_the_stock_internal_frame(self):
        # Direction 0 commands are 21 pulses above internal (frame 1) pulses.
        h,outcome=self.estimate(500,1000,direction=0)
        self.assertEqual((outcome,target(h)),(0,STOCK_UPPER+FRAME_OFFSET))
        h,outcome=self.estimate(500,STOCK_UPPER+FRAME_OFFSET-500,direction=0)
        self.assertEqual((outcome,target(h),self.log(h)['clamped']),(0,STOCK_UPPER+FRAME_OFFSET,0))
        h,outcome=self.estimate(0,-1000,direction=0)
        self.assertEqual((outcome,target(h)),(0,STOCK_LOWER+FRAME_OFFSET))

    def test_range_switch_uses_the_published_per_press_limits(self):
        # Synthetic narrower (normal) and wider (macro) near limits: the same
        # estimate is bounded by whichever pair stock published for the press.
        for limits,expected,clamped in [((700,STOCK_LOWER),700,1),((STOCK_UPPER,STOCK_LOWER),900,0)]:
            with self.subTest(limits=limits):
                h,outcome=self.estimate(500,400,limits=limits)
                self.assertEqual((outcome,target(h),self.log(h)['clamped']),(0,expected,clamped))

    def test_no_move_or_no_interval_falls_to_stock_contrast(self):
        # Already parked at the limit: a clamped estimate would not move.
        for origin,defocus,limits in [(STOCK_UPPER,300,(STOCK_UPPER,STOCK_LOWER)),
                                      (STOCK_LOWER,-300,(STOCK_UPPER,STOCK_LOWER)),
                                      (500,-100,(-10,10))]:
            with self.subTest(origin=origin,limits=limits):
                h,outcome=self.estimate(origin,defocus,limits=limits)
                self.assertEqual(outcome,4)
                self.assertEqual(target(h),321)
                log=self.log(h)
                self.assertEqual((log['spent'],log['estimates'],log['declined']),(0,0,1))

    def test_sixteen_bit_overflow_never_wraps(self):
        for origin,defocus in [(500,32767),(-500,-32768),(32767,1),(-32768,-1)]:
            with self.subTest(origin=origin,defocus=defocus):
                h,outcome=self.estimate(origin,defocus)
                self.assertEqual(outcome,4)
                self.assertEqual(target(h),321)
                self.assertEqual(self.log(h)['estimates'],0)

    def test_shared_bound_directly(self):
        h,_=self.fixture()
        bounded=h.alloc(4)
        def bound(value,direction=2):
            h.write(bounded,struct.pack('<i',0x5a5a))
            result=h.call(self.symbols['af_bound_s1_target'],(value&0xffffffff,direction,bounded),max_instructions=10000)
            self.assertTrue(result['returned'],result)
            return result['return_value'],struct.unpack('<i',h.read(bounded,4))[0]
        for value,expected in [(0,(0,0)),(STOCK_UPPER,(0,STOCK_UPPER)),(STOCK_LOWER,(0,STOCK_LOWER)),
                               (STOCK_UPPER+1,(1,STOCK_UPPER)),(STOCK_LOWER-1,(1,STOCK_LOWER)),
                               (32767,(1,STOCK_UPPER)),(-32768,(1,STOCK_LOWER)),
                               (32768,(2,0x5a5a)),(-32769,(2,0x5a5a)),(0x7fffffff,(2,0x5a5a))]:
            with self.subTest(value=value):
                self.assertEqual(bound(value),expected)
        self.assertEqual(bound(32767,0),(1,STOCK_UPPER+FRAME_OFFSET))
        self.assertEqual(bound(-32768,0),(1,STOCK_LOWER+FRAME_OFFSET))
