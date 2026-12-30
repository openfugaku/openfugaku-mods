"""Record the selected body's shared native value catalog in bounded segments."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.per_theme import in_stock_style
from tools.walkthroughs.binding_indicator import indicator
from tools.walkthroughs.target import firmware_id
from decomp.mods.lib.bindings.gen_catalog import stock_actions

from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
from tools.walkthroughs import saved_settings
PROFILE=StockInputs(firmware_id())
COMMAND=next(row['id']for row in PROFILE.controls()['controls']
             if row['kind']=='turning'and row['id']in PROFILE.profile['binding_controls'])
POSITION=next(row['id']for row in PROFILE.controls()['controls']
              if row['kind']=='position'and row['id']in PROFILE.profile['binding_controls'])
ACTION=max(stock_actions(firmware_id()),key=lambda a:len(a['values']))
BATCH_SIZE=4


def batch(first,stop):
    values=ACTION['values']
    files={'FUJIMOD/SETTINGS.JSN':json.dumps({'controls':{'dial':{'version':3,
        COMMAND:{'action':ACTION['id']},POSITION:{
        'action':ACTION['id'],'positions':[values[(first+1)%len(values)]['name']]}}}}).encode('ascii')}
    # This records stock's pages; Focalized UI computes its own.
    @in_stock_style
    @card_files(files)
    @walkthrough(f'Use native shared binding choices {first+1}–{stop}',role='test',feature='unlocked_controls')
    def choices(camera,guide):
        row='bindings_position_0'
        assert len(values)==camera.inventory.items[camera.symbols[row]]['choice_count']
        for index in range(first,stop):
            value=values[index]
            camera.open_menu_item('bindings_row_'+POSITION);camera.open_menu_item(row)
            direction='up' if index<camera.menu()['selected_item']['value'] else 'down'
            with guide.step('Choose '+value['name']):
                camera.until(direction,lambda m:m['selected_item']['value']==index,len(camera.menu()['raw_items']))
            camera.press('menu')
            def verify(camera,guide):
                camera.return_to_shooting()
                def saved():
                    try:
                        value_on_card=(saved_settings.saved(camera) or {})['controls']['dial'][POSITION]
                        return value_on_card['action']==ACTION['id'] and value_on_card['positions'][0]==value['name']
                    except KeyError:return False
                camera.wait_until(saved,'native configured value save',seconds=10)
                camera.move_position(POSITION,PROFILE.catalog_position(POSITION,1))
                with guide.step('Apply '+value['name']+' through position 1'):
                    before=camera.word('fujimod_binding_actions_applied')
                    camera.move_position(POSITION,PROFILE.catalog_position(POSITION,0))
                    camera.wait_until(lambda:camera.word('fujimod_binding_actions_applied')==before+1,
                                      'native configured value application')
                    assert saved()
                    selected=indicator(camera,ACTION)
                    assert selected.key==index
                # Native stepping reads the actual setting's current value.
                # A requested indicator alone cannot prove Apply retained it.
                direction=1 if index+1<len(values)else -1
                with guide.step('Read back '+value['name']+' with the command dial'):
                    camera.dial(direction)
                    camera.wait_until(lambda:camera.word('fujimod_binding_actions_applied')==before+2,
                                      'native configured value readback step')
                    neighbor=indicator(camera,ACTION)
                    assert neighbor.key==index+direction
                    assert neighbor.ink!=selected.ink
                    camera.dial(-direction)
                    camera.wait_until(lambda:camera.word('fujimod_binding_actions_applied')==before+3,
                                      'native configured value readback return')
                    assert indicator(camera,ACTION)==selected
            camera.verify_option(row,index,verify)
    choices.walkthrough_factory=True
    return choices


for _first in range(0,len(ACTION['values']),BATCH_SIZE):
    _stop=min(_first+BATCH_SIZE,len(ACTION['values']))
    globals()[f'values_{_first+1:04d}_{_stop:04d}']=batch(_first,_stop)
