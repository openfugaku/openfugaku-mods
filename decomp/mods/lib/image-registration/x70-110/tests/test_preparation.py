"""Original stock descriptor preparation: shared rows, ownership and saved ABI.

No image engine, callee substitution or pixel arithmetic is used. The captured
address control proves descriptor/packet layout, not matcher numerical quality.
"""
import json
from pathlib import Path
import struct
import unittest
ROOT=Path(__file__).resolve().parents[6]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness

class Preparation(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.out=Path(__file__).resolve().parents[1]/'out/preparation-tests'
        cls.out.mkdir(parents=True, exist_ok=True)
        cls.build=modtest.runtime(str(Path(__file__).with_name('probe')))
        cls.manifest=modtest.load_manifest(cls.build)
        cls.symbols={s['name']:int(s['address'],16) for s in cls.manifest['symbols']}

    def setUp(self):
        self.h=FirmwareHarness(firmware='x70-110',sections=('kernel0','section4','section5'),ram_fixture=(),
            payloads=[(int(r['address'],16),(self.build/r['file']).read_bytes()) for r in self.manifest['regions']],fetch_guard=True)
        self.addCleanup(self.h.board.close)
        self.request=self.h.alloc(76);self.output=self.h.alloc(524,data=b'\xa7'*524)
        self.calls=[]

    def request_words(self,row_bytes=640,pitch=704,rows=240,levels=7):
        return [0x04000000,pitch*rows,pitch,row_bytes,rows,0,0x100000,
                0x08000000,pitch*rows,pitch,row_bytes,rows,0,0x100000,
                0x10000000,pitch*rows,1,0x20000,levels]

    def run_request(self,words):
        before=self.h.read(self.output,524)
        self.h.write(self.request,struct.pack('<19I',*words))
        receipt=self.h.call(self.symbols['stock_registration_pyramid'],(self.request,self.output+64),
                            max_instructions=20_000_000,record_stores=False)
        self.calls.append(receipt)
        self.assertTrue(receipt['returned'],receipt);self.assertIsNone(receipt['failure'])
        self.assertEqual(self.h.read(self.output,64),before[:64])
        self.assertEqual(self.h.read(self.output+460,64),before[460:])
        self.assertEqual(self.h.read(self.request,76),struct.pack('<19I',*words))
        (self.out/(self._testMethodName+'.json')).write_text(json.dumps(self.calls,indent=2)+'\n')
        return receipt['return_value']

    def layout(self):
        raw=self.h.read(self.output+64,396)
        return struct.unpack_from('<I',raw)[0],[[struct.unpack_from('<7I',raw,4+(bank*7+i)*28)
                    for i in range(7)] for bank in range(2)]

    def test_shared_rows_match_known_stock_offsets_and_retain_formats(self):
        words=self.request_words();self.assertEqual(self.run_request(words),0)
        count,banks=self.layout();self.assertEqual(count,7)
        for bank,records in enumerate(banks):
            self.assertEqual(records[0],(0,words[bank*7],704*240,704,640,240,0x100000))
            self.assertEqual([d[4] for d in records],[640,160,96,64,32,32,32])
            self.assertEqual([d[5] for d in records],[240,120,60,30,16,8,4])
            self.assertEqual([d[1]-words[14] for d in records[1:]],[n+bank*352 for n in (0,160,42400,42464,42496,42528)])
            for d in records[1:]:self.assertEqual((d[0],d[3],d[6]),(1,704,0x20000))
        # Their bounding spans overlap, but their actual rows are disjoint.
        self.assertLess(banks[1][1][1],banks[0][1][1]+banks[0][1][2])

    def test_real_capture_pyramid_addresses_match_stock_packet(self):
        words=self.request_words(9792,10304,3264)
        words[0]=0x05ce7000;words[7]=0x0c35d6c0;words[14]=0x174645c0
        self.assertEqual(self.run_request(words),0)
        _,banks=self.layout()
        self.assertEqual([d[1]|0x40000000 for d in banks[0][:5]],
                         [0x45ce7000,0x574645c0,0x57464f60,0x57c69b60,0x57c69de0])
        self.assertEqual([d[1]|0x40000000 for d in banks[1][:5]],
                         [0x4c35d6c0,0x574659e0,0x57466380,0x57c6af80,0x57c6b200])
        self.assertEqual([d[3] for d in banks[0]],[10304]*7)

    def test_original_builder_output_byte_equivalence_across_geometry(self):
        for row_bytes,pitch,rows,levels in ((640,704,240,7),(9792,10304,3264,7),(2048,2112,1081,5),(640,704,241,2)):
            words=self.request_words(row_bytes,pitch,rows,levels)
            self.assertEqual(self.run_request(words),0)
            count,banks=self.layout();self.assertEqual(count,levels)
            for bank in range(2):
                full=words[bank*7:bank*7+7]
                first=self.h.alloc(28,data=struct.pack('<7I',full[5],full[0],full[1],full[2],full[3],full[4],full[6]))
                seed=self.h.alloc(28,data=struct.pack('<7I',words[16],words[14],words[15],pitch,0,0,words[17]))
                direct=self.h.alloc(196,data=bytes(196))
                receipt=self.h.call(0x11b6ce0,(0,direct,first,seed,levels,bank),max_instructions=10000)
                self.calls.append(receipt);self.assertTrue(receipt['returned']);self.assertIsNone(receipt['failure'])
                self.assertEqual(self.h.read(direct,levels*28),b''.join(struct.pack('<7I',*d) for d in banks[bank][:levels]))
                self.assertEqual(banks[bank][levels:],[(0,)*7]*(7-levels))

    def test_short_storage_overlapping_rows_and_mismatched_geometry_refuse_unchanged(self):
        for field,value in ((15,32),(14,0x04000000),(9,736),(10,644),(11,242),(18,0),(18,8),(2,640),(0,0x1fffffe0)):
            words=self.request_words();words[field]=value
            prior=self.h.read(self.output+64,396)
            self.assertEqual(self.run_request(words),0xffffffea,(field,value))
            self.assertEqual(self.h.read(self.output+64,396),prior)
        # Minimum 32-byte reduced rows cannot fit this seven-level tiling.
        prior=self.h.read(self.output+64,396)
        self.assertEqual(self.run_request(self.request_words(64,128,240)),0xffffffea)
        self.assertEqual(self.h.read(self.output+64,396),prior)

    def test_readonly_reference_can_alias_frame_but_reductions_stay_separate(self):
        words=self.request_words();words[7:14]=words[:7]
        self.assertEqual(self.run_request(words),0)
        _,banks=self.layout()
        self.assertEqual(banks[0][0],banks[1][0])
        for first,second in zip(banks[0][1:],banks[1][1:],strict=True):
            self.assertEqual(second[1]-first[1],352)

    def test_output_alias_refuses_before_request_write(self):
        words=self.request_words();raw=struct.pack('<19I',*words)
        self.h.write(self.request,raw)
        receipt=self.h.call(self.symbols['stock_registration_pyramid'],(self.request,self.request),max_instructions=10000)
        self.assertTrue(receipt['returned']);self.assertIsNone(receipt['failure'])
        self.assertEqual(receipt['return_value'],0xffffffea)
        self.assertEqual(self.h.read(self.request,76),raw)

if __name__=='__main__':unittest.main()
