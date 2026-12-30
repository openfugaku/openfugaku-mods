"""Visit each compiled body control and every visible row of its native card."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.per_theme import in_stock_style
from ._catalog import ENROLLED as CONTROLS, fixture, excluded_controls, BODY

FILES=fixture('iso')


# These are stock's cards; Focalized UI computes its own pages.
@in_stock_style
@card_files(FILES)
@walkthrough('View each body control',role='guide',feature='unlocked_controls')
def controls(camera,guide):
    proof=dict(body_id=BODY['body_id'],enrolled=list(CONTROLS),excluded=excluded_controls(),
        absence_source=dict(document=BODY['id'],manual=BODY.get('manual')))
    (guide.output/'body-control-inventory.json').write_text(json.dumps(proof,indent=2)+'\n')
    with guide.step('Check this body’s physical control inventory'):
        assert all('bindings_row_'+identifier in camera.symbols for identifier in CONTROLS),proof
    for control in CONTROLS:
        row='bindings_row_'+control
        declaration=camera.inventory.items[camera.symbols[row]]
        if not declaration['open_page']:
            # Buttons and turning controls choose their function in the row's own list.
            with guide.step('View '+declaration['label_text']):
                camera.open_menu_item(row)
                assert camera.menu()['pointer']==camera._nodes()[declaration['address']]
            camera.press('back',navigation=True)
            continue
        with guide.step('View '+declaration['label_text']):
            camera.open_menu_item(row)
            menu=camera.menu()
            assert menu['pointer']==camera._nodes()[camera.symbols['bindings_control_page']]
            # The menu tree numbers computed rows from 1; the first is FUNCTION.
            assert menu['raw_items'][0]['value']==1,menu
        # The native renderer decides visibility. Walk every actual enabled
        # row, including all physical-position labels, without opening pickers.
        eligible=[row['index']for row,status in zip(menu['raw_items'],menu['item_statuses'])if status<2]
        for index,cursor in enumerate(eligible,1):
            with guide.step('View '+control.replace('_',' ').upper()+' row '+str(index)):
                camera.until('down',lambda current:current['cursor']==cursor,len(menu['raw_items']))
                assert camera.menu()['pointer']==menu['pointer']
                assert camera.menu()['selected_item'] is not None
        camera.press('back',navigation=True)
