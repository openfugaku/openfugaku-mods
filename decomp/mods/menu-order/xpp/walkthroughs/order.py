"""The X-T20 release's native I.Q. menu order and its stock option tables."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.target import stock_setting_ids, stock_setting_row


STOCK_ORDER = (
    'UI_SETP_PIXEL', 'UI_SETP_QUALITY', 'UI_SETP_COMPRESS', 'UI_SETP_FILM_SIM',
    'UI_SETP_GRAIN', 'UI_SETP_DRANGE', 'UI_SETP_WB', 'UI_SETP_HIGHLIGHT', 'UI_SETP_SHADOW', 'UI_SETP_STILLCOLOR',
    'UI_SETP_SHARPNESS', 'UI_SETP_NR', 'UI_SETP_R_NOISE_DEC', 'UI_SETP_LEQ',
    'UI_SETP_COLOR_SPACE', 'UI_SETP_PIXELMAPPING', 'UI_SETP_CUSTOM_SET_CALL',
    'UI_SETP_CUSTOM_SET_SAVE',
)
# TONE CURVE takes the place of these two rows in a build that has it.
TONE_ROWS = ('UI_SETP_HIGHLIGHT', 'UI_SETP_SHADOW')
PLACEMENTS = (
    ('UI_SETP_DRANGE', 'd_range_priority_item', 'UI_SETP_WB'),
    ('UI_SETP_NR', 'clarity_item', 'UI_SETP_R_NOISE_DEC'),
    ('UI_SETP_COLOR_SPACE', 'film_effects_item', 'UI_SETP_PIXELMAPPING'),
)


@walkthrough('I.Q. menu order and native image options', role='test')
def shooting_order(camera, guide):
    firmware = camera.catalog.firmware_id
    tone_curve = 'tone_curve_item' in camera.symbols
    rows = {setting: stock_setting_row('ui_shooting_menu_node', setting, firmware=firmware)
            for setting in STOCK_ORDER if not (tone_curve and setting in TONE_ROWS)}
    placements = PLACEMENTS
    if tone_curve:
        placements += (('UI_SETP_WB', 'tone_curve_item', 'UI_SETP_STILLCOLOR'),)
    ids = stock_setting_ids(firmware)
    with guide.step('Open the I.Q. menu'):
        camera.select_menu_item(rows['UI_SETP_PIXEL'])
        keys = [row['value'] for row in camera.menu()['raw_items']]
        guide.report['shooting_rows'] = keys
        expected = [row.key for row in rows.values()]
        assert [key for key in keys if key in expected] == expected, (keys, expected)
        for before, name, after in placements:
            key = camera.mod_menu.row_key(camera.symbols[name])
            assert key in keys and keys.index(rows[before].key) < keys.index(key) < keys.index(rows[after].key), (
                before, name, after, keys)
    for setting in ('UI_SETP_PIXEL', 'UI_SETP_QUALITY', 'UI_SETP_FILM_SIM'):
        row = rows[setting]
        with guide.step(t'Open {row.path()}'):
            camera.open_menu_item(row)
            menu = camera.menu()
            assert menu['setting_id'] == ids[setting], menu
        camera.return_to_shooting()
