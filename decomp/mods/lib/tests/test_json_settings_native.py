"""Real ARM settings/recipe/film codecs through the Rust FirmwareHarness.

No camera, no stock code execution replacements. Payloads are the checked mod
manifest; inputs/candidate allocations and explicit mod-state seeds are declared.
"""
import json
import os
import struct
import unittest
from elftools.elf.elffile import ELFFile
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.core_devices import system_timers
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
MODS=('snap-focus','hdmi-rec','controls','menu-theme','aspect-ratio','surround-view','desqueeze','desqueeze-jpeg','framing-guideline','af','recipes','film-sims','card-films','film-editor')
class NativeJSONSettings(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory=modtest.shared('x70-release')
        cls.manifest=json.loads((cls.directory/'manifest.json').read_text())
        cls.symbols={s['name']:s for s in cls.manifest['symbols']}
        with (cls.directory/'mods.elf').open('rb') as stream:
            symbols=list(ELFFile(stream).get_section_by_name('.symtab').iter_symbols())
            # Generated parser candidates carry the actual compiled struct sizes.
            cls.candidate_size=max(s['st_size'] for s in symbols if s.name.split('.')[0]=='candidate')
            for symbol in symbols:
                cls.symbols.setdefault(symbol.name,{'address':hex(symbol['st_value']),'size':symbol['st_size']})
    def setUp(self):
        payloads=[]
        for region in self.manifest['regions']:
            raw=(self.directory/region['file']).read_bytes();self.assertEqual(modtest.sha256(raw),region['sha256']);payloads.append((int(region['address'],16),raw))
        self.h=FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0','section4','section5','overlay48'),ram_fixture=(),payloads=payloads)
        self.h.attach(system_timers())
        # These isolated calls bypass boot, so register the selected body's Fn slots.
        self.call('native_inputs_init')
        self.assertEqual(self.integer('x70_qfn_native_input_status'),0)
    def address(self,name):return int(self.symbols[name]['address'],16)
    def call(self,name,*args):
        result=self.h.call(self.address(name),args,max_instructions=2000000)
        self.assertIsNone(result['failure'],(name,result));self.assertTrue(result['returned'],(name,result));return struct.unpack('<i',struct.pack('<I',result['return_value']))[0]
    def text(self,value):
        raw=(json.dumps(value) if not isinstance(value,str) else value).encode();p=self.h.alloc(len(raw)+1);self.h.write(p,raw+b'\0');return p,len(raw)
    def test_real_generated_parser_serializer_round_trip(self):
        for section in ('controls_function','controls_dial','controls_quick_menu','menu','recipe','film','af','screen','snap_focus','save_data','recipes','hdmi'):
            with self.subTest(section=section):
                if 'json_parse_settings_'+section+'_with_len' not in self.symbols:continue
                p,n=self.text({});candidate=self.h.alloc(self.candidate_size);out=self.h.alloc(8192)
                self.assertEqual(self.call('json_parse_settings_'+section+'_with_len',p,n,candidate),0)
                writer=self.h.alloc(36);self.h.write(writer,struct.pack('<9I',out,8192,0,0,1,0,0,0,0))
                self.assertEqual(self.call('json_emit_settings_'+section,candidate,0,writer),0)
                length=self.call('x70_json_finish',writer);self.assertGreater(length,0)
                raw=self.h.read(out,length);json.loads(raw)
                self.assertEqual(self.call('json_parse_settings_'+section+'_with_len',out,length,candidate),0)
    def test_recipe_ofr_processor_override_and_metadata(self):
        recipe=self.h.alloc(16384);report=self.h.alloc(2048)
        p,n=self.text({'name':'Test','author':'Author','highlight':0.5,'overrides':{'exr2':{'highlight':1}}})
        self.assertEqual(self.call('recipes_parse',recipe,p,n,report),0)
        self.assertEqual(struct.unpack('<i',self.h.read(recipe+4+6*4,4))[0],1)
        out=self.h.alloc(8192);length=self.call('recipes_format_file',recipe,p,out,8192);self.assertGreater(length,0)
        doc=json.loads(self.h.read(out,length));self.assertEqual(doc['author'],'Author');self.assertEqual(doc['overrides']['exr2']['highlight'],1)
        self.assertEqual(self.call('recipes_parse',recipe,out,length,report),0)
        before=self.h.read(recipe,16384);p,n=self.text({'highlight':'not a number'})
        self.assertLess(self.call('recipes_parse',recipe,p,n,report),0);self.assertEqual(self.h.read(recipe,16384),before)
    def test_recipe_save_omits_defaults_but_keeps_explicit_default_override(self):
        recipe=self.h.alloc(16384);p,n=self.text({'author':'Author','color':2,'overrides':{'exr2':{'color':1},'xprocessor5':{'color':3}}})
        self.assertEqual(self.call('recipes_parse',recipe,p,n,0),0)
        self.h.write(recipe+4+8*4,struct.pack('<i',0)) # native color edited to schema default
        out=self.h.alloc(8192);length=self.call('recipes_format_file',recipe,p,out,8192)
        self.assertGreater(length,0);doc=json.loads(self.h.read(out,length))
        self.assertEqual(doc['color'],2);self.assertEqual(doc['overrides']['exr2'],{'color':0})
        self.assertEqual(doc['overrides']['xprocessor5'],{'color':3});self.assertEqual(doc['author'],'Author')
        self.assertEqual(self.call('recipes_parse',recipe,out,length,0),0)
    def test_film_json_defaults_processor_and_editor_roundtrip(self):
        film=self.h.alloc(16384);self.h.write(film,struct.pack('<I',200));self.h.write(film+406,b'200TEST.JSN\0')
        p,n=self.text({'name':'Film','author':'Author','base':'classic-neg','overrides':{'exr2':{'name':'Approximation'}}})
        self.assertEqual(self.call('FM_FilmDocument_parse',film,p,n),0)
        out=self.h.alloc(8192);length=self.call('FM_FilmDocument_format',film,p,out,8192);self.assertGreater(length,0)
        doc=json.loads(self.h.read(out,length));self.assertEqual(doc['author'],'Author');self.assertIn('exr2',doc['overrides'])
        self.assertEqual(self.call('FM_FilmDocument_parse',film,out,length),0)
    def parse_section(self,section,value):
        descriptor=self.address(section);buffer=struct.unpack('<I',self.h.read(descriptor+16,4))[0]
        raw=json.dumps(value).encode();self.h.replace_payload(buffer&~0x40000000,raw,reason='Declared JSON settings input')
        return self.call('x70_settings_parse',descriptor,len(raw))
    def integer(self,name):return struct.unpack('<i',self.h.read(self.address(name),4))[0]
    def test_normal_mod_sections_publish_only_valid_candidates(self):
        self.assertEqual(self.parse_section('x70_menu_settings',{'style':'eva01'}),1)
        self.assertEqual(self.integer('x70_menu_style_selected'),4)
        self.assertLess(self.parse_section('x70_menu_settings',{'style':'typo'}),0)
        self.assertEqual(self.integer('x70_menu_style_selected'),4)
        self.assertEqual(self.parse_section('hdmi_rec_settings',{'behavior':'stock'}),1)
        self.assertEqual(self.integer('hdmi_rec_enabled'),0)
        self.assertLess(self.parse_section('hdmi_rec_settings',{'behavior':'typo'}),0)
        self.assertEqual(self.integer('hdmi_rec_enabled'),0)
    def test_af_json_cross_validation_is_atomic(self):
        self.assertEqual(self.parse_section('af_settings',{'pd_frames':2,'contrast_window':5}),1)
        size=int(self.symbols['af_effective']['size']);before=self.h.read(self.address('af_effective'),size)
        self.assertLess(self.parse_section('af_settings',{'contrast_window':2}),0)
        self.assertEqual(self.h.read(self.address('af_effective'),size),before)
    def test_unavailable_function_actions_restore_stock_and_stock_clears_override(self):
        descriptor=self.address('function_settings')
        buffer=struct.unpack('<I',self.h.read(descriptor+16,4))[0]
        self.assertEqual(self.parse_section('function_settings',{'selector_up':'missing-feature'}),1)
        size=self.call('x70_settings_format',descriptor)
        self.assertEqual(json.loads(self.h.read(buffer,size)),{})
        self.assertEqual(self.parse_section('function_settings',{'selector_up':'aspect_ratio'}),1)
        size=self.call('x70_settings_format',descriptor)
        self.assertEqual(json.loads(self.h.read(buffer,size)),{'selector_up':'aspect_ratio'})
        self.assertEqual(self.call('x70_qfn_assign',1,0),0)
        requested=struct.unpack('<I',self.h.read(descriptor+92,4))[0];self.assertEqual(requested,1)
        size=self.call('x70_settings_format',descriptor);self.assertEqual(json.loads(self.h.read(buffer,size)),{})
        self.assertEqual(self.call('x70_qfn_assign',1,0),0)
        self.assertEqual(struct.unpack('<I',self.h.read(descriptor+92,4))[0],requested)
    def test_body_mapping_matches_stock_key_table(self):
        keys=(0x3d,2,4,5,3,0x27,0x226,0x22d)
        names=('fn1','selector_up','selector_left','selector_right','selector_down','fn6','fn7','fn8')
        descriptor=self.address('function_settings')
        buffer=struct.unpack('<I',self.h.read(descriptor+16,4))[0]
        for selector,(key,name) in enumerate(zip(keys,names)):
            result=self.h.call(0x8a1f58,(key,),max_instructions=10000)
            self.assertIsNone(result['failure']);self.assertEqual(result['return_value'],selector)
            self.assertEqual(self.parse_section('function_settings',{name:'aspect_ratio'}),1)
            self.assertEqual(self.call('x70_qfn_assign',selector,0),0)
            size=self.call('x70_settings_format',descriptor)
            self.assertEqual(json.loads(self.h.read(buffer,size)),{})
    def test_inactive_unknown_recipe_fields_are_not_passed_through(self):
        recipe=self.h.alloc(16384);p,n=self.text({'overrides':{'xprocessor5':{'unknown':3}}})
        self.assertLess(self.call('recipes_parse',recipe,p,n,0),0)
    def test_named_variants_rejected_by_recipe_and_film(self):
        for entry in ('recipes_parse','FM_FilmDocument_parse'):
            candidate=self.h.alloc(16384)
            for document in ({'variant':'warm'},{'variants':{'warm':{'name':'Warm'}}}):
                with self.subTest(entry=entry,document=document):
                    p,n=self.text(document)
                    self.assertLess(self.call(entry,candidate,p,n,0) if entry=='recipes_parse' else self.call(entry,candidate,p,n),0)
    def test_legacy_formats_rejected_by_every_codec(self):
        for section in ('menu','recipe','film','snap_focus'):
            p,n=self.text('name=legacy\n');candidate=self.h.alloc(4096)
            self.assertEqual(self.call('json_parse_settings_'+section+'_with_len',p,n,candidate),1)
if __name__=='__main__':unittest.main()
