"""Execute the real A32 helper ABI through Rust, with no firmware callees."""
import json
from pathlib import Path
import random
import struct
import unittest

ROOT=Path(__file__).resolve().parents[5]
from decomp.tools import mod, mod_ninja_probe as probe, mod_port
from toolchains.arm_runtime import archive
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source


def bits(value):return struct.unpack('<Q',struct.pack('<d',value))[0]
def floating(value):return struct.unpack('<d',struct.pack('<Q',value))[0]


class Arithmetic(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.work=ROOT/'.tools/compiler-runtime-tests/arm';cls.work.mkdir(parents=True,exist_ok=True)
        request=probe.Request(libraries=('compiler-runtime',),mode=None,
            region=(0x2000000,0x10000),keep=('.text.__aeabi_*',),
            extern=('__aeabi_dadd','__aeabi_ddiv','__aeabi_uldivmod','__aeabi_uidiv',
                    '__aeabi_uidivmod','__aeabi_idiv','__aeabi_idivmod','__aeabi_ui2d',
                    '__aeabi_i2d','__aeabi_f2d','__aeabi_dcmple'),archive=str(archive()))
        generation=probe.build(request,root=cls.work)
        manifest=json.loads((generation/'manifest.json').read_text())
        cls.undefined=set().union(*(mod_port.object_inputs(generation/item['file'])[0]
                                    for item in manifest['objects']))
        raw=(generation/'mods.elf').read_bytes()
        elf=mod.read_elf(raw);payload,_=mod.region_image(elf,0x2000000,0x10000)
        cls.symbols={n:s['value'] for n,s in elf['symbols'].items()}
        cls.allowed=((0x2000000,0x2000000+len(payload)),)
        cls.harness=FirmwareHarness(firmware=firmware_for_source(__file__), sections=('section4',),ram_fixture=(),payloads=((0x2000000,payload),),fetch_guard=True)
        cls.receipts=[]

    @classmethod
    def tearDownClass(cls):
        (cls.work/'calls.json').write_text(json.dumps(cls.receipts,indent=2)+'\n')

    def call(self,name,args):
        sentinels={f'r{i}':0x12340000+i for i in range(4,12)}
        r=self.harness.call(self.symbols[name],args=tuple(v&0xffffffff for v in args),
                            registers=sentinels,max_instructions=4000,allowed_code=self.allowed)
        self.receipts.append(dict(name=name,args=args,result=r))
        self.assertTrue(r['returned'])
        for n,v in sentinels.items():self.assertEqual(r['registers'][n],v)
        self.assertFalse(r['breakpoints'])
        return r['registers']['r0'] | (r['registers']['r1']<<32)

    def test_helpers_have_no_external_runtime_or_firmware_dependencies(self):
        self.assertEqual(self.undefined,set())

    def test_pinned_archive_soft_float_and_long_division_execute_without_firmware(self):
        words=lambda n:(n&0xffffffff,n>>32)
        for a,b in ((1.5,2.25),(-1.0,4.0),(0.125,0.5),(1e100,1e99)):
            for name,expected in (('__aeabi_dadd',a+b),('__aeabi_ddiv',a/b)):
                with self.subTest(name=name,a=a,b=b):
                    self.assertEqual(self.call(name,words(bits(a))+words(bits(b))),bits(expected))
        for numerator,denominator in ((2**63+7,2**32-1),(2**64-1,3),(1,2),(0,1)):
            self.assertEqual(self.call('__aeabi_uldivmod',words(numerator)+words(denominator)),numerator//denominator)
            registers=self.receipts[-1]['result']['registers']
            self.assertEqual(registers['r2']|(registers['r3']<<32),numerator%denominator)

    def test_unsigned_division_edges_and_deterministic_random_inputs(self):
        rng=random.Random(0xabc)
        pairs=[(n,d) for n in (0,1,2,0x7fffffff,0x80000000,0xffffffff)
               for d in (0,1,2,3,0x7fffffff,0x80000000,0xffffffff)]
        pairs += [(rng.getrandbits(32),rng.getrandbits(32)) for _ in range(120)]
        for n,d in pairs:
            with self.subTest(n=n,d=d):self.assertEqual(self.call('__aeabi_uidiv',(n,d))&0xffffffff,
                n//d if d else 0xffffffff if n else 0)

    def test_unsigned_divmod_returns_quotient_and_remainder_in_r0_r1(self):
        rng=random.Random(0xabc1)
        pairs=[(n,d) for n in (0,1,2,0x7fffffff,0x80000000,0xffffffff)
               for d in (0,1,2,3,0x7fffffff,0x80000000,0xffffffff)]
        pairs += [(rng.getrandbits(32),rng.getrandbits(32)) for _ in range(120)]
        for n,d in pairs:
            quotient=n//d if d else 0xffffffff if n else 0
            remainder=n%d if d else 0  # The ABI permits zero on division by zero.
            with self.subTest(n=n,d=d):
                self.assertEqual(self.call('__aeabi_uidivmod',(n,d)),(remainder<<32)|quotient)

    def test_signed_divmod_returns_quotient_and_remainder_in_r0_r1(self):
        rng=random.Random(0x1d1f)
        values=[0,1,-1,2,-2,2147483647,-2147483648]
        pairs=[(n,d) for n in values for d in values]
        signed=lambda v:v if v<2**31 else v-2**32
        pairs += [(signed(rng.getrandbits(32)),signed(rng.getrandbits(32))) for _ in range(120)]
        for n,d in pairs:
            quotient=(abs(n)//abs(d))*(-1 if (n<0)!=(d<0) else 1) if d else (
                -2147483648 if n<0 else 2147483647 if n else 0)
            remainder=n-quotient*d if d else 0
            expected=((remainder&0xffffffff)<<32)|(quotient&0xffffffff)
            with self.subTest(n=n,d=d):self.assertEqual(self.call('__aeabi_idivmod',(n,d)),expected)
            with self.subTest(division=(n,d)):
                self.assertEqual(self.call('__aeabi_idiv',(n,d))&0xffffffff,quotient&0xffffffff)

    def test_signed_and_unsigned_integer_widening_is_exact(self):
        rng=random.Random(0x1d2d)
        values=[0,1,2,3,0x7fffffff,0x80000000,0xffffffff]+[rng.getrandbits(32) for _ in range(120)]
        for value in values:
            for name,number in [('__aeabi_ui2d',value),('__aeabi_i2d',value if value<2**31 else value-2**32)]:
                with self.subTest(name=name,value=value):self.assertEqual(self.call(name,(value,)),bits(float(number)))

    def test_float_widening_handles_subnormals_infinities_and_nan_payloads(self):
        rng=random.Random(0xf2d)
        values=[0,0x80000000,1,0x80000001,0x7fffff,0x800000,0x3f800000,0x7f7fffff,
                0x7f800000,0xff800000,0x7f800001,0xffc12345]+[rng.getrandbits(32) for _ in range(120)]
        for value in values:
            exponent=(value>>23)&255;fraction=value&0x7fffff
            expected=(((value&0x80000000)<<32)|0x7ff8000000000000|(fraction<<29)
                      if exponent==255 and fraction else bits(float(struct.unpack('<f',struct.pack('<I',value))[0])))
            with self.subTest(value=hex(value)):self.assertEqual(self.call('__aeabi_f2d',(value,)),expected)

    def test_ordered_double_comparison_handles_signed_zeros_nans_and_subnormals(self):
        rng=random.Random(0xdc0)
        values=[0,2**63,1,2**63+1,bits(1.0),bits(-1.0),bits(float('inf')),bits(-float('inf')),
                0x7ff0000000000001,0xfff8000000001234]
        pairs=[(a,b) for a in values for b in values]+[(rng.getrandbits(64),rng.getrandbits(64)) for _ in range(100)]
        for a,b in pairs:
            with self.subTest(a=hex(a),b=hex(b)):
                self.assertEqual(self.call('__aeabi_dcmple',(a&0xffffffff,a>>32,b&0xffffffff,b>>32))&0xffffffff,
                                 int(floating(a)<=floating(b)))


if __name__=='__main__':unittest.main()
