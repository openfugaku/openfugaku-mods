"""Hero guides use native contact metadata, separate from input badges."""
from importlib import import_module
from contextlib import nullcontext
from unittest.mock import patch
from types import SimpleNamespace
from fujimod.presentation import control

heroes=import_module('decomp.mods.controls.walkthroughs.heroes_unlocked')
controls=import_module('decomp.mods.controls.walkthroughs.controls')
action_model=import_module('decomp.mods.controls.walkthroughs.action_model')
system_menu=import_module('decomp.mods.controls.walkthroughs.system_menu')


def test_aperture_preview_uses_catalog_poses_with_distinct_aspect_values():
    positions=[dict(id=key,label=key) for key in
        ('A','2.8','F3.2','F3.6','4','F4.5','F5','5.6','F6.4','F7.1',
         '8','F9','F10','11','F13','F14','16')]
    camera=SimpleNamespace(control_positions=lambda identifier:positions,
        control_position=lambda identifier:'2.8', return_to_shooting=lambda:None)
    guide=SimpleNamespace()
    assert heroes._positions(camera,'aperture_ring') is positions
    values={aspect.code for aspect in heroes.ASPECTS[:4]}
    with patch.object(heroes,'_choose'), patch.object(heroes,'_ready'), \
         patch.object(heroes,'_position_steps',return_value=values) as steps:
        heroes.aperture_ring(camera,guide)
    assert steps.call_args.args[2]=='aperture_ring'
    assert [item['id'] for item in steps.call_args.args[3]]==['F3.6','F4.5','5.6','2.8']
    assert steps.call_args.kwargs==dict(aspect=True)


def test_physical_input_presentations_are_declared_recording_badges():
    for identifier in ('focus_mode_selector','shutter_speed_dial','aperture_ring',
                       'af_ae_lock_button','command_control','command_control.increase',
                       'command_control.decrease','quick_menu_button','drive_button'):
        assert control(identifier)['label'],identifier


def test_ring_action_keys_follow_the_compiled_appended_block():
    from decomp.mods.controls.walkthroughs.picker import ring_action_names
    for prefix in ([0, 2, 3, 4, 7, 8], [0, 1, 3, 5, 9, 15]):
        compiled_names=['second_control','first_control','snap_focus']
        names=[*compiled_names, 'snap_focus_distance']
        appended=[20+3*index for index in range(len(names))]
        camera=SimpleNamespace(symbols={'bindings_ring_native':100,'bindings_action_row':200},
            inventory=SimpleNamespace(native_settings={100:{'keys':prefix+[18]+appended}},
                binding_choices={200:{'mod_actions':[
                    {'kind':'declared','name':compiled_names[0],'action_id':0x3001},
                    {'kind':'declared','name':compiled_names[1],'action_id':0x3002},
                    {'kind':'legacy','name':'snap_focus','binding_id':34}]}}))
        assert ring_action_names(camera)==names
        for name,key in zip(names,appended):
            assert controls._ring_key(camera,name)==key


def test_ring_result_waits_for_the_binding_to_return_after_its_value_changes():
    state={'changed':False,'applied':8}
    def turn(identifier, steps, result, **kwargs):
        assert identifier=='control_ring' and steps==-3
        assert not result()
        state['changed']=True
        assert not result()
        state['applied']+=1
        assert result()
    camera=SimpleNamespace(word=lambda name:state['applied'], turn_control=turn,
                           _input=nullcontext)
    guide=SimpleNamespace(action=lambda **kwargs:nullcontext())
    controls._ring(camera,guide,lambda:state['changed'])


def test_q_picker_passes_guide_to_choice_verification():
    camera=SimpleNamespace()
    guide=SimpleNamespace()
    expected_row='quick_menu_button'
    expected_option=17
    calls=[]
    def verify_choice(camera_arg, guide_arg, row, option, verify):
        calls.append((camera_arg, guide_arg, row, option, verify))

    with patch.object(action_model,'surround_preview'), \
         patch.object(action_model,'_choose'), \
         patch.object(action_model,'_option',return_value=expected_option), \
         patch.object(action_model,'function_row',return_value=expected_row), \
         patch.object(action_model,'_verify_choice',side_effect=verify_choice):
        action_model.open_picker(camera,guide)

    assert len(calls)==1
    assert calls[0][:4]==(camera,guide,expected_row,expected_option)
    assert callable(calls[0][4])


