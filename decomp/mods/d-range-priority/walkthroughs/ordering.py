"""Check the native DYNAMIC RANGE and D RANGE PRIORITY rows are adjacent."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.target import stock_setting_row

PRIORITY_RECORD = 'd_range_priority_item'


@walkthrough('D RANGE PRIORITY follows DYNAMIC RANGE in the SHOOTING MENU')
def priority_after_dynamic_range(camera, guide):
    native = getattr(camera, 'mod_menu', None)
    row = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_DRANGE',
                            firmware=camera.catalog.firmware_id)
    with guide.step('Open the SHOOTING MENU at DYNAMIC RANGE'):
        camera.select_menu_item(row)
    item = camera.inventory.items[camera.symbols[PRIORITY_RECORD]]
    priority = native.row_key(item['address']) if native else item['key']
    keys = [record['value'] for record in camera.menu()['raw_items']]
    assert priority in keys, ('D RANGE PRIORITY is not on the SHOOTING MENU page', priority)
    start = keys.index(row.key)
    guide.report['priority_key'] = hex(priority)
    guide.report['rows_around_dynamic_range'] = [hex(key) for key in keys[start:start + 3]]
    assert keys.index(priority) == start + 1, (
        'D RANGE PRIORITY does not follow DYNAMIC RANGE', [hex(key) for key in keys])
