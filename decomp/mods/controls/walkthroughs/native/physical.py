"""Each compiled physical button and both encoder directions reach its binding."""

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.binding_indicator import indicator_after_action,published_value
from ._catalog import CONTROLS as ENROLLED, FIRMWARE, RINGS, fixture
from .controls import ACTIONS, choose, picker_readback
from .controls import saved_control_action

CONTROLS=[control for control in ENROLLED if control['kind']in ('button','turning')]
ISO_INDEX=next(index for index,action in enumerate(ACTIONS,1)if action['id']=='iso')
ISO=ACTIONS[ISO_INDEX-1]
INITIAL=ACTIONS[ISO_INDEX-2]['id']
FILES=fixture(INITIAL)


def physical(control):
    identifier=control['id']
    index=next(index for index,action in enumerate(ACTIONS,1)
        if action['id']=='exposure_compensation') if identifier in RINGS else ISO_INDEX
    action=ACTIONS[index-1]
    files=fixture('iso') if identifier in RINGS else FILES
    hero = ref(menu='bindings_row_' + identifier) if FIRMWARE in ('xe2-411', 'xe2s-111') else ()

    @card_files(files)
    @walkthrough('Use '+identifier.replace('_',' ').upper(), role='hero' if hero else 'test',
                 feature='unlocked_controls', hero=hero)
    def apply(camera,guide):
        camera.return_to_shooting();camera.open_menu_item('bindings_row_'+identifier)
        choose(camera,guide,'bindings_row_'+identifier,index,'Choose '+action['label'])
        def verify(camera,guide):
            camera.return_to_shooting()
            def saved():
                return saved_control_action(camera,identifier,action['id'])
            camera.wait_until(saved,'native control binding save',seconds=10)
            if control['kind']=='button':
                # The walkthrough catalog names the DRIVE contact binding 'drive'.
                picker_readback(camera,guide,action,'drive' if identifier=='drive_button' else
                    control['control_id']+'.press' if control.get('action')=='press' else identifier)
                return
            before=camera.word('fujimod_binding_actions_applied');values=[]
            for turn,direction in enumerate((1,-1)):
                with guide.step('Turn '+identifier.replace('_',' ').upper()+' '+str(direction)):
                    shown=published_value(camera)
                    def perform_input():
                        camera.turn_control(control.get('control_id',identifier),direction)
                    def wait_for_action(shown=shown):
                        # Like the X70 ring guide: the indicator publishes after the action count.
                        # A new publication marks the applied value; the X100T applies the
                        # stock value after the count, so the count alone can precede it.
                        camera.wait_until(lambda:camera.word('fujimod_binding_actions_applied')==before+turn+1
                            and published_value(camera)!=shown,'native physical control binding')
                    values.append(indicator_after_action(camera,action,perform_input,wait_for_action,
                        observe_display=identifier=='ae_lock_button'))
            assert values[0].key!=values[1].key,values
            assert values[0].ink!=values[1].ink,values
            if action['ordering']=='DIRECTIONAL':assert values[1].key<values[0].key,values
        camera.verify_option('bindings_row_'+identifier,index,verify)
    apply.walkthrough_factory=True
    return apply


for _control in CONTROLS:
    globals()['use_'+_control['id']]=physical(_control)
