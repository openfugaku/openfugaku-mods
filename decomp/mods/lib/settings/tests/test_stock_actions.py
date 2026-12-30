"""Compiler assignment metadata controls action and binding vocabularies."""
from decomp.mods.lib.settings.host_inputs import request as settings_generated
import re
import unittest

from .. import action_identities, generate
from .test_generated import compile_driver, run
import pytest
from tools.sd_v2_build import SettingsCodecsRequest

pytestmark = pytest.mark.ninja_build(SettingsCodecsRequest())


class StockActionCodecTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.driver=compile_driver()

    def test_seeded_ordinals_remain_explicit_in_generated_headers(self):
        settings_output = settings_generated()
        seed=action_identities.load()
        for filename,prefix,namespace in (
                ('actions.generated.h','X70_ACTION_','actions'),
                ('bindings.generated.h','FUJIMOD_BINDING_','bindings')):
            text=(settings_output/filename).read_text()
            rows={name.lower():int(index) for name,index in re.findall(
                r'^    '+prefix+r'([A-Z0-9_]+) = ([0-9]+),$',text,re.M)}
            active={row for row in rows}
            seeded=seed[namespace]
            for index,name in enumerate(seeded):
                if name in active:
                    self.assertEqual(rows[name],index)
                else:
                    self.assertNotIn(name,rows)
            added=[index for name,index in rows.items() if name not in seeded]
            if added:
                self.assertGreater(min(added),len(seeded)-1)

    def test_all_generated_action_and_binding_names_round_trip(self):
        settings_output = settings_generated()
        for filename,prefix,sentinel,codecs in (
                ('actions.generated.h','X70_ACTION_','unset',
                 (('controls_function','fn1'),('controls_quick_menu','16'))),
                ('bindings.generated.h','FUJIMOD_BINDING_','stock',
                 (('controls_dial','quick_menu_button'),))):
            text=(settings_output/filename).read_text()
            names=[name.lower() for name in re.findall(
                r'^    '+prefix+r'([A-Z0-9_]+) = [0-9]+,$',text,re.M)]
            for name in names:
                if name==sentinel:continue
                for codec,key in codecs:
                    document={key:{'action':name} if codec=='controls_dial' else name} if codec=='controls_dial' else {key:name}
                    with self.subTest(name=name,codec=codec):
                        self.assertEqual(run(self.driver,document,codec),document)

    def test_legacy_operations_round_trip_distinct_saved_names(self):
        for name in ('photometrymode','next_photometry','next_framing_guideline','raw_view'):
            value={'quick_menu_button':{'action':name}}
            self.assertEqual(run(self.driver,value,'controls_dial'),value)
        self.assertEqual(run(self.driver,{'quick_menu_button':{'action':'not_an_action'}},
                             'controls_dial'),{})

    def test_compiler_catalog_uses_saved_names_and_assignment_mask(self):
        catalog={
            'schema':1,
            'legacy_enrollments':[],
            'actions':[
                {'identifier':'control_action','saved_name':'saved_control','assign':4,'owner':'controls'},
                {'identifier':'fn_action','saved_name':'saved_fn','assign':2,'owner':'fn'},
                {'identifier':'qfn_action','saved_name':'qfn_action','assign':3,'owner':'quick'},
            ],
        }
        actions,enrollments=generate._action_catalog(catalog)
        self.assertEqual({row['saved_name'] for row in actions.values()},
                         {'saved_control','saved_fn','qfn_action'})
        self.assertEqual({row['saved_name'] for row in actions.values() if row['assign']&4},
                         {'saved_control'})
        self.assertEqual(enrollments,[])

    def test_catalog_rejects_missing_names_duplicate_names_and_invalid_masks(self):
        invalid=[
            {'schema':1,'legacy_enrollments':[],'actions':[{'identifier':'thing','assign':4,'owner':'x'}]},
            {'schema':1,'actions':[
                {'identifier':'first','saved_name':'duplicate','assign':2,'owner':'x'},
                {'identifier':'second','saved_name':'duplicate','assign':4,'owner':'y'}], 'legacy_enrollments':[]},
            {'schema':1,'actions':[{'identifier':'thing','saved_name':'thing','assign':8,'owner':'x'}], 'legacy_enrollments':[]},
            {'schema':1,'actions':[],'legacy_enrollments':[
                {'identifier':'not_upper','kind':'binding','owner':'x'}]},
            {'schema':1,'actions':[],'legacy_enrollments':[
                {'identifier':'RAW_VIEW','kind':'other','owner':'x'}]},
            {'schema':1,'actions':[],'legacy_enrollments':[
                {'identifier':'RAW_VIEW','kind':'binding','owner':'x'},
                {'identifier':'RAW_VIEW','kind':'binding','owner':'y'}]},
        ]
        for catalog in invalid:
            with self.subTest(catalog=catalog), self.assertRaises(generate.GenerationError):
                generate._action_catalog(catalog)

    def test_fn_only_assignment_does_not_enter_binding_vocabulary(self):
        stock=set(action_identities.load()['stock_names'])
        catalog,_=generate._action_catalog({
            'schema':1,
            'legacy_enrollments':[],
            'actions':[
                {'identifier':'fn_action','saved_name':'saved_fn_only','assign':2,'owner':'fn'},
                {'identifier':'control_action','saved_name':'saved_control','assign':4,'owner':'controls'},
            ],
        })
        declared={row['saved_name'] for row in catalog.values()}
        declared_bindings={row['saved_name'] for row in catalog.values() if row['assign']&4}
        bindings,active_bindings,actions,active_actions=generate.action_vocabulary(
            stock, declared, declared_bindings)
        self.assertIn('saved_fn_only',active_actions)
        self.assertIn('saved_control',active_actions)
        self.assertIn('saved_control',active_bindings)
        self.assertNotIn('saved_fn_only',active_bindings)
        self.assertEqual(bindings[0],'stock')
        self.assertEqual(actions[0],'unset')

    def test_compiler_saved_name_absent_from_seed_and_legacy_definitions_is_admitted(self):
        seed=action_identities.load()
        saved_name='compiler_only_saved_name'
        self.assertNotIn(saved_name,seed['actions'])
        self.assertEqual(generate.action_identifiers('ACTION(COMPILER_ONLY_ACTION)\n'),[])
        catalog,_=generate._action_catalog({
            'schema':1,
            'legacy_enrollments':[],
            'actions':[{'identifier':'compiler_only_action','saved_name':saved_name,
                        'assign':4,'owner':'controls'}],
        })
        stock=set(seed['stock_names'])
        names={row['saved_name'] for row in catalog.values()}
        bindings={row['saved_name'] for row in catalog.values() if row['assign']&4}
        binding_ids,binding_active,action_ids,action_active=generate.action_vocabulary(stock,names,bindings)
        self.assertIn(saved_name,action_active)
        self.assertIn(saved_name,binding_active)
        self.assertGreater(action_ids.index(saved_name),len(seed['actions'])-1)
        self.assertGreater(binding_ids.index(saved_name),len(seed['bindings'])-1)

    def test_seed_ordinals_stay_stable_and_ghosts_are_sparse(self):
        seed=action_identities.load()
        stock=set(seed['stock_names'])
        binding_ids,binding_active,action_ids,action_active=generate.action_vocabulary(
            stock, {'new_control'}, {'new_control'})
        self.assertEqual(binding_ids[:len(seed['bindings'])],seed['bindings'])
        self.assertEqual(action_ids[:len(seed['actions'])],seed['actions'])
        self.assertGreater(binding_ids.index('new_control'),len(seed['bindings'])-1)
        self.assertGreater(action_ids.index('new_control'),len(seed['actions'])-1)

        ghost='aspect_ratio'
        self.assertNotIn(ghost,action_active)
        header,source=generate._action_tables(
            action_ids,action_active,'X70_ACTION_','actions.generated.h','X70_ACTIONS_GENERATED_H',
            'x70_action_t','X70_ACTION_COUNT','x70_action_name','x70_action_from_name','unset',
            'x70_action_names')
        ghost_id=action_ids.index(ghost)
        self.assertNotRegex(header,rf'X70_ACTION_{ghost.upper()}\s*=')
        self.assertRegex(source,rf'\[{ghost_id}\]=0')
        self.assertIn(f'X70_ACTION_COUNT = {len(action_ids)}',header)

    def test_allocated_vocabulary_keeps_saved_names_without_a_provider(self):
        seed=action_identities.load()
        bindings,binding_names,actions,action_names=generate.action_vocabulary(
            seed['stock_names'],set(),set(),vocabulary='allocated')
        self.assertEqual(bindings,seed['bindings'])
        self.assertEqual(actions,seed['actions'])
        self.assertEqual(binding_names,set(bindings))
        self.assertEqual(action_names,set(actions))

    def test_native_provider_enrollments_remain_admitted_with_seeded_ordinals(self):
        seed=action_identities.load()
        stock=set(seed['stock_names'])
        _,enrollments=generate._action_catalog({
            'schema':1,'actions':[],'legacy_enrollments':[
                {'identifier':'SNAP_FOCUS','kind':'action','owner':'snap-focus'},
                {'identifier':'SNAP_FOCUS','kind':'binding','owner':'snap-focus'},
            ]})
        legacy_actions={row['identifier'] for row in enrollments if row['kind']=='action'}
        legacy_bindings={row['identifier'] for row in enrollments if row['kind']=='binding'}
        legacy_actions.update(name.lower() for name in generate.action_identifiers(
            (generate.COMPONENT.parents[1]/'snap-focus/actions.def').read_text()))
        from decomp.mods.lib.resources.stock_choices import curated_names
        legacy_bindings.update(curated_names()['mod'])
        binding_ids,binding_active,action_ids,action_active=generate.action_vocabulary(
            stock,legacy_actions,legacy_bindings)
        for name in ('snap_focus','snap_focus_distance'):
            self.assertIn(name,action_active)
            self.assertIn(name,binding_active)
            self.assertEqual(action_ids.index(name),seed['actions'].index(name))
            self.assertEqual(binding_ids.index(name),seed['bindings'].index(name))

    def test_body_curated_actions_round_trip_and_unavailable_names_fall_back(self):
        from decomp.mods.lib.resources.stock_choices import catalog,curated
        names={action['id'] for action in curated('x70-110')}
        excluded={action['id'] for action in catalog('x70-110')}-names
        self.assertTrue(names)
        self.assertTrue(excluded)
        for name in names:
            for codec,key in (('controls_function','fn1'),('controls_quick_menu','16')):
                value={key:name}
                with self.subTest(name=name,codec=codec):
                    self.assertEqual(run(self.driver,value,codec),value)
        for name in excluded:
            for codec,value in (
                    ('controls_function',{'fn1':name}),
                    ('controls_quick_menu',{'16':name}),
                    ('controls_dial',{'quick_menu_button':{'action':name}})):
                with self.subTest(name=name,codec=codec):
                    self.assertEqual(run(self.driver,value,codec),{})


if __name__=='__main__':
    unittest.main()
