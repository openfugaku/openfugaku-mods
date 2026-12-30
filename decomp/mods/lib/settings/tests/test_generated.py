"""Canonical camera codecs, strict JSON and overlays under ASan/UBSan."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from decomp.mods.lib.settings.generate import generate
from decomp.mods.lib.settings.host_inputs import request as settings_generated
from tools.ctest.ninja import HostBuilder, HostLink, HostObject
import pytest
from tools.sd_v2_build import SettingsCodecsRequest

pytestmark = pytest.mark.ninja_build(SettingsCodecsRequest())

COMPONENT = Path(__file__).resolve().parents[1]
ROOT = COMPONENT.parents[3]
SANITIZE = (('-fsanitize=undefined',) if sys.platform == 'darwin'
            else ('-fsanitize=address,undefined',))


def build_settings_check(name, sources, includes, *, cc, extra_flags):
    flags = ('-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
             *extra_flags, *SANITIZE)
    objects = tuple(HostObject(source, flags, includes, optional_warnings=False) for source in sources)
    return HostBuilder(ROOT, cc=cc).build_check(HostLink(name, objects, SANITIZE))


def compile_driver():
    settings_output = settings_generated()
    sources = (COMPONENT/'json.c', COMPONENT.parent/'json/json.c', *sorted((settings_output).glob('*.c')),
               COMPONENT/'generated/stock-choice/stock_choice_storage_profiles.generated.c',
               COMPONENT/'tests/driver.c')
    return build_settings_check('settings-json-driver', sources,
                                (settings_output, COMPONENT/'include', COMPONENT.parent/'json/include'),
                                cc=os.environ.get('CC') or 'cc', extra_flags=('-Wno-unused-function',))


def emitted(executable,document,codec='recipe',capacity=8192):
    if not isinstance(document,str):document=json.dumps(document)
    result=subprocess.run([str(executable),codec,str(capacity)],input=document,text=True,capture_output=True,check=True)
    return result.stdout.removesuffix('\n') # driver's puts adds one newline

def run(executable,document,codec='recipe',capacity=8192):
    text=emitted(executable,document,codec,capacity)
    return None if text=='ERROR' else json.loads(text)


class SettingsGenerationTests(unittest.TestCase):
    def test_default_catalog_generates_action_and_binding_vocabulary(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            catalog = {"schema": 1, "actions": [], "legacy_enrollments": []}
            with patch("decomp.tools.mod_ninja.request_action_catalog", return_value=catalog) as request_catalog:
                generate(output)
            request_catalog.assert_called_once_with()
            self.assertNotIn('.generated.h', (output / 'screen.h').read_text())
            self.assertIn('actions.generated.h', (output / 'controls_function.h').read_text())
            for header in output.glob('*.h'):
                text = header.read_text()
                if 'Generated type declarations' not in text:
                    continue
                for model, vocabulary in (('x70_action_t', 'actions'), ('fujimod_binding_t', 'bindings')):
                    with self.subTest(header=header.name, model=model):
                        self.assertEqual(f'#include <{vocabulary}.generated.h>' in text, model in text)
            for name in ("actions.c", "actions.generated.h", "bindings.c", "bindings.generated.h"):
                with self.subTest(name=name):
                    self.assertTrue((output / name).is_file())


class GeneratedSettingsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):cls.executable=compile_driver()
    def test_all_codecs_default_and_round_trip(self):
        for name in ('software_nd','snap_focus','hdmi','controls_dial','controls_function','controls_quick_menu','menu','screen','save_data','recipes','af','recipe','film','stock_choices','stock_choice_storage','teleconverter','film_icons','updates','appearance','dev_tools'):
            with self.subTest(name=name):
                value=run(self.executable,{},name)
                self.assertIsNotNone(value)
                self.assertEqual(run(self.executable,value,name),value)
    def test_build_overlay_default_and_saved_choices(self):
        self.assertEqual(run(self.executable, {}, 'dev_tools'), {})
        self.assertEqual(run(self.executable, {'build_overlay': False}, 'dev_tools'), {})
        self.assertEqual(run(self.executable, {'build_overlay': True}, 'dev_tools'),
                         {'build_overlay': True})
        self.assertIsNone(run(self.executable, {'build_overlay': 'off'}, 'dev_tools'))

    def test_card_film_position(self):
        self.assertEqual(run(self.executable, {'position':'after_color'}, 'film'), {'position':'after_color'})
        self.assertEqual(run(self.executable, {'position':'last'}, 'film'), {})
        self.assertIsNone(run(self.executable, {'position':'first'}, 'film'))

    def test_recipe_editor_material_and_glass_dials(self):
        codec = 'recipe_editor'
        defaults = {'material': 'glass', 'glass_opacity': 35, 'glass_contrast': 60,
                    'glass_lightness': 50}
        self.assertEqual(run(self.executable, defaults, codec), {})
        for material in ('high-contrast', 'fujimod'):
            settings = {'material': material, 'glass_opacity': 0, 'glass_contrast': 150,
                        'glass_lightness': 100,
                        'rounded': False, 'uppercase': True}
            self.assertEqual(run(self.executable, settings, codec), settings)
        for field, maximum in (('glass_opacity', 100), ('glass_contrast', 150), ('glass_lightness', 100)):
            for invalid in (-1, maximum + 1, 0.5, True):
                with self.subTest(field=field, value=invalid):
                    self.assertIsNone(run(self.executable, {field: invalid}, codec))
        self.assertIsNone(run(self.executable, {'material': 'unknown'}, codec))

    def test_film_icons_pack(self):
        # FILM ICONS: STOCK is the omitted default; TILES and FRAMES persist.
        self.assertEqual(run(self.executable,{},'film_icons'),{})
        self.assertEqual(run(self.executable,{'pack':'stock'},'film_icons'),{})
        for value in ('tiles','frames'):
            self.assertEqual(run(self.executable,{'pack':value},'film_icons'),{'pack':value})
        for invalid in ({'pack':'a'},{'pack':'e'},{'pack':1},{'pack':'TILES'},{'icons':'tiles'}):
            with self.subTest(invalid=invalid):self.assertIsNone(run(self.executable,invalid,'film_icons'))
    def test_updates_server_bounds(self):
        self.assertEqual(run(self.executable,{},'updates'),{})
        server={'host':'10.0.0.80','port':18443,'last_checked':1760000000}
        self.assertEqual(run(self.executable,server,'updates'),server)
        self.assertEqual(run(self.executable,{'host':'fujimod.com','port':443,'last_checked':0},'updates'),{})
        self.assertEqual(run(self.executable,{'last_checked':1},'updates'),{'last_checked':1})
        for bad in ({'host':''},{'host':'a'*254},{'port':0},{'port':65536},{'host':'a','path':'/'},
                    {'last_checked':-1},{'last_checked':True},{'last_checked':'now'}):
            with self.subTest(bad=bad):self.assertIsNone(run(self.executable,bad,'updates'))

    def test_appearance_swatches_and_background(self):
        """Swatch indices 0-11 and background -2 (BLACK) through 47 from the shared section."""
        self.assertEqual(run(self.executable,{},'appearance'),{})
        self.assertEqual(run(self.executable,{'rec':0,'setup':5,'play':3,'background':-1},'appearance'),{})
        for document in ({'rec':11,'setup':0,'play':11,'background':0},
                         {'rec':1},{'setup':4},{'play':2},{'background':-2},{'background':47}):
            with self.subTest(document=document):
                expected={key:value for key,value in document.items()
                          if (key,value) not in (('rec',0),('setup',5),('play',3),('background',-1))}
                self.assertEqual(run(self.executable,document,'appearance'),expected)
        for document in ({'rec':-1},{'rec':12},{'setup':12},{'play':-1},
                         {'background':-3},{'background':48},
                         {'rec':True},{'background':'gray'},{'accent':1}):
            with self.subTest(document=document):
                self.assertIsNone(run(self.executable,document,'appearance'))
        # THEME and TEXT SIZE; other names refuse the section.
        self.assertEqual(run(self.executable,{'theme':'default','text_size':'normal'},'appearance'),{})
        document={'theme':'fuji_dark','text_size':'small'}
        self.assertEqual(run(self.executable,document,'appearance'),document)
        self.assertEqual(run(self.executable,{'text_size':'large'},'appearance'),{'text_size':'large'})
        for bad in ({'theme':'night'},{'theme':1},{'text_size':'xl'},{'text_size':2}):
            with self.subTest(bad=bad):self.assertIsNone(run(self.executable,bad,'appearance'))
    def test_teleconverter_focal_lengths(self):
        for value in ('35mm','50mm'):
            self.assertEqual(run(self.executable,{'focal_length':value},'teleconverter'),{'focal_length':value})
        self.assertEqual(run(self.executable,{'focal_length':'28mm'},'teleconverter'),{})
        for invalid in ({'focal_length':'OFF'},{'focal_length':35},{'zoom':'35mm'}):
            self.assertIsNone(run(self.executable,invalid,'teleconverter'),invalid)
    def test_software_nd_named_strength_and_selection_round_trip(self):
        for strength in ('auto','nd2','nd4','nd8','nd16'):
            for selected in (False,True):
                document={'strength':strength,'selected':selected}
                expected={key:value for key,value in document.items() if value not in ('auto',False)}
                self.assertEqual(run(self.executable,document,'software_nd'),expected)
        for document in ({'strength':'ND16'},{'strength':4},{'selected':1},
                         {'generation':1},{'frames':16},{'strength':'off'},
                         '{"selected":true,"selected":false}'):
            self.assertIsNone(run(self.executable,document,'software_nd'))

    def test_aspect_ratio_values_and_bounded_catalogs(self):
        doc={'aspect_ratio':{'width':2,'height':1},
             'custom_aspect_ratios':[{'width':2+i,'height':1} for i in range(8)],
             'disabled_aspect_ratios':[{'width':7,'height':6}]}
        self.assertEqual(run(self.executable,doc,'screen'),doc)
        for invalid in ({'aspect':'3_2'},
                        {'aspect_ratio':{'width':0,'height':1}},
                        {'aspect_ratio':{'width':65536,'height':1}},
                        {'aspect_ratio':{'width':True,'height':1}},
                        {'custom_aspect_ratios':[{'width':2,'height':1}]*9},
                        {'disabled_aspect_ratios':[{'width':2,'height':1}]*18},
                        {'enabled_aspect_ratios':[{'width':2,'height':1}]*3}):
            with self.subTest(invalid=invalid):self.assertIsNone(run(self.executable,invalid,'screen'))

    def test_menu_styles_and_ignored_properties(self):
        self.assertEqual(run(self.executable, {}, 'menu'), {})
        self.assertEqual(run(self.executable, {'style':'fujimod'}, 'menu'), {})
        for style in ('stock', 'x100vi', 'cupertino', 'teenage', 'eva01'):
            self.assertEqual(run(self.executable, {'style':style}, 'menu'), {'style':style})
        self.assertEqual(run(self.executable, {'theme':'eva01'}, 'menu'), {})
        self.assertEqual(run(self.executable, {'theme':{'obsolete':[1,2]}, 'style':'x100vi'}, 'menu'), {'style':'x100vi'})
        self.assertIsNone(run(self.executable, {'style':'typo'}, 'menu'))

    def test_menu_quick_start_minutes(self):
        # lib/quick-start: minutes, default 0 (OFF) omitted; preferences.c maps them.
        self.assertEqual(run(self.executable, {'quick_start':0}, 'menu'), {})
        for minutes in (10, 23):
            self.assertEqual(run(self.executable, {'quick_start':minutes}, 'menu'), {'quick_start':minutes})
        self.assertEqual(run(self.executable, {'style':'stock','quick_start':23}, 'menu'),
                         {'style':'stock','quick_start':23})
        self.assertIsNone(run(self.executable, {'quick_start':'10min'}, 'menu'))

    def test_defaults_are_omitted_recursively(self):
        for codec in ('recipe','film','screen','af','controls_function','controls_quick_menu','teleconverter'):
            self.assertEqual(run(self.executable,{},codec),{})
        self.assertEqual(run(self.executable,{'focal_length':'35mm'},'teleconverter'),
                         {'focal_length':'35mm'})
        self.assertEqual(run(self.executable,{'remember_zoom':True},'teleconverter'),
                         {'remember_zoom':True})
        self.assertEqual(run(self.executable,{'shooting':{'auto_iso':{'preset_1':{'base':200,'maximum':1600}}}}),
                         {'shooting':{'auto_iso':{'preset_1':{'maximum':1600}}}})

        legacy = {'name': 'Legacy'}
        self.assertEqual(run(self.executable, legacy), legacy)
        for mode in ('off', 'on'):
            with self.subTest(mode=mode):
                saved = dict(legacy, matte={
                    'enabled': mode, 'color': 'gray_50', 'border': '64_px', 'shrink': True,
                    'ratio': {'width': 65535, 'height': 32768}})
                self.assertEqual(run(self.executable, saved), saved)
        self.assertIsNone(run(self.executable, dict(legacy, matte={'ratio': {'width': 65536}})))

    def test_named_controls_and_generated_actions(self):
        self.assertEqual(run(self.executable,{'selector_up':'aspect_ratio'},'controls_function'),{'selector_up':'aspect_ratio'})
        self.assertEqual(run(self.executable,r'{"selector_up":"aspect\u005fratio"}','controls_function'),{'selector_up':'aspect_ratio'})
        self.assertEqual(run(self.executable,{'1':'surround_view','16':'select_recipe'},'controls_quick_menu'),{'1':'surround_view','16':'select_recipe'})
        self.assertEqual(run(self.executable,{'1':'unregistered'},'controls_quick_menu'),{})
        self.assertIsNone(run(self.executable,{'0':'aspect_ratio'},'controls_quick_menu'))
        self.assertEqual(run(self.executable,{'selector_up':'unset'},'controls_function'),{})
    def test_shared_catalog_codecs_keep_defaults_escapes_and_domain_boundaries(self):
        self.assertEqual(run(self.executable,{},'controls_dial'),{})
        self.assertEqual(run(self.executable,{'af_ae_lock_button':{'action':'stock'}},'controls_dial'),
                         {'af_ae_lock_button':{'action':'stock'}})
        self.assertEqual(run(self.executable,{'af_lock_button':{'action':'stock','action_selected':True}},'controls_dial'),
                         {'af_lock_button':{'action_selected':True}})
        self.assertIsNone(run(self.executable,{'fn1_button':{'action_selected':1}},'controls_dial'))
        self.assertEqual(run(self.executable,r'{"quick_menu_button":{"action":"snap\u005ffocus"}}','controls_dial'),
                         {'quick_menu_button':{'action':'snap_focus'}})
        for value in ('x'*64,'snap_focus\0'):
            self.assertIsNone(run(self.executable,{'fn1':value},'controls_function'))
        for value in ('x'*64,'snap_focus\0'):
            self.assertIsNone(run(self.executable,{'quick_menu_button':{'action':value}},'controls_dial'))
    def test_shared_action_identity_round_trips_in_function_and_button_settings(self):
        self.assertEqual(run(self.executable,{'fn1':'raw_view'},'controls_function'),
                         {'fn1':'raw_view'})
        self.assertEqual(run(self.executable,{'quick_menu_button':{'action':'raw_view'}},'controls_dial'),
                         {'quick_menu_button':{'action':'raw_view'}})
        schema=json.loads((COMPONENT/'generated/settings.schema.json').read_text())
        self.assertIn('raw_view',schema['properties']['controls']['properties']['dial']
                      ['properties']['quick_menu_button']['properties']['action']['enum'])
    def test_action_objects_refuse_duplicates_and_default_absent_fields(self):
        # controls.function and controls.quick_menu share the table-driven codec.
        # The strict document layer refuses duplicate keys before any codec runs.
        for codec, first, last in (('controls_function', 'fn1', 'ae_af_l'), ('controls_quick_menu', '1', '16')):
            with self.subTest(codec=codec):
                self.assertIsNone(run(self.executable, f'{{"{first}":"aspect_ratio","{first}":"aspect_ratio"}}', codec))
                self.assertIsNone(run(self.executable, f'{{"{last}":"aspect_ratio","{first}":"unset","{last}":"unset"}}', codec))
                self.assertEqual(run(self.executable, {last: 'aspect_ratio'}, codec), {last: 'aspect_ratio'})
                self.assertEqual(run(self.executable, {}, codec), {})
    def test_removed_and_unknown_action_names_fall_back_without_dropping_valid_bindings(self):
        for name in ('stills_movie', 'unregistered', 'snap_focus_suffix'):
            with self.subTest(name=name):
                for codec, key in (('controls_function', 'selector_up'), ('controls_quick_menu', '1')):
                    self.assertEqual(run(self.executable,{key:name},codec),{})
                doc={'auto_mode_selector_lever':{'action':name,'positions':['16','0']},
                     'drive_button':{'action':name},'af_ae_lock_button':{'action':name},
                     'command_control':{'action':'iso'}}
                encoded=run(self.executable,doc,'controls_dial')
                self.assertEqual(encoded['af_ae_lock_button']['action'],'stock')
                self.assertEqual(encoded['command_control']['action'],'iso')
                self.assertNotIn('action',encoded['auto_mode_selector_lever'])
                self.assertNotIn('drive_button',encoded)
        for codec,doc in (('controls_dial',{'drive_button':{'action':16}}),
                          ('controls_function',{'selector_up':None}),
                          ('controls_quick_menu',{'1':False})):
            with self.subTest(codec=codec):self.assertIsNone(run(self.executable,doc,codec))
        schema=json.loads((COMPONENT/'generated/settings.schema.json').read_text())
        self.assertNotIn('stills_movie',json.dumps(schema))

    def test_every_physical_binding_round_trips_within_the_shared_document_buffer(self):
        counts={'exposure_compensation_dial':20,'shutter_speed_dial':17,'aperture_ring':17,'auto_mode_selector_lever':2,'focus_mode_selector':3}
        document={name:{'action':'film_simulation','positions':['v'*63]*count} for name,count in counts.items()}
        document.update({name:{'action':'film_simulation'}
                         for name in ('af_ae_lock_button','drive_button','quick_menu_button','command_control_press')})
        document.update({name:{'action':'film_simulation'} for name in ('command_control','control_ring')})
        text=emitted(self.executable,document,'controls_dial',8192)
        self.assertEqual(json.loads(text),document)
        self.assertLess(len(text.encode()),8192)

    def test_named_stock_choice_snapshots_round_trip_without_numeric_mod_keys(self):
        snapshot={'values':[{'setting':'image_quality','value':'ultra_fine'}]}
        self.assertEqual(run(self.executable,snapshot,'stock_choices'),snapshot)
        self.assertEqual(run(self.executable,{'current':snapshot},'stock_choice_storage'),{'current':snapshot})
        for snapshot in ({'values':[{'value':'missing_setting'}]},
                         {'values':[{'setting':'x','value':'y','stock':-1}]},
                         {'values':[{'setting':'x'}]*17}):
            self.assertIsNone(run(self.executable,snapshot,'stock_choices'))
    def test_twelve_named_choices_fill_current_and_all_custom_storage_slots(self):
        snapshot={'values':[{'setting':'setting_'+str(i),'value':'value_'+str(i)} for i in range(12)]}
        self.assertEqual(run(self.executable,snapshot,'stock_choices'),snapshot)
        document={name:snapshot for name in ('current','c1','c2','c3','c4','c5','c6','c7')}
        self.assertEqual(run(self.executable,document,'stock_choice_storage'),document)
        self.assertIsNone(run(self.executable,{'values':snapshot['values']+[{'setting':'x'+str(i)} for i in range(5)]},'stock_choices'))

    def test_button_actions_and_position_storage(self):
        doc={'quick_menu_button':{'action':'aspect_ratio'}}
        self.assertEqual(run(self.executable,doc,'controls_dial'),doc)
        doc={'focus_mode_selector':{'action':'aspect_ratio','positions':['4:3','16:9','1:1']}}
        self.assertEqual(run(self.executable,doc,'controls_dial'),doc)
        for doc in ({'focus_mode_selector':{'positions':['x']*4}},
                    {'quick_menu_button':{'press':'next'}}, {'quick_menu_button':{'value':'1:1'}},
                    {'quick_menu_button':{'positions':['1:1']}},
                    {'control_ring':{'press':'previous'}}, {'auto_mode_selector_lever':'stills_movie'}):
            self.assertIsNone(run(self.executable,doc,'controls_dial'))
    def test_pretty_output_matches_standard_indentation(self):
        for codec,doc in [('menu',{'style':'eva01'}),('recipe',{'author':'café 📷 " \\ {} [] , :'}),('film',{'matrix':[1,2,3],'tone_curve':{'combined':{'points':[4,5]}}}),('controls_quick_menu',{'1':'aspect_ratio','16':'select_recipe'})]:
            with self.subTest(codec=codec):
                text=emitted(self.executable,doc,codec)
                self.assertEqual(text,json.dumps(json.loads(text),ensure_ascii=False,indent=2)+'\n')
    def test_pretty_output_capacity_includes_whitespace_and_terminator(self):
        text=emitted(self.executable,{'theme':'eva01'},'menu');size=len(text.encode())
        self.assertEqual(emitted(self.executable,{'theme':'eva01'},'menu',size+1),text)
        self.assertEqual(emitted(self.executable,{'theme':'eva01'},'menu',size),'ERROR')
    def test_edited_envelope_is_also_pretty_printed(self):
        source={'name':'Warm','overrides':{'other':{'array':[{},[],{'text':'\" \\ , : {} []\n'}]}}}
        doc={'source':json.dumps(source),'old':'{}','patch':'{}'}
        text=emitted(self.executable,doc,'overlay')
        source['overrides']['exr2']={}
        self.assertEqual(text,json.dumps(source,ensure_ascii=False,indent=2)+'\n')
    def test_strings_decoded_owned_and_escaped(self):
        for value in ['A\nB','quotes " and slash \\', 'café 📷','a'*127]:
            with self.subTest(value=value):self.assertEqual(run(self.executable,{'author':value})['author'],value)
        self.assertIsNone(run(self.executable,{'author':'a'*128}))
        self.assertEqual(run(self.executable,'{"author":"\\uD83D\\uDCF7"}')['author'],'📷')
    def test_reject_invalid_json(self):
        for text in ['{"v":1,}','{"color":01}','{"color":+1}','{} {}','{"name":"a" "color":1}','{"name":"\\uD800"}','{"name":"\\u0000"}','{"name":"a","\\u006eame":"b"}','{"iso":9223372036854775809}','{"highlight":1e9999}','{"iso":-9223372036854775809}','{"name":"line\nbreak"}']:
            with self.subTest(text=text):self.assertIsNone(run(self.executable,text))
        self.assertIsNone(run(self.executable,'{"enabled":truth}','snap_focus'))
    def test_schema_ranges_types_enums_unknowns(self):
        for doc in [{'color':5},{'highlight':-3},{'v':2},{'white_balance':'nope'},{'iso':True},{'unknown':1},{'author':None}]:
            with self.subTest(doc=doc):self.assertIsNone(run(self.executable,doc))
    def test_serialization_capacity(self):self.assertIsNone(run(self.executable,{"author":"too long"},capacity=8))
    def test_settings_overlay_preserves_omitted_fields_and_replaces_arrays(self):
        base = {"screen": {"framing_guideline": "golden_ratio", "other": [1, 2]}, "keep": True}
        patch = {"screen": {"framing_guideline": "off", "other": [3], "enabled": False}}
        result = run(self.executable, {"source": json.dumps(base), "old": "{}", "patch": json.dumps(patch)}, "merge_objects")
        self.assertEqual(result, {"screen": patch["screen"], "keep": True})

    def test_settings_overlay_rejects_malformed_or_oversized_documents(self):
        for base, patch in [('{"x": [', '1]}, {}'), ('{}', '[]'), ('{}', '{"x": 1, "x": 2}')]:
            with self.subTest(base=base, patch=patch):
                self.assertIsNone(run(self.executable, {"source": base, "old": "{}", "patch": patch}, "merge_objects"))
        self.assertIsNone(run(self.executable, {"source": "{}", "old": "{}", "patch": '{"x": 1}'}, "merge_objects", capacity=7))

    def test_recursive_processor_before_defaults(self):
        doc={'name':'base','tone_curve':{'combined':{'points':[1,2],'widths':[8]}},'overrides':{'exr2':{'tone_curve':{'combined':{'points':[3]}}},'xprocessor5':{'name':'future'}}}
        self.assertEqual(run(self.executable,doc,'resolve'),{'name':'base','tone_curve':{'combined':{'points':[3],'widths':[8]}}})
    def test_named_variants_are_rejected(self):
        for field,value in [('variant','warm'),('variants',{'warm':{'color':2}})]:
            for codec in ('check_recipe','check_film'):
                with self.subTest(field=field,codec=codec):
                    self.assertIsNone(run(self.executable,{field:value},codec))
                    self.assertIsNone(run(self.executable,{'overrides':{'other':{field:value}}},codec))
    def test_edits_preserve_other_processors(self):
        source={'color':0,'overrides':{'exr2':{'highlight':1},'xprocessor5':{'highlight':0.5}}}
        old={'color':0,'highlight':1};patch={'color':3,'highlight':1}
        saved=run(self.executable,{'source':json.dumps(source),'old':json.dumps(old),'patch':json.dumps(patch)},'overlay')
        self.assertEqual(saved['color'],0)
        self.assertEqual(saved['overrides']['xprocessor5'],source['overrides']['xprocessor5'])
        self.assertEqual(run(self.executable,saved,'resolve'),patch)
    def test_override_omission_compares_to_inheritance(self):
        for source,patch,expected in [
            ({'color':2},{'color':0},{'color':0}),
            ({'color':2,'overrides':{'exr2':{'color':1}}},{'color':2},{}),
        ]:
            doc={'source':json.dumps(source),'old':'{}','patch':json.dumps(patch)}
            saved=run(self.executable,doc,'edit_recipe')
            override=saved['overrides']['exr2']
            self.assertEqual(override,expected)
            self.assertEqual(run(self.executable,saved,'resolve')['color'],patch['color'])
    def test_integer_spellings_are_exact_and_half_steps_are_enforced(self):
        self.assertEqual(run(self.executable,'{"color":2e0}'),{'color':2})
        self.assertEqual(run(self.executable,'{"color":0.000}'),{})
        self.assertIsNone(run(self.executable,'{"color":2.0001}'))
        self.assertIsNone(run(self.executable,{'highlight':0.25}))
    def test_document_workspace_refuses_reentry_and_unlocks(self):
        source={'name':'kept','overrides':{'other':{'name':'untouched'}}}
        result=run(self.executable,source,'workspace')
        self.assertEqual(result,{'name':'kept','overrides':{'other':{'name':'untouched'},'exr2':{'color':3}}})
    def test_processor_none_leaves_base(self):
        self.assertEqual(run(self.executable,{'name':'a','overrides':{'other':{'name':'b'}}},'resolve'),{'name':'a'})
if __name__=='__main__':unittest.main()
