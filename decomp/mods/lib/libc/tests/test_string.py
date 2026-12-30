"""Run the freestanding byte/string operations on ARM with guarded payloads."""
import json
from pathlib import Path
import unittest

ROOT=Path(__file__).resolve().parents[5]
from decomp.tools import mod
from decomp.tools import mod_port
from decomp.tools import mod_ninja_probe
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source


class Strings(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.work=ROOT/'.tools/libc-tests/arm';cls.work.mkdir(parents=True,exist_ok=True)
        request=mod_ninja_probe.Request(libraries=('libc',),mode=None,
            region=(0x2000000,0x10000),keep=('.text','.text.*'))
        cls.build=mod_ninja_probe.build(request)
        manifest=json.loads((cls.build/'manifest.json').read_text())
        if manifest['mode']!='probe':
            raise AssertionError('libc probe did not return a probe generation')
        objects=manifest['objects']
        if any(mod_port.object_inputs(cls.build/item['file'])[0] for item in objects):
            raise AssertionError('libc has external dependencies')
        raw=(cls.build/'mods.elf').read_bytes()
        (cls.work/'libc.elf').write_bytes(raw)
        elf=mod.read_elf(raw);payload,_=mod.region_image(elf,0x2000000,0x10000)
        cls.symbols={n:s['value'] for n,s in elf['symbols'].items()}
        cls.allowed=((0x2000000,0x2000000+len(payload)),)
        cls.h=FirmwareHarness(firmware=firmware_for_source(__file__), sections=('section4',),ram_fixture=(),
            payloads=((0x2000000,payload),),fetch_guard=True)
        cls.buffer=cls.h.alloc(4096,data=bytes(4096))
        cls.receipts=[]

    @classmethod
    def tearDownClass(cls):
        (cls.work/'calls.json').write_text(json.dumps(cls.receipts,indent=2)+'\n')

    def call(self,name,*args):
        sentinels={f'r{i}':0x98760000+i for i in range(4,12)}
        r=self.h.call(self.symbols[name],args=args,registers=sentinels,
                      max_instructions=10000,allowed_code=self.allowed)
        self.receipts.append(dict(name=name,args=args,result=r))
        self.assertTrue(r['returned'])
        for n,v in sentinels.items():self.assertEqual(r['registers'][n],v)
        return r['registers']['r0']

    def test_copy_and_fill_preserve_canaries_for_unaligned_and_empty_ranges(self):
        for source_offset, offset in ((s, d) for s in range(4) for d in range(4)):
            source=self.buffer+1024+source_offset
            self.h.write(source,bytes(range(256)))
            dest=self.buffer+16+offset
            for count in (0,1,2,3,4,7,16,31,32,33,63,255):
                with self.subTest(source_offset=source_offset,offset=offset,count=count):
                    self.h.write(self.buffer,b'\xa5'*512)
                    self.assertEqual(self.call('memcpy',dest,source,count),dest)
                    expected=b'\xa5'*(16+offset)+bytes(range(count))+b'\xa5'*(512-16-offset-count)
                    self.assertEqual(self.h.read(self.buffer,512),expected)
                    self.assertEqual(self.call('memset',dest,0x1ff,count),dest)
                    if count:self.assertEqual(self.h.read(dest,count),b'\xff'*count)
                    self.assertEqual(self.h.read(dest-1,1),b'\xa5')
                    self.assertEqual(self.h.read(dest+count,1),b'\xa5')

    def test_move_matches_snapshot_copy_for_both_overlap_directions(self):
        original=bytes(range(128))
        for dest,source,count in ((0,0,128),(0,7,100),(7,0,100),(16,17,63),(17,16,63),(3,5,0)):
            with self.subTest(dest=dest,source=source,count=count):
                expected=bytearray(original);expected[dest:dest+count]=original[source:source+count]
                self.h.write(self.buffer,original)
                self.assertEqual(self.call('memmove',self.buffer+dest,self.buffer+source,count),self.buffer+dest)
                self.assertEqual(self.h.read(self.buffer,128),bytes(expected))

    def test_word_comparison_keeps_unsigned_byte_order_and_range_bounds(self):
        original=bytes(range(256))
        for offset in range(4):
            a,b=self.buffer+offset,self.buffer+1024+offset
            for count in (0,3,4,7,8,16,31,32,33,63,127,255):
                for changed in (None,0,count//2,count-1):
                    if changed is not None and not 0 <= changed < count: continue
                    other=bytearray(original)
                    if changed is not None: other[changed]^=0x80
                    self.h.write(a,original);self.h.write(b,bytes(other))
                    expected=next((x-y for x,y in zip(original[:count],other[:count]) if x!=y),0)
                    result=self.call('memcmp',a,b,count)
                    if result >= 2**31: result-=2**32
                    with self.subTest(offset=offset,count=count,changed=changed):
                        self.assertEqual(result,expected)

    def test_concatenation_and_end_pointer_copy(self):
        a,b=self.buffer,self.buffer+512
        for left,right in ((b'',b''),(b'ab',b''),(b'',b'cd'),(b'ab',b'cde')):
            with self.subTest(left=left,right=right):
                self.h.write(a,left+b'\0'+b'\xaa'*8);self.h.write(b,right+b'\0')
                self.assertEqual(self.call('strcat',a,b),a)
                self.assertEqual(self.h.read(a,len(left+right)+2),left+right+b'\0\xaa')
                self.h.write(a,b'\xaa'*8)
                self.assertEqual(self.call('stpcpy',a,b),a+len(right))
                self.assertEqual(self.h.read(a,len(right)+2),right+b'\0\xaa')

    def test_comparison_and_strings_use_unsigned_bytes_and_correct_boundaries(self):
        a,b=self.buffer,self.buffer+512
        signed=lambda n:n if n<2**31 else n-2**32
        for left,right in ((b'',b''),(b'a',b'ab'),(b'abc',b'abc'),(b'\xff',b'\x80'),(b'\x7f',b'\x80')):
            with self.subTest(left=left,right=right):
                self.h.write(a,left+b'\0');self.h.write(b,right+b'\0')
                compare=(left>right)-(left<right)
                result=signed(self.call('strcmp',a,b));self.assertEqual((result>0)-(result<0),compare)
                self.assertEqual(self.call('strlen',a),len(left))
                for count in range(max(len(left),len(right))+2):
                    l=left[:count];r=right[:count];result=signed(self.call('strncmp',a,b,count))
                    self.assertEqual((result>0)-(result<0),(l>r)-(l<r))
                self.assertEqual(self.call('strcpy',b,a),b)
                self.assertEqual(self.h.read(b,len(left)+1),left+b'\0')
                for character in (0,ord('a'),ord('z'),255):
                    index=(left+b'\0').find(bytes([character]))
                    self.assertEqual(self.call('strchr',a,character),a+index if index>=0 else 0)
        self.h.write(a,b'\x80\0\xff');self.h.write(b,b'\x7f\0\xff')
        self.assertGreater(signed(self.call('memcmp',a,b,3)),0)
        self.assertEqual(self.call('memcmp',a,b,0),0)
        self.assertEqual(self.call('memcmp',a,a,3),0)
