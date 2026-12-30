"""Commit each position row, then apply it through its actual ADC contact."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.binding_indicator import indicator
from tools.walkthroughs.menu_labels import new_style, open_row
from decomp.mods.controls.walkthroughs._menu import position_path
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
from .controls import ACTIONS,FIRMWARE
from tools.walkthroughs import saved_settings

ACTION=max(ACTIONS,key=lambda action:len(action['values']))
PROFILE=StockInputs(FIRMWARE)
COMMAND=next(row['id']for row in PROFILE.controls()['controls']
             if row['kind']=='turning'and row['id']in PROFILE.profile['binding_controls'])
CONTROLS=[row for row in PROFILE.controls()['controls']
          if row['kind']=='position'and row['id']in PROFILE.profile['binding_controls']]


def banner(camera,index,frame,description):
    """Wait for Focalized UI's change banner to show the action's value at
    `index`: it presents a bound control's change in place of the plate."""
    display,board=camera.focalized_ui_display,camera.board
    expected=(ACTION['setting'],ACTION['values'][index]['key'])
    camera.wait_until(lambda:(camera.word('Focalized_observedSettingChange'),
                              camera.word('Focalized_observedSettingChangeKey'))==expected
                      and display.presented_after(board,frame)and not display.assets_pending(board),
                      description,track_frames=False)


def positions(control,first,stop):
    identifier=control['id'];values=ACTION['values']
    files={'FUJIMOD/SETTINGS.JSN':json.dumps({'controls':{'dial':{'version':3,
        identifier:{'action':ACTION['id']},COMMAND:{'action':ACTION['id']}}}}).encode('ascii')}
    @card_files(files)
    @walkthrough('Save and use every '+identifier.replace('_',' ').upper()+f' position {first+1}–{stop}',role='test',feature='unlocked_controls')
    def apply(camera,guide):
        for notch in range(first,stop):
            row='bindings_position_'+str(notch)
            control_row = 'bindings_row_' + identifier
            if new_style(camera):
                open_row(camera, *position_path(camera, control_row, identifier, notch))
            else:
                camera.open_menu_item(control_row)
                camera.open_menu_item(row)
            before=camera.menu()['selected_item']['value']
            choices=[item['value']for item,status in zip(camera.menu()['raw_items'],camera.menu()['item_statuses'])
                     if status==0 and item['value']!=before]
            assert choices,('Position picker has no different enabled value',identifier,notch)
            index=min(choices,key=lambda value:abs(value-before))
            with guide.step('Choose '+values[index]['name']+' for position '+str(notch+1)):
                from tools.walkthroughs.navigation import select_value
                select_value(camera,index)
            camera.press('menu')
            def verify(camera,guide):
                camera.return_to_shooting()
                def saved():
                    try:
                        binding=(saved_settings.saved(camera) or {})['controls']['dial'][identifier]
                        return binding['action']==ACTION['id']and binding['positions'][notch]==values[index]['name']
                    except (KeyError,IndexError):return False
                camera.wait_until(saved,'native position value save',seconds=10)
                # Visit a different contact first so the target produces an edge.
                camera.move_position(identifier,PROFILE.catalog_position(identifier,(notch+1)%len(control['notches'])))
                applied=camera.word('fujimod_binding_actions_applied')
                revision=camera.word('indicator_revision')
                focal=new_style(camera)
                frame=camera.focalized_ui_display.frame_count(camera.board)if focal else None
                with guide.step('Move '+identifier.replace('_',' ').upper()+' to position '+str(notch+1)):
                    camera.move_position(identifier,PROFILE.catalog_position(identifier,notch))
                    if focal:
                        camera.wait_until(lambda:camera.word('fujimod_binding_actions_applied')>applied,
                            'native configured position application')
                        banner(camera,index,frame,'the position value in the change banner')
                    else:
                        # The indicator's new revision marks the applied value; the count
                        # alone can precede a stock value applied after it (X100T).
                        camera.wait_until(lambda:camera.word('fujimod_binding_actions_applied')>applied
                            and camera.word('indicator_revision')!=revision,
                            'native configured position application')
                        selected=indicator(camera,ACTION);assert selected.key==index
                    assert saved()
                direction=1 if index+1<len(values)else -1
                with guide.step('Read back '+values[index]['name']+' with the command dial'):
                    applied=camera.word('fujimod_binding_actions_applied')
                    frame=camera.focalized_ui_display.frame_count(camera.board)if focal else None
                    camera.dial(direction)
                    camera.wait_until(lambda:camera.word('fujimod_binding_actions_applied')==applied+1,
                        'native position readback step')
                    if focal:banner(camera,index+direction,frame,'the stepped value in the change banner')
                    else:assert indicator(camera,ACTION).key==index+direction
                    frame=camera.focalized_ui_display.frame_count(camera.board)if focal else None
                    camera.dial(-direction)
                    camera.wait_until(lambda:camera.word('fujimod_binding_actions_applied')==applied+2,
                        'native position readback return')
                    if focal:banner(camera,index,frame,'the returned value in the change banner')
                    else:
                        returned=indicator(camera,ACTION)
                        assert returned==selected,(returned,selected)
            # Focalized UI's position rows are computed: they have no record
            # whose commit verify_option could match (as action_model's).
            if new_style(camera):verify(camera,guide)
            else:camera.verify_option(row,index,verify)
    apply.walkthrough_factory=True
    return apply


for _control in CONTROLS:
    _count=len(_control['notches'])
    for _first in range(0,_count,4):
        _stop=min(_first+4,_count)
        globals()[f"positions_{_control['id']}_{_first+1:02}_{_stop:02}"]=positions(_control,_first,_stop)
