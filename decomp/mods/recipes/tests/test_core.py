"""Compiled recipe parser, stock propagation and asynchronous slot API.

All ARM execution uses DriverHarness. Card API tests execute stock filesystem
handlers and SD PIO/DMA against sector-backed media; no card API stubs.
"""
import importlib.util
import json
from hashlib import sha256
from pathlib import Path
import shutil
import struct
import unittest
from decomp.tools import stock_symbols
from tools.emulator.fixtures.x70_110_storage import X70StorageFixture

from decomp.mods.recipes.tests.card_sectors import first_file_sector

spec = importlib.util.spec_from_file_location('recipes_stock', Path(__file__).with_name('test_stock_apply.py'))
stock = importlib.util.module_from_spec(spec)
spec.loader.exec_module(stock)
film = stock.film
DIR = film.modtest.MODS/'recipes'
# struct recipe custom.value[], one signed byte per enum fm_custom_value_id, after
# the original fields (220 bytes) and the named-choice snapshot.
# A named choice is its setting and value names plus an int; the snapshot
# (a 64-bit count, then the entries) starts at the next 8-byte boundary.
_CHOICES = json.loads((film.modtest.MODS/'lib/settings/schemas/stock_choices.schema.json').read_text())['properties']['values']
_NAMES = [_CHOICES['items']['properties'][key]['maxLength']+1 for key in ('setting', 'value')]
CUSTOM = 224 + 8 + _CHOICES['maxItems']*(sum(_NAMES)+4)
RECIPE_SIZE = CUSTOM+28+4  # ARM ABI: 24 byte values, one packed ratio and the guard.
GRAIN = CUSTOM           # grain_roughness, grain_size
CHROME = CUSTOM+2        # color_chrome_effect, color_chrome_fx_blue
HALATION = CUSTOM+4      # halation_strength, halation_color, halation_size
CLARITY = CUSTOM+7       # clarity
# Change-set bits: RECIPE_CUSTOM_FIELD(id) = RECIPE_KEYS + id, in SETTING CONTROL order.
GRAIN_FIELD = 1 << 22
CHROME_FIELD = 1 << 23
HALATION_FIELD = 1 << 24
CLARITY_FIELD = 1 << 25
# Change sets (struct recipe_fields) are words of bits, read as one
# little-endian integer; this many bytes covers any set the mod declares.
FIELDS_BYTES = 64


def fields_arg(f, mask):
    """A struct recipe_fields holding `mask`, for a call's pointer argument."""
    p = f.h.alloc(FIELDS_BYTES)
    f.h.write(p, mask.to_bytes(FIELDS_BYTES, 'little'))
    return p


def read_fields(f, p):
    return int.from_bytes(f.h.read(p, FIELDS_BYTES), 'little')


def edited_fields(case, f, r):
    """recipes_edited_fields' set; its result says whether the set is empty."""
    p = fields_arg(f, 0)
    changed = case.call(f, 'recipes_edited_fields', (r, p))
    mask = read_fields(f, p)
    case.assertEqual(changed, int(mask != 0))
    return mask
# enum fm_custom_setting_id
CUSTOM_GRAIN_EFFECT, CUSTOM_COLOR_CHROME, CUSTOM_HALATION, CUSTOM_CLARITY = range(4)
CUSTOM_SNAPSHOT_SIZE = 4*(11+1)+4   # Eleven settings, one wide value and the held mask.
REPORT_SIZE = 12+32*40

def install_empty_storage(fixture):
    fixture.storage = X70StorageFixture(fixture.h, {})

def defaults(value):
    schema=json.loads((DIR.parent/'lib/settings/schemas/recipe.schema.json').read_text())
    def resolve(node):
        return json.loads((DIR.parent/'lib/settings/schemas'/node['$ref']).read_text()) if '$ref' in node else node
    def expand(node,v):
        node=resolve(node)
        if node['type']=='object':return {k:expand(resolve(n),v.get(k,{} if resolve(n)['type']=='object' else resolve(n).get('default',[]))) for k,n in node['properties'].items()}
        return v
    return expand(schema,value)

