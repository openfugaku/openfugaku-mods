"""Smallest stock recall-path proof. Rust emulator only; no hardware I/O."""
import json
import struct
import unittest

from decomp.mods.lib.tests import film_fixture as film

class RecipesFixture(film.Fixture):
    def call(self, addr, args=(), **kw):
        # Combined menu initialization scales with the linked declarations.
        # Keep an explicit bound and every recorded execution boundary; the
        # fixture's early inits pass their own, larger startup bound.
        kw.setdefault('max_instructions',10000000)
        kw.setdefault('record_stores',True)
        result=self.h.call(addr,args,**kw)
        assert result['failure'] is None,result['failure']
        self.results.append(dict(build=str(self.build) if self.build else 'stock',
                                 entry=hex(addr),args=list(args),harness=result))
        return result['registers']['r0']

class StockRecipeTestCase(unittest.TestCase):
    def setUp(self): film.RESULTS.clear()

    def fixture(self, build=None, *, native_setup=None):
        f = RecipesFixture(build, native_setup=native_setup)
        # Model only the profile service boundary: the fixture's ordinary
        # backup body already holds the read result. Record all requests.
        requests = []
        def request(ctx):
            p, size, offset = struct.unpack('<III', ctx.read(ctx.arg(0), 12))
            requests.append((p, size, offset))
            self.assertEqual((size, offset), (0xe74, 0x10))
            return 0
        f.h.stub(0x9c9174, request)
        f.h.stub(0x9c91a0, request)
        f.h.stub(0x9c2890, 0)  # unbooted scheduler wait boundary
        f.h.stub(0x9c2928, 0)  # unbooted scheduler signal boundary
        f.h.stub(0x9c1300, 0)
        f.h.stub(0x9c13d8, 0)
        f.h.stub(0x9c19e0, 1)
        f.h.stub(0x944568, 0)  # strobe serial read: no hardware in isolated fixture
        f.h.stub(0x94424c, 0)  # strobe serial send
        f.put(0xca6cf0, 0x21)
        return f, requests


class StockApplyTests(StockRecipeTestCase):
    def apply(self, f, values):
        film.RESULTS.clear()
        for id, value in values:
            f.call(0x8b5c5c, (id, value, 0))
        result = f.h.call(0x107f5ec, max_instructions=2000000, record_stores=True)
        self.assertIsNone(result["failure"])
        film.RESULTS.append(dict(harness=result))
        for r in film.RESULTS:
            for store in r["harness"]["store_records"]:
                a = store["physical"]
                for base in (0xc9bef0, 0xc9bef0+0x170c):
                    self.assertFalse(a < base+0x1604 and a+store["width"] > base+0xf04)

    def test_film_set_and_reapply(self):
        f, requests = self.fixture()
        f.put(0xca6cf0+0x8c, 0)
        self.apply(f, [(0x19a, 13)])
        self.assertEqual(f.get(0xca6cf0+0x8c), 13)
        self.assertGreaterEqual(len(requests), 2)

    def test_wb_shift(self):
        f, _ = self.fixture()
        self.apply(f, [(0x173, 1), (0x1b8, 7), (0x1c3, 14)])
        self.assertEqual(f.get(0xca6cf0+0x34), 1)
        self.assertEqual(f.get(0xca6cf0+0x3c), 2)
        self.assertEqual(f.get(0xca6cf0+0x40), 0xfffffffb)

    def test_auto_iso_preset(self):
        f, _ = self.fixture()
        self.apply(f, [(0x1db, 1), (0x1e9, 15), (0x1f6, 0), (0x203, 5)])
        self.assertEqual(f.get(0xca6cf0+0x88), 4) # AUTO_3200
        self.assertEqual(f.get(0xca6cf0+0x678), 10) # base ISO 200
        self.assertEqual(f.get(0xca6cf0+0xb4), 9)

    def test_stock_profile_service_cannot_reach_custom_flash_path(self):
        f, _ = self.fixture()
        # Execute the real ordinary-write service too. Only the header's
        # external register sync is substituted, not parameter copying.
        f.h.unstub(0x9c91a0)
        f.h.stub(0x948904, 0)
        def forbidden(ctx):
            self.fail('ordinary setter entered custom-profile journal refresh')
        f.h.stub(0x949e54, forbidden)
        film.RESULTS.clear()
        f.call(0x8b5c5c, (0x19a,13,0))
        self.assertEqual(f.h.read(0x40d08358+0xd9,1),b'\x0d')
        for result in film.RESULTS:
            for store in result['harness']['store_records']:
                a=store['physical']
                for base in (0xc9bef0,0xc9bef0+0x170c,0xd08358):
                    self.assertFalse(a < base+0x1604 and a+store['width'] > base+0xf04)

if __name__ == '__main__': unittest.main()
