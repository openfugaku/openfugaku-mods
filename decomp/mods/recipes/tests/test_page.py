"""All displayed recipe fields use stock resources and the edited field mask."""
import importlib.util
from pathlib import Path
import struct
import unittest
from tools import firmware_registry as registry

spec=importlib.util.spec_from_file_location('recipe_page_core',Path(__file__).with_name('test_core.py'))
core=importlib.util.module_from_spec(spec);spec.loader.exec_module(core)


class PageFixture(unittest.TestCase):
    call=core.CoreTests.call
    string=core.CoreTests.string
    parse=core.CoreTests.parse
    def setUp(self):self.results=[];core.film.RESULTS.clear()
    @classmethod
    def prepare(cls, build):
        cls.build = build
        cls.manifest=core.film.modtest.load_manifest(cls.build)
        cls.symbols={s['name']:int(s['address'],16) for s in cls.manifest['symbols']}
        cls.inits={i['name']:int(i['address'],16) for i in cls.manifest['inits']}
        e=registry.load('x70-110');m=registry.mapped_manifest(e)
        raw=registry.source_path(e).read_bytes();assert registry.sha256(raw)==e['source']['sha256']
        offset=m['native_flash_DAT_offset']+0x1740000
        cls.language=bytes(v^255 for v in raw[offset:offset+0x40000])
    def fixture(self):
        f,_=core.stock.StockRecipeTestCase.fixture(self,self.build);f.sym=self.symbols
        f.h.load_ram(((0x600000,self.language),))
        f.h.data_override(0x1ca14a8,struct.pack('<I',0x6103e0),'Selected stock English catalog for isolated row-format execution')
        return f
    def rows(self,f,r):
        p=f.h.alloc(88*20);self.assertEqual(self.call(f,'recipes_recipe_rows',(r,p,20)),20)
        return [dict(label=f.h.read(f.get(p+i*88),64).split(b'\0')[0].decode(),
            label_resource=f.get(p+i*88+4),icon=f.get(p+i*88+8),resource=f.get(p+i*88+12),
            action=f.get(p+i*88+16),setting=f.get(p+i*88+20),
            value=f.h.read(p+i*88+24,64).split(b'\0')[0].decode()) for i in range(20)]


class PageTests(PageFixture):
    @classmethod
    def setUpClass(cls):cls.prepare(core.film.modtest.runtime('recipes'))
    def test_complete_field_list_and_stock_icons(self):
        f=self.fixture();_,r,_=self.parse(f,{'iso':800,'white_balance':'kelvin','wb_kelvin':5600,
            'white_balance_red':2,'white_balance_blue':-5,'auto_iso3':{'base':400,'maximum':6400,'min_shutter_denominator':125}})
        rows=self.rows(f,r)
        keys=f.h.alloc(64,data=bytes(64));self.call(f,'recipes_field_keys',(keys,))
        self.assertEqual(int.from_bytes(f.h.read(keys,64),'little'),(1<<21)-1)
        self.assertEqual(rows[0]['value'],'800');self.assertEqual(rows[3]['value'],'5600K')
        self.assertEqual(rows[4]['value'],'R:+2');self.assertEqual(rows[5]['value'],'B:-5')
        self.assertEqual([row['value'] for row in rows[17:]],['400','6400','1/125'])
        self.assertTrue(all(row['action']==0xffffffff for row in rows))
        self.assertTrue(all(row['icon']>=0xf000 for row in rows))
    def test_empty_values_and_buffer_rejection(self):
        f=self.fixture();self.assertTrue(all(row['value']=='--' for row in self.rows(f,0)))
        p=f.h.alloc(88*20);f.h.write(p,b'X'*(88*20))
        self.assertEqual(self.call(f,'recipes_recipe_rows',(0,p,19)),-2)
        self.assertEqual(f.h.read(p,1),b'X')

class LinkedPageTests(PageFixture):
    @classmethod
    def setUpClass(cls):
        cls.prepare(core.film.modtest.shared('x70-release'))
        assert {'recipes','noise-reduction'} <= {mod['name'] for mod in cls.manifest['mods']}
    def test_menu_shooting_event_reaches_the_recipes_row(self):
        f=self.fixture()
        result=f.h.call(self.inits['x70_menu_shooting_init'],(),max_instructions=20_000_000)
        self.assertIsNone(result['failure'],result['failure'])
        self.assertTrue(result['returned'])
        rows=self.rows(f,0)
        self.assertEqual(rows[10]['label'],'HIGH ISO NR')

if __name__=='__main__':unittest.main()