class CoreTests(stock.StockRecipeTestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = film.modtest.runtime('recipes')
        cls.manifest = film.modtest.load_manifest(cls.build)
        cls.symbols = {s['name']: int(s['address'],16) for s in cls.manifest['symbols']}

    def mod_fixture(self, *, with_storage=False):
        # Reuse the exact gate substitutions, but include the declared payload.
        native_setup = install_empty_storage if with_storage else None
        f, req = self.fixture(self.build, native_setup=native_setup)
        f.put(0xcb05d8+0xce08,3)  # Stock shooting mode, not playback.
        f.sym = self.symbols
        return f

    def call(self, f, name, args=()):
        # Vanilla snapshot/restore copies complete backup images, including
        # identical slot bytes. Content, rather than absence of stores, is
        # the invariant. The profile-service fixture forbids slot writes.
        def hashes():
            return {hex(base):sha256(f.h.read(base+0xf04,0x700)).hexdigest()
                    for base in (0xc9bef0,0xc9bef0+0x170c,0xd08358)}
        before=hashes()
        # HALATION's preview rebuilds its tables, which needs just over 6M
        # instructions in this fixture.
        result = f.h.call(f.sym[name], args, max_instructions=12_000_000, record_stores=True,
                          cpsr=0x53 if getattr(f, 'card_active', False) else 0xd3)
        self.assertIsNone(result['failure'], (name,result['failure']))
        self.assertTrue(result['returned'])
        after=hashes()
        self.assertEqual(before,after,'recipes changed custom-slot contents')
        self.results.append(dict(entry=name,harness=result,slot_hashes_before=before,slot_hashes_after=after))
        return struct.unpack('<i',struct.pack('<I',result['return_value']))[0]

    def setUp(self):
        self.results = []
        film.RESULTS.clear()

    def string(self, f, text):
        p = f.h.alloc(len(text.encode())+1)
        f.h.write(p,text.encode()+b'\0')
        return p
    def custom_values(self, f, r, offset, count=2):
        return struct.unpack(f'<{count}b', f.h.read(r+offset, count))
    def custom_apply(self, f, setting, values, persist=0):
        p = f.h.alloc(16)
        f.h.write(p, struct.pack('<4i', *(tuple(values)+(0,)*4)[:4]))
        return self.call(f, 'FM_CustomSetting_apply', (setting, p, persist))

    def parse(self, f, text):
        if not isinstance(text,str):text=json.dumps(text)
        r, report = f.h.alloc(RECIPE_SIZE), f.h.alloc(REPORT_SIZE)
        status = self.call(f,'recipes_parse',(r,self.string(f,text),len(text),report))
        return status,r,report

    def report(self, f, p): return struct.unpack('<3i',f.h.read(p,12))
    def format(self, f, r, source=None):
        p=f.h.alloc(4096)
        n=self.call(f,'recipes_format_file',(r,self.string(f,source),p,8192)) if source is not None else self.call(f,'recipes_format',(r,p,8192))
        self.assertGreater(n,0)
        return f.h.read(p,n).decode()

    def card(self, f, files):
        for address in (0x9c2890,0x9c2928,0x9c1300,0x9c13d8,0x9c19e0):
            try:f.h.unstub(address)
            except ValueError:pass
        # Kernel interface table supplied by the checked boot image.
        f.h.load_ram(((0xcc74c0,struct.pack('<2I',0x60880,0xf0860)),))
        # A card that already got its C1..C7 copies, unless the test says otherwise.
        files.setdefault('SETTINGS.JSN',b'{"recipes":{"stock_imported":true}}')
        disk={('FUJIMOD/SETTINGS.JSN' if name=='SETTINGS.JSN' else 'FUJIMOD/RECIPES/'+name):data for name,data in files.items()}
        reloading=hasattr(f,'storage')
        if reloading:f.storage.replace_files(disk)
        else:f.storage=X70StorageFixture(f.h,disk)
        f.card_files=files
        f.card_operations=f.storage.operations
        # Actual UI idle gate, explicit upstream shooting-task state.
        f.put(0xcb05d8+0xce08,3)
        symbols=stock_symbols.reference_names()
        f.h.write(symbols['ui_current_operation_status']+70*2,struct.pack('<H',4))
        # Real software-timer allocation, with an initialized upstream timer
        # service. Tests invoke the owners' ticks as bounded task steps.
        f.put(0xc64ef0+128,1)
        try:f.h.unstub(0x10dfea4)
        except ValueError:pass
        f.h.stub(0x10dfea4,0) # unrelated unbooted overlay redraw service
        f.card_active = True
        self.call(f,'recipes_boot')
        if reloading and 'SETTINGS.JSN' in files:
            # Installing another synthetic card in the same fixture explicitly
            # seeds its slot section. Production settings load once per boot.
            value=json.loads(files['SETTINGS.JSN']).get('recipes',{})
            raw=json.dumps(value).encode();pointer=f.h.alloc(len(raw)+1)
            f.h.write(pointer,raw+b'\0')
            decode=f.get(f.sym['recipes_settings']+8)
            result=f.h.call(decode,(pointer,len(raw)),max_instructions=2000000)
            self.assertIsNone(result['failure']);self.assertEqual(result['return_value'],1)

    def drain(self,f):
        for _ in range(250):
            self.call(f,'x70_settings_tick',(f.sym['recipes_settings'],))
            self.call(f,'x70_settings_tick',(f.sym['recipes_marks_settings'],))
            self.call(f,'recipes_tick')
            f.storage.pump()
            if f.get(f.sym['recipes_status'])==0:break
        else: self.fail('operation never completed')
        actual=f.storage.files()
        f.card_files.clear()
        for path,data in actual.items():
            if path=='FUJIMOD/SETTINGS.JSN':f.card_files['SETTINGS.JSN']=data
            elif path.startswith('FUJIMOD/RECIPES/'):f.card_files[path.rsplit('/',1)[1]]=data
        return struct.unpack('<i',f.h.read(f.sym['recipes_status']+8,4))[0]

    def captured_text(self,f,name):
        r,report=f.h.alloc(16384),f.h.alloc(REPORT_SIZE)
        self.assertEqual(self.call(f,'recipes_capture',(r,self.string(f,name),report)),0)
        return self.format(f,r).encode()

    def test_full_apply_capture(self):
        f=self.mod_fixture()
        status,r,report=self.parse(f,'{"name":"Full","film_simulation":"Classic Chrome","white_balance":"kelvin","wb_kelvin":5600,"white_balance_red":2,"white_balance_blue":-5,"highlight":1,"shadow":-1,"sharpness":1,"color":2,"high_iso_nr":-2,"iso":-1,"auto_iso1":{"base":200,"maximum":3200,"min_shutter_denominator":60},"exposure_compensation_thirds":2}')
        self.assertEqual(status,0)
        self.assertEqual(self.call(f,'recipes_apply',(r,report)),0)
        self.assertEqual(f.get(0xca6cf0+0x8c),13)
        self.assertEqual(f.get(0xca6cf0+0x34),10)
        self.assertEqual(f.get(0xca6cf0+0x38),22)
        self.assertEqual(f.get(0xca6cf0+0x3c),2)
        self.assertEqual(f.get(0xca6cf0+0x40),0xfffffffb)
        self.assertEqual(f.get(0xca6cf0+0x88),4)
        self.assertEqual(f.get(0xca6cf0+0x678),10)
        self.assertEqual(f.get(0xca6cf0+0xb4),5)
        self.assertEqual(f.h.read(0xcb05d8+0x11398,1),b'\x07')
        saved=f.h.alloc(16384)
        self.assertEqual(self.call(f,'recipes_capture',(saved,self.string(f,'Saved'),report)),0)
        formatted=self.format(f,saved)
        captured=defaults(json.loads(formatted))
        expected={'film_simulation':'Classic Chrome','white_balance':{'mode':'kelvin','kelvin':5600,'shift_red':2,'shift_blue':-5},'highlight':1,'shadow':-1,'sharpness':1,'color':2,'noise_reduction':-2}
        for key,value in expected.items():self.assertEqual(captured[key],value)
        shooting=captured['shooting']
        self.assertEqual(shooting['iso'],'auto_1')
        self.assertEqual(shooting['auto_iso']['preset_1'],{'base':200,'maximum':3200,'min_shutter_denominator':60})
        self.assertEqual(shooting['exposure_compensation'],0)

    def test_dr400_stock_encoding_and_capture_roundtrip(self):
        f=self.mod_fixture()
        # Stock DR400 is code 3. A valid ordinary ISO supplies its availability.
        f.call(0x8b5c5c,(0x1db,20,0));f.sym["stock_reapply"]=0x107f5ec
        self.call(f,"stock_reapply")
        status,r,report=self.parse(f,'{"name":"DR400","dynamic_range":"dr400"}')
        self.assertEqual(status,0)
        self.assertEqual(self.call(f,'recipes_apply',(r,report)),0)
        self.assertEqual(f.call(0x8a40dc,(0x1a4,0,0,7)),3)
        saved=f.h.alloc(16384)
        self.call(f,'recipes_capture',(saved,self.string(f,'Captured DR'),report))
        self.assertEqual(f.get(saved+4+4),3)
        self.assertEqual(json.loads(self.format(f,saved))['dynamic_range'],'dr400')

    def test_edited_fits_the_ui_task_stack(self):
        # recipes_edited runs in RECIPES row callbacks (UPDATE/REVERT, the
        # loaded row's " *") on the stock UI task, nested in lib/menu's page
        # refresh, and in UILIB's text callbacks while the rows are drawn. On
        # the 39-mod build, COPY then PASTE overflowed the UI task's stack
        # guard (RTOS halt, "Timed out waiting for input acceptance") with
        # lib/menu's chosen[80] row array and two 800-byte snapshots here
        # (2,180 bytes deep); one snapshot was 1,380 bytes. The live snapshot
        # now lives in BSS: no 800-byte local on any task (NOTES.md, the card
        # 20261106 freeze). That left 604 bytes; the custom settings' camera-mode
        # lookup (FM_CameraState_read) added 120, and recipes_edited no longer
        # holds its own code and id arrays under recipes_edited_fields.
        f=self.mod_fixture()
        status,r,report=self.parse(f,{'schema_version':2,'film_simulation':'Classic Chrome',
                                    'white_balance':{'mode':'kelvin','kelvin':5600}})
        self.assertEqual(status,0)
        self.assertEqual(self.call(f,'recipes_apply',(r,report)),0)
        result=f.h.call(f.sym['recipes_edited'],(r,),max_instructions=6000000,record_stores=True,
                        include_stack=True,cpsr=0xd3)
        self.assertIsNone(result['failure'])
        self.assertEqual(result['return_value'],0)
        sp=result['registers']['sp']
        lowest=min(record['virtual'] for record in result['store_records'] if record['stack'])
        self.assertLessEqual(sp-lowest,640,f'recipes_edited used {sp-lowest} bytes of the UI task stack')

    def test_apply_fits_the_ui_task_stack(self):
        # recipes_apply runs on the stock UI task (3,072 bytes) under Q/Fn
        # preview and recall, LOAD, REVERT and DISPOSABLE start. Its named
        # choices snapshot (800 bytes) lives in BSS, not in apply's frame
        # (NOTES.md, "UI task stack: apply"); 1,688 bytes deep before, 912 after
        # (emulated, this fixture).
        f=self.mod_fixture()
        status,r,report=self.parse(f,{'film_simulation':'Classic Chrome','white_balance':'kelvin','wb_kelvin':5600})
        self.assertEqual(status,0)
        result=f.h.call(f.sym['recipes_apply'],(r,report),max_instructions=6000000,record_stores=True,
                        include_stack=True,cpsr=0xd3)
        self.assertIsNone(result['failure'])
        sp=result['registers']['sp']
        lowest=min(record['virtual'] for record in result['store_records'] if record['stack'])
        self.assertLessEqual(sp-lowest,1024,f'recipes_apply used {sp-lowest} bytes of the UI task stack')
    def test_legacy_film_without_choice_snapshot_survives_restore(self):
        build = film.modtest.runtime('recipes')
        f, _ = self.fixture(build)
        f.sym = {row['name']: int(row['address'], 16)
                 for row in film.modtest.load_manifest(build)['symbols']}
        status, recipe, report = self.parse(f, {
            'name': 'Old Classic Neg', 'film_simulation': 'Classic Negative X70'})
        self.assertEqual(status, 0)
        self.assertEqual(self.call(f, 'recipes_apply', (recipe, report)), 0)
        self.assertEqual(f.call(0x8a40dc, (0x19a, 0, 0, 7)), 15)
        # Just applied: the film's named choice is the recipe's, not an edit.
        self.assertEqual(self.call(f, 'recipes_edited', (recipe,)), 0)

    def test_edited_compares_every_applied_recipe_field_and_undo(self):
        f=self.mod_fixture()
        status,r,report=self.parse(f,{'film_simulation':'Classic Chrome','white_balance':'kelvin',
                                    'wb_kelvin':5600,'white_balance_red':2,'white_balance_blue':-5})
        self.assertEqual(status,0)
        self.assertEqual(self.call(f,'recipes_apply',(r,report)),0)
        self.assertEqual(self.call(f,'recipes_edited',(r,)),0)
        # Every writable recipe key, including Kelvin, both shift channels and
        # all nine Auto ISO fields. Values enter the actual stock accessor.
        ids=(0x19a,0x1a4,0x173,0x174,0x1b7,0x1c2,0x1b1,0x1b2,0x1af,0x1b0,0x175,
             0x1db,0x1e9,0x1f6,0x203,0x1ea,0x1f7,0x204,0x1eb,0x1f8,0x205)
        for setting in ids:
            with self.subTest(setting=hex(setting)):
                original=f.call(0x8a40dc,(setting,0,0,7))
                f.call(0x8aabb4,(setting,original+1,0,7))
                self.assertEqual(self.call(f,'recipes_edited',(r,)),1)
                f.call(0x8aabb4,(setting,original,0,7))
                self.assertEqual(self.call(f,'recipes_edited',(r,)),0)
        # Renaming and EV hints have no effect on the applied look.
        f.h.write(r+92,b'Renamed\0')
        f.h.write(r+4+21*4,struct.pack('<i',6))
        self.assertEqual(self.call(f,'recipes_edited',(r,)),0)



    def test_xpp_recipe_fields_are_kept_when_edited_on_exr2(self):
        f = self.mod_fixture()
        authored = {'mist': {'type': 'warm', 'grade': '1/4'}, 'shooting': {'photometry': 'raw_highlight'}}
        source = json.dumps({'name': 'XPP Look', **authored})
        status, recipe, _ = self.parse(f, source)
        self.assertEqual(status, 0)
        f.h.write(recipe + 92, b'Edited Look\0')
        updated = json.loads(self.format(f, recipe, source))
        self.assertEqual(updated['name'], 'Edited Look')
        for key, value in authored.items():
            self.assertEqual(updated[key], value)

    def test_xpp_recipe_fields_are_kept_when_edited_on_exr2(self):
        f = self.mod_fixture()
        authored = {'mist': {'type': 'warm', 'grade': '1/4'}, 'shooting': {'photometry': 'raw_highlight'}}
        source = json.dumps({'name': 'XPP Look', **authored})
        status, recipe, _ = self.parse(f, source)
        self.assertEqual(status, 0)
        f.h.write(recipe + 92, b'Edited Look\0')
        updated = json.loads(self.format(f, recipe, source))
        self.assertEqual(updated['name'], 'Edited Look')
        for key, value in authored.items():
            self.assertEqual(updated[key], value)

    def test_all_auto_iso_presets(self):
        f=self.mod_fixture()
        text='{"iso":-3,"auto_iso1":{"base":200,"maximum":800,"min_shutter_denominator":30},"auto_iso2":{"base":400,"maximum":3200,"min_shutter_denominator":60},"auto_iso3":{"base":400,"maximum":6400,"min_shutter_denominator":125}}'
        status,r,report=self.parse(f,text)
        self.assertEqual(status,0)
        self.assertEqual(self.call(f,'recipes_apply',(r,report)),0,f.h.read(report,64))
        self.assertEqual(f.get(0xca6cf0+0x88),5)
        self.assertEqual(f.get(0xca6cf0+0x678),13)
        self.assertEqual(f.get(0xca6cf0+0xb4),8)
        for first, expected in ((0x1e6,[15,12,12]),(0x1f3,[2,0,4]),(0x200,[11,9,6])):
            for bank in (0,3,6):
                for preset,value in enumerate(expected):
                    self.assertEqual(f.call(0x8a40dc,(first+bank+preset,0,0,7)),value)
        for id in (0x1db,0x1dc,0x1de):
            self.assertEqual(f.call(0x8a40dc,(id,0,0,7)),3)
        saved=f.h.alloc(16384)
        self.assertEqual(self.call(f,'recipes_capture',(saved,self.string(f,'Auto presets'),report)),0)
        formatted=self.format(f,saved)
        written,shooting=json.loads(text),defaults(json.loads(formatted))['shooting']
        self.assertEqual(shooting['iso'],'auto_3')
        self.assertEqual(shooting['auto_iso'],{f'preset_{n}':written[f'auto_iso{n}'] for n in (1,2,3)})


    def test_cached_source_saves_without_reads_and_keeps_metadata(self):
        for overrides in (False,True):
            with self.subTest(overrides=overrides):
                f=self.mod_fixture(with_storage=True)
                source={'name':'A','author':'Author','description':'Preserved description','color':2}
                if overrides:source['overrides']={'exr2':{'color':1},'xprocessor5':{'color':3}}
                files={'A.JSN':json.dumps(source).encode()+b' '*(0 if overrides else 1000),
                       'SETTINGS.JSN':b'{"recipes":{"stock_imported":true,"c1":"A.JSN","c2":"A.JSN","active":1}}'}
                self.card(f,files);self.assertGreaterEqual(self.drain(f),0)
                for name in ('First save','Second save'):
                    f.card_operations.clear()
                    self.assertEqual(self.call(f,'recipes_rename',(0,self.string(f,name))),0)
                    self.assertGreaterEqual(self.drain(f),0)
                    self.assertTrue(f.card_operations)
                    # The file's text stays on the card: the save reads it once,
                    # then writes it in place (NOTES.md, "Saves write in place").
                    # A trailing write persists the card map while it is still
                    # unsaved.
                    ops=[op for op,_ in f.card_operations]
                    self.assertEqual(ops[:2],['read','write'],ops)
                    self.assertIn(ops[2:],([],['write']),ops)
                    saved=json.loads(files['A.JSN']);self.assertEqual(saved['author'],'Author')
                    self.assertEqual(saved['description'],'Preserved description')
                    if overrides:
                        self.assertEqual(saved['overrides']['xprocessor5'],{'color':3})
                        self.assertEqual(saved['overrides']['exr2']['name'],name)
                    else:self.assertEqual(saved['name'],name);self.assertNotIn('overrides',saved)
                    for slot in (1,):
                        cached=self.call(f,'recipes_pinned_recipe',(slot,))
                        self.assertNotEqual(cached,0)
                        self.assertEqual(f.h.read(cached+92,64).split(b'\0')[0].decode(),name)
                # A genuine controller CRC error; stock performs its own
                # recovery before reporting the file result.
                f.card_operations.clear()
                target = first_file_sector(f.storage.card.medium(), '/FUJIMOD/RECIPES/A.JSN')
                f.storage.inject_data_error('write', sector=target, after_sectors=0)
                self.assertEqual(self.call(f,'recipes_rename',(0,self.string(f,'Retry'))),0)
                self.assertGreaterEqual(self.drain(f),0)
                self.assertTrue(f.storage.fault_history())
                self.assertEqual([op for op,_ in f.card_operations[:2]],['read','write'],f.card_operations)
                self.assertEqual(json.loads(files['A.JSN'])['author'],'Author')

    def test_new_recipe_reuses_the_catalog_and_never_reads_a_recipe(self):
        f=self.mod_fixture(with_storage=True);files={'NEW00.JSN':b'{"name":"Other"}',
            'SETTINGS.JSN':b'{"recipes":{"stock_imported":true}}'}
        self.card(f,files);self.assertGreaterEqual(self.drain(f),0)
        f.card_operations.clear()
        self.assertEqual(self.call(f,'recipes_create',(self.string(f,'New'),)),0)
        self.assertGreaterEqual(self.drain(f),0)
        # The catalog is already loaded, so creating reads nothing: one write
        # makes the file, and a trailing one persists the card map.
        ops=[op for op,_ in f.card_operations]
        self.assertNotIn('list',ops,ops)
        self.assertIn(ops,(['write'],['write','write']),ops)
        self.assertIn('FUJIMOD/CSETTING/NEW000.JSN',f.storage.files())
        self.assertEqual(json.loads(f.storage.read_file('FUJIMOD/CSETTING/NEW000.JSN'))['name'],'New')


class ChromeRecipeTests(stock.StockRecipeTestCase):
    """recipes linked with color-chrome, which owns the Color Chrome recipe keys:
    parse and format, edit detection and the review rows."""
    @classmethod
    def setUpClass(cls):
        cls.build = film.modtest.runtime('recipes')
        cls.manifest = film.modtest.load_manifest(cls.build)
        cls.symbols = {s['name']: int(s['address'],16) for s in cls.manifest['symbols']}

    mod_fixture = CoreTests.mod_fixture
    call = CoreTests.call
    setUp = CoreTests.setUp
    string = CoreTests.string
    parse = CoreTests.parse
    format = CoreTests.format
    custom_values = CoreTests.custom_values
    custom_apply = CoreTests.custom_apply

    def recipe(self, f, effect='off', blue='off'):
        status, r, _ = self.parse(f, {'name': 'Chrome', 'color_chrome_effect': effect, 'color_chrome_fx_blue': blue})
        self.assertEqual(status, 0)
        return r

    def test_keys_parse_and_format(self):
        f = self.mod_fixture()
        r = self.recipe(f, 'strong', 'weak')
        self.assertEqual(self.custom_values(f, r, CHROME), (2, 1))
        out = json.loads(self.format(f, r))
        self.assertEqual((out['color_chrome_effect'], out['color_chrome_fx_blue']), ('strong', 'weak'))
        self.assertNotIn('color_chrome_effect', json.loads(self.format(f, self.recipe(f))), 'Off is not written')

    def test_a_chrome_only_change_is_a_change(self):
        f = self.mod_fixture()
        a, b = self.recipe(f), self.recipe(f, 'strong')
        self.assertEqual(self.call(f, 'recipes_apply', (a, 0)), 0)
        self.assertEqual(edited_fields(self, f, a) & CHROME_FIELD, 0)
        self.assertEqual(edited_fields(self, f, b) & CHROME_FIELD, CHROME_FIELD)
        c = self.recipe(f, 'off', 'strong')
        self.assertEqual(edited_fields(self, f, c) & CHROME_FIELD, CHROME_FIELD, 'and FX Blue')
        rows = f.h.alloc(2*28)
        self.assertEqual(self.call(f, 'recipes_custom_rows', (a, b, fields_arg(f, CHROME_FIELD), rows)), 1)
        self.assertEqual(self.call(f, 'recipes_custom_rows', (b, c, fields_arg(f, CHROME_FIELD), rows)), 2)

    def test_current_settings_that_differ_mark_the_recipe_edited(self):
        f = self.mod_fixture()
        r = self.recipe(f)
        self.custom_apply(f, CUSTOM_COLOR_CHROME, (0, 0))
        self.assertEqual(edited_fields(self, f, r) & CHROME_FIELD, 0)
        self.custom_apply(f, CUSTOM_COLOR_CHROME, (2, 1))
        self.assertEqual(edited_fields(self, f, r) & CHROME_FIELD, CHROME_FIELD,
                         'the leave review sees a Color Chrome-only change')


class GrainRecipeTests(stock.StockRecipeTestCase):
    """recipes linked with film-grain, which owns the recipe grain keys."""
    @classmethod
    def setUpClass(cls):
        cls.build = film.modtest.runtime('recipes')
        cls.manifest = film.modtest.load_manifest(cls.build)
        cls.symbols = {s['name']: int(s['address'],16) for s in cls.manifest['symbols']}

    def mod_fixture(self):
        f = CoreTests.mod_fixture(self)
        self.prebuilds = []
        f.h.stub(self.symbols['x70_grain_prebuild'], lambda c: self.prebuilds.append(c.arg(0)) or 1,
                 label='Grain field build (50-74 M instructions; film-grain tests cover the handshake)')
        return f

    call = CoreTests.call
    setUp = CoreTests.setUp
    string = CoreTests.string
    parse = CoreTests.parse
    report = CoreTests.report
    format = CoreTests.format
    custom_values = CoreTests.custom_values
    custom_apply = CoreTests.custom_apply

    def grain(self, f):
        return f.get(f.sym['film_grain_graininess']), f.get(f.sym['film_grain_size'])

    def set_grain(self, f, roughness, size):
        self.call(f, 'film_grain_custom_restore', (roughness | size << 8,))

    def issues(self, f, report):
        count=self.report(f,report)[0]
        return [(struct.unpack('<i',f.h.read(report+12+40*i+4,4))[0],
                 f.h.read(report+12+40*i+8,32).split(b'\0')[0].decode()) for i in range(count)]

    def capture(self, f):
        saved, report = f.h.alloc(16384), f.h.alloc(REPORT_SIZE)
        self.call(f, 'recipes_capture', (saved, self.string(f, 'Saved'), report))
        return saved, report

    def test_recipe_grain_loads_into_the_grain_settings(self):
        f=self.mod_fixture()
        for roughness, size, want in (('weak','small',(1,0)),('strong','large',(2,1)),('weak','large',(1,1))):
            with self.subTest(roughness=roughness, size=size):
                status,r,report=self.parse(f,{'name':'Grain','grain_roughness':roughness,'grain_size':size})
                self.assertEqual(status,0)
                self.assertEqual(self.call(f,'recipes_apply',(r,report)),0)
                self.assertEqual(self.grain(f),want)
                self.assertEqual(self.call(f,'recipes_edited',(r,)),0)
        status,r,report=self.parse(f,{'name':'Off'})
        self.assertEqual(self.call(f,'recipes_apply',(r,report)),0)
        self.assertEqual(self.grain(f),(0,0),'a recipe without grain turns it off and resets the size to SMALL')

    def test_capture_writes_every_grain_choice(self):
        f=self.mod_fixture()
        for setting, size, roughness, written_size in ((1,0,'weak','small'),(1,1,'weak','large'),
                                                       (2,0,'strong','small'),(2,1,'strong','large')):
            with self.subTest(roughness=setting, size=size):
                self.set_grain(f,setting,size)
                saved,report=self.capture(f)
                self.assertNotIn((4,'grain_effect'),self.issues(f,report))
                value=json.loads(self.format(f,saved))
                self.assertEqual(value['grain']['roughness'],roughness)
                self.assertEqual(value['grain'].get('size','small'),written_size)
        # Values outside the two-by-two choices (never set by the menu) are reported.
        for setting, size in ((3,0),(1,2)):
            with self.subTest(out_of_range=(setting, size)):
                self.set_grain(f,setting,size)
                saved,report=self.capture(f)
                self.assertIn((4,'grain_effect'),self.issues(f,report),'RECIPE_UNAVAILABLE grain_effect')
                self.assertNotIn('grain',json.loads(self.format(f,saved)))

    def test_grain_changes_mark_the_recipe_edited(self):
        f=self.mod_fixture()
        status,r,report=self.parse(f,{'name':'Grain','grain_roughness':'strong','grain_size':'large'})
        self.assertEqual(self.call(f,'recipes_apply',(r,report)),0)
        self.assertEqual(self.call(f,'recipes_edited',(r,)),0)
        for roughness, size in ((1,1),(2,0),(1,0),(0,1)):
            with self.subTest(roughness=roughness, size=size):
                self.set_grain(f,roughness,size)
                self.assertEqual(self.call(f,'recipes_edited',(r,)),1)
        self.set_grain(f,2,1)
        self.assertEqual(self.call(f,'recipes_edited',(r,)),0)


if __name__=='__main__':unittest.main()
