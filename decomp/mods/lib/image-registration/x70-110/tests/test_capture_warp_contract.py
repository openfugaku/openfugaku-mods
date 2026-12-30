"""Original capture warp plumbing with explicit non-hardware boundaries.

Geometry factorization, block selection, separation, and edge preparation run
original ARM. Profiling, image-engine submission and debug export are declared
callee substitutes. This does not claim camera pixel/filter equivalence.
"""
import json
from pathlib import Path
import struct
import unittest
ROOT=Path(__file__).resolve().parents[6]
from tools.emulator.prepare.harness import FirmwareHarness

class CaptureWarp(unittest.TestCase):
    def test_padding_destination_origin_and_ignored_submission_result(self):
        h=FirmwareHarness(firmware='x70-110',sections=('kernel0','section4','section5'),ram_fixture=(),fetch_guard=True)
        self.addCleanup(h.board.close)
        pitch,row_bytes,rows=704,640,32
        source_base=h.alloc(pitch*rows+128,align=32)
        destination=h.alloc(pitch*(rows+9)+128,align=32)
        source=source_base+64
        stage=h.alloc(0x33bc)
        descriptions=h.alloc(56)
        events=[];receipts=[];submitted=[]
        h.stub(0x11cecf8,lambda c:events.append('profile') or 0,label='Declared profiling-only no-op')
        submitted_error=[0]
        def submit(c):
            block,transform=struct.unpack('<2I',c.read(c.arg(1),8))
            submitted.append(dict(block=block,transform=struct.unpack('<14i',c.read(transform,56)),
                source=struct.unpack('<7I',c.read(c.arg(2),28)),
                output=struct.unpack('<7I',c.read(c.arg(3),28))))
            events.append('submit');return submitted_error[0]
        h.stub(0x1181c54,submit,label='Declared image submission result, no DMA or pixel output')
        h.stub(0x116f208,lambda c:events.append('debug-'+str(c.arg(1))) or 0,label='Declared debug file export sink')
        for returned_error in (0,1):
            submitted_error[0]=returned_error
            # Distinct active pixels, a recognizable last pair, and untouched padding.
            pixels=bytearray(b'\x5a'*(pitch*rows))
            for y in range(rows):
                pixels[y*pitch:y*pitch+row_bytes]=bytes((x+y)%251 for x in range(row_bytes))
            original=bytes(pixels)
            h.write(source_base,b'\xa7'*64+original+b'\xa7'*64)
            h.write(stage,bytes(0x33bc))
            h.write(stage+0x4b8,struct.pack('<I',0x19))
            h.write(stage+0x33a4,struct.pack('<6i',65536,0,0,65536,8*65536,-4*65536))
            first=(0,source,pitch*rows,pitch,row_bytes,rows,0x100000)
            output=(0,destination+64,pitch*(rows+9),pitch,row_bytes,rows,0x100000)
            h.write(descriptions,struct.pack('<14I',*first,*output))
            before_events=len(events)
            receipt=h.call(0x1178324,(stage,descriptions,descriptions+28),max_instructions=2_000_000,record_stores=False)
            receipts.append(receipt)
            self.assertTrue(receipt['returned'],receipt);self.assertIsNone(receipt['failure'])
            # Stock capture returns1 for both declared engine success and failure.
            self.assertEqual(receipt['return_value'],1)
            request=submitted[-1]
            self.assertIn(request['block'],(16,32,64))
            self.assertEqual(request['transform'],(65536,0,0,0,8*65536,0,65536,0,0,-4*65536,0,0,0,0))
            self.assertEqual(request['source'],first)
            expected_output=(0,output[1]+9*pitch,pitch*rows,pitch,row_bytes,rows,0x100000)
            self.assertEqual(request['output'],expected_output)
            self.assertEqual(struct.unpack('<7I',h.read(descriptions+28,28)),expected_output)
            self.assertEqual(events[before_events:],['profile','profile','submit','debug-27'])
            after=h.read(source,pitch*rows)
            for y in range(rows):
                start=y*pitch
                self.assertEqual(after[start:start+row_bytes],original[start:start+row_bytes])
                tail=original[start+row_bytes-8:start+row_bytes]
                self.assertEqual(after[start+row_bytes:start+row_bytes+4],bytes((tail[5],tail[5],tail[6],tail[7])))
                self.assertEqual(after[start+row_bytes+4:start+pitch],original[start+row_bytes+4:start+pitch])
            self.assertEqual(h.read(source_base,64),b'\xa7'*64)
            self.assertEqual(h.read(source+pitch*rows,64),b'\xa7'*64)
        out=Path(__file__).resolve().parents[1]/'out/capture-warp-tests'
        out.mkdir(parents=True,exist_ok=True)
        (out/'calls.json').write_text(json.dumps(dict(scope=__doc__,calls=receipts,submissions=submitted),indent=2)+'\n')

if __name__=='__main__':unittest.main()