def test_scene_choice_navigation_uses_sparse_stock_keys_as_row_positions():
    keys=[0,1,19,3,6,7,8,13,14,12,11,15,17,16,18]
    state={'index':2}
    visited=[]

    def menu():
        return {'selected_item':{'value':keys[state['index']]}}

    def until(direction,predicate,limit):
        assert limit==len(keys)
        step=-1 if direction=='up' else 1
        for _ in range(limit):
            if predicate(menu()):
                return
            state['index']=(state['index']+step)%len(keys)
        assert predicate(menu())

    camera=SimpleNamespace(menu=menu,until=until)
    for index,key in enumerate(keys):
        system_menu.select_choice(camera,keys,index)
        visited.append(camera.menu()['selected_item']['value'])

    assert visited==keys


def test_scene_position_batches_cover_every_sparse_stock_choice_once():
    keys=[0,1,19,3,6,7,8,13,14,12,11,15,17,16,18]
    parts=system_menu.scene_choice_partitions(keys)
    assert len(parts)==15
    assert [len(part) for part in parts]==[1]*15
    assert sorted(index for part in parts for index in part)==list(range(len(keys)))
    for part,indices in enumerate(parts):
        assert all(index%15==part for index in indices)
        assert [keys[index] for index in indices]==keys[part::15]


def test_x30_guides_use_its_binding_inventory_and_explain_missing_x70_controls():
    from pathlib import Path
    from fujimod.walkthroughs import discover
    from tools.walkthroughs.target import selected
    directory=Path(__file__).resolve().parents[1]/'walkthroughs/native'
    with selected('x30-103'):
        guides=discover(directory)
    names={guide.name for guide in guides}
    assert {'use_command_dial','use_command_dial_press','use_control_ring',
            'positions_exposure_compensation_dial_01_04','positions_exposure_compensation_dial_05_08',
            'positions_exposure_compensation_dial_09_12','positions_exposure_compensation_dial_13_16',
            'positions_exposure_compensation_dial_17_19'}<=names
    assert not {'use_command_control','use_command_control_press',
                'positions_shutter_speed_dial','positions_aperture_ring'}&names
    page=next(guide for guide in guides if guide.source.stem=='pages')
    catalog=import_module(page.function.__module__.rsplit('.',1)[0]+'._catalog')
    absent={row['control']:row for row in catalog.excluded_controls()}
    for identifier in ('shutter_speed_dial','aperture_ring','auto_mode_selector_lever','command_control_press'):
        assert absent[identifier]['reason']=='Canonical physical control is absent from this body inventory'
        assert absent[identifier]['source_body']=='x30'
    assert catalog.TABLE['command_dial_press']['control_id']=='command_dial'


def test_computed_choice_keeps_input_evidence_armed_until_success_is_published():
    menu_module = import_module('decomp.mods.controls.walkthroughs._menu')
    state = SimpleNamespace(picker=True, applied_count=5, applied_node=0, applied_key=0)
    opening = SimpleNamespace(applied_count=5, picker_node=123, picker_key=40)
    calls = []

    def press_and_wait(key, accepted, description, *, seconds):
        assert seconds == 15
        calls.append(key)
        # Dismissing/rebuilding the picker can precede the accepted-action
        # publication. Closing alone must not retire this physical input.
        state.picker = False
        assert not accepted()
        state.applied_count, state.applied_node, state.applied_key = 6, 123, 39
        assert not accepted()
        state.applied_key = 40
        assert accepted()

    def wait(camera, predicate, description):
        assert predicate(state)
        return state

    camera = SimpleNamespace(press_and_wait=press_and_wait, board=object(),
        focalized_ui_menu=SimpleNamespace(describe=lambda board: SimpleNamespace(popup=False),
                                         laid_out=lambda board: True),
        wait_until=lambda predicate, *args, **kwargs: predicate())
    with patch.object(menu_module, 'seen', return_value=state), patch.object(menu_module, 'wait', side_effect=wait):
        assert menu_module.apply_option(camera, opening) is state
    assert calls == ['ok']
