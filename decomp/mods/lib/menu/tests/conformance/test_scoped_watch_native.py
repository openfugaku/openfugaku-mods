"""Actual compiled violating controls on the shared native runtime.

Bounded watch receipts must match the independent stock caller store log.
"""
from hashlib import sha256
import json
from pathlib import Path
import unittest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.menu.tests.conformance.compiler_layout import compile_layout
from decomp.mods.lib.menu.tests.conformance import checks
from decomp.mods.lib.menu.tests.conformance.scoped_watch import ScopedWatch, WriterProbe, protected_plan
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from elftools.elf.elffile import ELFFile

OUT = ROOT/'decomp/mods/lib/menu/out/conformance/scoped-watch/native'


class ViolatingFixtureTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(HERE/'scoped-watch-fixture')
        cls.manifest = modtest.load_manifest(cls.build)
        owned = {entry['name']: entry for entry in cls.manifest['symbols']
                 if entry['mod'] == 'scoped-watch-violating-fixture'}
        cls.controls = {}
        with (cls.build/'mods.elf').open('rb') as stream:
            symbols = ELFFile(stream).get_section_by_name('.symtab')
            for name in ('scoped_fixture_touch', 'scoped_fixture_stock_write'):
                address = int(owned[name]['address'], 16)
                size = owned[name]['size']
                matches = [s for s in symbols.get_symbol_by_name(name) or ()
                           if s['st_info']['type'] == 'STT_FUNC' and s['st_value'] == address
                           and s['st_size'] == size]
                if size <= 0 or len(matches) != 1:
                    raise ValueError(f'Expected one compiled fixture function for {name}')
                cls.controls[name] = (address, address + size)
        cls.layout = compile_layout(ROOT, OUT/'layout')['layout']
        checks.configure(cls.layout)
        cls.plan = protected_plan(cls.layout, (0xbe0a00, *checks.BACKUPS))
        cls.regions = [(int(r['address'],16), int(r['address'],16)+r['size']) for r in cls.manifest['regions']]

    def execute(self):
        payloads = []
        for region in self.manifest['regions']:
            data = (self.build/region['file']).read_bytes()
            self.assertEqual(sha256(data).hexdigest(), region['sha256'])
            payloads.append((int(region['address'],16), data))
        harness = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0','section4','section5'), payloads=payloads,
                                ram_fixture=tuple((start-8, bytes(end-start+16)) for start,end in self.plan.ranges))
        # Branch observations identify the controls' calls into stock. The
        # memory watch and policy checks still cover the entire linked image.
        writer = WriterProbe(harness.board, self.layout, regions=self.controls.values())
        for address in sorted({checks.physical(target) for target in writer.targets}):
            harness.observe(address, lambda ctx: writer.observe(ctx._cpu, harness._core, ctx.pc))
        calls = []
        with ScopedWatch(harness.board, self.plan.ranges) as watch:
            for core in (0,1):
                for alias in (0,0x40000000):
                    for start,end in self.plan.images:
                        # Both crossing boundaries, the first/last whole word,
                        # and a custom-slot word. Extra RAM is explicit above.
                        for address in (start-2,start,end-4,end-2,start+self.layout['structs']['backup']['fields']['blocks']['offset']):
                            result = harness.call(self.controls['scoped_fixture_touch'][0], (address+alias,0x12345678),
                                                  cpu=core, record_stores=True, max_instructions=1000)
                            self.assertTrue(result['returned'],result['failure'])
                            self.assertIsNone(result['failure'])
                            calls.append(result)
            # A real stock custom-slot writer, reached from compiled mod code.
            # It executes normally and changes fixture RAM, proving both paths.
            result = harness.call(self.controls['scoped_fixture_stock_write'][0], (1,), record_stores=True, max_instructions=10000)
            self.assertTrue(result['returned'],result['failure'])
            self.assertIsNone(result['failure'])
            calls.append(result)
            receipt = watch.state()
        errors = checks.forbidden_stores(receipt,self.regions)
        reads = checks.forbidden_card_reads(receipt,True)
        writer_errors = checks.forbidden_writers(writer.calls,self.regions,True)
        # Gate settings fixture has an extra active image; use the unchanged
        # three-image policy for exact reference equivalence.
        reference = []
        for call in calls:
            for address,size,value,pc in call['stores']:
                p = checks.physical(address)
                if any(lo<=checks.physical(pc)<hi for lo,hi in self.regions) and any(p<hi and lo<p+size for lo,hi in checks.RANGES):
                    reference.append((p,size,checks.physical(pc)))
        # FirmwareHarness's store log canonicalizes aliases; access receipts
        # intentionally retain both virtual address and physical offset.
        observed = [(r['physical'],r['size'],checks.physical(r['pc'])) for r in errors]
        self.assertEqual(observed,reference)  # zero false negatives/duplicates vs global store log
        self.assertTrue(errors)
        self.assertTrue(reads)
        self.assertTrue(writer_errors)
        self.assertTrue(any(c['pc']==0x8aabb4 for c in writer.calls))
        record = dict(runtime="shared", manifest=self.manifest, calls=calls, access=receipt,
                      writers=writer.calls, store_violations=errors, read_violations=reads,
                      writer_violations=writer_errors, passed=True)
        OUT.mkdir(parents=True,exist_ok=True)
        (OUT/'shared.json').write_text(json.dumps(record,indent=2)+'\n')
        return record

    def test_native_watch_detects_compiled_mod_stores_reads_and_stock_writer(self):
        self.execute()


if __name__ == '__main__':
    unittest.main()
