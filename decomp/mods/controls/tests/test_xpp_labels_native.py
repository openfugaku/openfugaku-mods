"""Native X-T20 binding labels and position page layout."""
import hashlib
import json
import time

from PIL import Image
import pytest

from tools import firmware_registry as registry

from decomp.mods.controls.tests import xpp_binding_native as binding_native
from decomp.mods.controls.tests import test_xpp_stock_actions_native as stock_native

graph = binding_native.graph
pytestmark = pytest.mark.timeout(1800, method='thread')

FN_SETTING_ROW = 1
COMMAND_DIAL_SETTING_ROW = 4
AE_AF_LOCK_MODE_ROW = 8
AE_L_ROW = 5
FUNCTION_CHOICES = (
    ('stock', 'DEFAULT'),
    ('iso', 'ISO'),
    ('photometrymode', 'PHOTOMETRY'),
    ('film_simulation', 'FILM SIMULATION'),
    ('white_balance', 'WHITE BALANCE'),
    ('drange', 'D RANGE'),
    ('highlight', 'HIGHLIGHT TONE'),
    ('shadow', 'SHADOW TONE'),
    ('stillcolor', 'COLOR'),
    ('sharpness', 'SHARPNESS'),
    ('nr', 'NOISE REDUCTION'),
    ('pixel', 'IMAGE SIZE'),
    ('quality', 'IMAGE QUALITY'),
    ('selftimer', 'SELF-TIMER'),
    ('shutter_type', 'SHUTTER TYPE'),
    ('custom_setting', 'CUSTOM SETTING'),
)
DRIVE_POSITIONS = ('MOVIE', 'BKT1', 'BKT2', 'CH', 'CL', 'S', 'ADV. 1', 'ADV. 2', 'MULTI', 'PANO')
DIAL_POSITION_PAGES = (
    ('exposure_compensation_dial', 'EV DIAL', 20),
    ('drive_dial', 'DRIVE DIAL', 10),
    ('shutter_speed_dial', 'SHUTTER DIAL', 17),
    ('auto_mode_selector_lever', 'AUTO LEVER', 2),
    ('focus_mode_selector', 'FOCUS MODE', 3),
)


def text_at(cam, address, capacity):
    data = bytes(cam.board.read_physical(address, capacity))
    return data.split(b'\0', 1)[0].decode('ascii')


def row_resource(cam, table, row, word):
    resources = cam.word(table + 0x14)
    return cam.word(resources + 48 * row + 4 * word)


def tagged_label(cam, resource):
    assert resource >> 24 == 0xfe, hex(resource)
    index = resource & 0xffffff
    return text_at(cam, cam.symbols['xpp_menu_labels'] + index * 32, 32)


def declared_label(cam, resource):
    assert cam.word(resource) == 0x54787058  # XPP_MENU_TEXT_MAGIC
    return text_at(cam, cam.word(resource + 4), 32)


def chooser_labels(cam):
    popup, _, count, _ = graph.state(cam)
    # SET UP words 1 and 2 can both be overridden by per-choice caption
    # resources. The same entry's Q table still has the live TAG in word 2.
    quick = cam.symbols['xpp_menu_quick'] + popup - cam.symbols['xpp_menu_setup_options']
    return tuple(tagged_label(cam, row_resource(cam, quick, row, 2)) for row in range(count))


def save_settled(cam, name):
    cam.run(300_000_000)
    cam.save(cam.root / name)


def open_fn_choices(cam):
    graph.go(cam, cam.stock['setup_button_table'], FN_SETTING_ROW)
    graph.step(cam, 'RIGHT')
    graph.go(cam, graph.state(cam)[0], AE_L_ROW)
    graph.step(cam, 'RIGHT')
    table = graph.state(cam)[0]
    assert table == cam.stock['setup_func_set_table']
    return table


def capture(cam, name):
    filename = name + '.png'
    save_settled(cam, filename)
    with Image.open(cam.root / filename) as frame:
        return frame.convert('RGB')


def title_origin(frame):
    title = frame.crop((55, 10, 530, 53)).convert('L')
    box = title.point(lambda pixel: 255 if pixel >= 90 else 0).getbbox()
    assert box, 'title is blank'
    return box[:2]


def row_stripe(frame, y=64):
    blue = (0, 90, 220)
    return tuple(x for x in range(60, 160) if frame.getpixel((x, y)) == blue)


def row_ink(frame, area, background, threshold):
    return sum(abs(pixel - background) >= threshold
               for pixel in frame.crop(area).convert('L').get_flattened_data())


def test_dial_position_pages_render_native_sublist_geometry(tmp_path):
    reason = binding_native.helpers.available()
    if reason:
        pytest.skip(reason)
    card = binding_native.build_card(tmp_path)
    actions = {field: {'action': 'drive' if field == 'drive_dial' else 'iso'}
               for field, _, _ in DIAL_POSITION_PAGES}
    settings = json.dumps({'controls': {'dial': {'version': 3, **actions}}}).encode()
    cam = binding_native.boot_card(card, tmp_path, {binding_native.SETTINGS: settings}, 'dial-layout')
    cam.root = registry.ROOT / 'out/controls-labels-graphs' / str(time.time_ns())
    cam.root.mkdir(parents=True)
    print(f'Native dial layout screenshots: {cam.root}', flush=True)
    try:
        binding_native.open_buttons(cam)
        buttons = cam.stock['setup_button_table']
        reference = capture(cam, 'stock-button-dial')
        stripe = row_stripe(reference)
        assert stripe
        title = title_origin(reference)
        node = cam.stock['menu_node']
        depth_word = cam.stock['menu_rec_depth']
        depth = cam.word(depth_word)

        # The firmware pushes its native Fn assignment list one level below
        # BUTTON/DIAL SETTING. A control's page uses the same stack level.
        graph.go(cam, buttons, FN_SETTING_ROW)
        graph.step(cam, 'RIGHT')
        assert graph.state(cam)[0] == cam.stock['setup_funcbtn_set_table']
        assert cam.word(depth_word) == depth + 1
        capture(cam, 'stock-fn')
        graph.step(cam, 'DISP_B')

        graph.go(cam, buttons, COMMAND_DIAL_SETTING_ROW)
        graph.step(cam, 'RIGHT')
        native_popup = capture(cam, 'stock-command-dial-popup')
        # Stock's dimmed popup keeps a narrow left edge and back arrow in
        # the same place regardless of the parent cursor or selected choice.
        popup_edge = (278, 210, 303, 246)
        edge = native_popup.crop(popup_edge).tobytes()
        assert row_ink(native_popup, popup_edge, 25, 60) > 10
        graph.step(cam, 'DISP_B')
        graph.go(cam, buttons, AE_AF_LOCK_MODE_ROW)
        second_page = cam.word(node + 20)
        assert second_page > 0
        capture(cam, 'stock-ae-af-lock-mode')

        for label in binding_native.CONTROL_LABELS:
            if label in binding_native.POSITION_LABELS:
                continue
            listed, slot = binding_native.open_controls(cam, label)
            graph.go(cam, listed, slot)
            graph.step(cam, 'RIGHT')
            assert cam.word(depth_word) == depth + 2
            popup = capture(cam, label.lower().replace(' ', '-') + '-function')
            assert popup.crop(popup_edge).tobytes() == edge, label
            graph.step(cam, 'DISP_B')
            assert graph.state(cam)[:2] == (listed, slot)
            graph.step(cam, 'DISP_B')

        for field, label, positions in DIAL_POSITION_PAGES:
            count = binding_native.FIRST_POSITION_ROW + positions
            listed, slot = binding_native.open_controls(cam, label)
            graph.go(cam, listed, slot)
            graph.step(cam, 'RIGHT')
            page, cursor, visible, _ = graph.state(cam)
            assert (cursor, visible) == (0, count)
            assert cam.word(depth_word) == depth + 2
            assert cam.word(page + 12) == listed
            frame = capture(cam, field)
            first_visual = next(row for row in range(8) if row_stripe(frame, 64 + row * 48))
            # The native sub-list centers short catalogs within eight slots.
            assert abs(2 * first_visual + min(8, count) - 8) <= 1, field
            assert row_stripe(frame, 64 + first_visual * 48) == stripe, field
            title_x, title_y = title_origin(frame)
            assert abs(title_x - title[0]) <= 4 and title_y == title[1], field
            for row in range(min(8, count)):
                y = 60 + 48 * (first_visual + row)
                assert frame.getpixel((500, y + 24)) == reference.getpixel((500, 84 + row * 48)), (field, row)
                bg = frame.getpixel((500, y + 24))[0]
                assert row_ink(frame, (525, y + 10, 675, y + 36), bg, 40) > 35, (field, row)

            # Native option popups retain the dimmed backing list labels.
            graph.step(cam, 'RIGHT')
            assert cam.word(depth_word) == depth + 3
            popup = capture(cam, field + '-popup')
            assert popup.crop(popup_edge).tobytes() == edge, field
            y = first_visual * 48
            bg = popup.getpixel((245, 84 + y))[0]
            assert row_ink(popup, (112, 70 + y, 239, 99 + y), bg, 20) > 20, field
            graph.step(cam, 'DISP_B')
            assert graph.state(cam)[:2] == (page, 0)

            if count > 8:
                page_indicator = (600, 13, 674, 51)
                assert row_ink(frame, page_indicator, 15, 45) > 20, field
                graph.go(cam, page, 8)
                assert cam.word(node + 20) == second_page, field
                scrolled = capture(cam, field + '-scroll')
                assert row_stripe(scrolled) == stripe
                assert scrolled.crop(page_indicator).tobytes() != frame.crop(page_indicator).tobytes()
            graph.step(cam, 'DISP_B')
            assert graph.state(cam)[:2] == (listed, slot)
            graph.step(cam, 'DISP_B')
    finally:
        cam.board.close()


def test_binding_function_labels_and_position_pages(tmp_path):
    reason = binding_native.helpers.available()
    if reason:
        pytest.skip(reason)
    sd_card = stock_native.build_card(tmp_path)
    previous = b'{"controls":{"dial":{"version":3,"ae_lock_button":{"action":"quality","action_selected":true}}}}'
    cam = binding_native.boot_card(sd_card, tmp_path, {binding_native.SETTINGS: previous}, 'controls-labels')
    cam.root = registry.ROOT / 'out/controls-labels-graphs' / str(time.time_ns())
    cam.root.mkdir(parents=True)
    print(f'Native controls screenshots: {cam.root}', flush=True)
    try:
        buttons = cam.stock['setup_button_table']
        binding_native.open_buttons(cam)
        assert declared_label(cam, row_resource(cam, buttons, FN_SETTING_ROW, 2)) == 'FUNCTION (Fn) SETTING'
        assert binding_native.card_settings(cam) == previous
        assert graph.word(cam, 'fujimod_bindings', 1) == sd_card['ids']['quality']
        save_settled(cam, 'unlocked-controls.png')
        front_dial_row = binding_native.control_row('FRONT COMMAND DIAL')
        graph.go(cam, buttons, front_dial_row)
        for index, (action, _) in enumerate(FUNCTION_CHOICES):
            graph.step(cam, 'RIGHT')
            assert chooser_labels(cam) == tuple(label for _, label in FUNCTION_CHOICES)
            graph.go(cam, graph.state(cam)[0], index)
            if index == 0:
                save_settled(cam, 'function-choices-top.png')
            elif index == len(FUNCTION_CHOICES) - 1:
                save_settled(cam, 'function-choices-bottom.png')
            graph.step(cam, 'EXE_M')
            assert graph.word(cam, 'fujimod_bindings', 4) == sd_card['ids'][action]
            assert graph.state(cam)[:2] == (buttons, front_dial_row)

        page = binding_native.open_function(cam, 'DRIVE DIAL')
        assert graph.state(cam)[2] == 2
        assert chooser_labels(cam) == ('DEFAULT', 'DRIVE')
        graph.go(cam, graph.state(cam)[0], 1)
        graph.step(cam, 'EXE_M')
        assert graph.word(cam, 'fujimod_bindings', binding_native.DRIVE_CONTROL) == sd_card['ids']['drive']
        first = binding_native.FIRST_POSITION_ROW
        assert graph.state(cam)[0] == page
        assert graph.state(cam)[2] == first + len(DRIVE_POSITIONS)
        display_table = cam.symbols['fujimod_control_positions']
        positions = cam.word(display_table + 4 * binding_native.DRIVE_CONTROL)
        assert tuple(text_at(cam, cam.word(positions + 4 * index), len(label) + 1)
                     for index, label in enumerate(DRIVE_POSITIONS)) == DRIVE_POSITIONS
        graph.go(cam, page, first)
        save_settled(cam, 'drive-dial-top.png')
        graph.go(cam, page, first + len(DRIVE_POSITIONS) - 1)
        save_settled(cam, 'drive-dial-bottom.png')
        graph.step(cam, 'DISP_B')
        assert graph.state(cam)[:2] == (buttons, binding_native.control_row('DRIVE DIAL'))
        fn_choices = open_fn_choices(cam)
        assert declared_label(cam, row_resource(cam, fn_choices, 5, 2)) == 'D RANGE'
        assert tagged_label(cam, row_resource(cam, fn_choices, 6, 2)) == 'COLOR'
        assert row_resource(cam, fn_choices, 15, 2) == 0x8BA  # native SELF-TIMER resource
        graph.go(cam, fn_choices, 6)
        save_settled(cam, 'fn-setting.png')
        graph.step(cam, 'DISP_B')
        assert graph.word(cam, 'fujimod_bindings', 1) == sd_card['ids']['quality']
        graph.step(cam, 'RIGHT')
        assert graph.state(cam)[0] == fn_choices
        graph.go(cam, fn_choices, 6)
        graph.step(cam, 'EXE_M')
        graph.leave(cam)
        saved = binding_native.wait_saved(cam, {'ae_lock_button': 'stock', 'drive_dial': 'drive'})
        assert json.loads(saved)['controls']['function']['ae_af_l'] == 'stillcolor'
        stock_native.capture(cam, 'CMD2_PUSH')
        before = graph.word(cam, 'test_fn_color_value')
        cam.press('AE_L')
        stock_native.capture(cam, 'CMD2_PUSH')
        assert graph.word(cam, 'test_fn_color_value') != before
        assert graph.state(cam)[3] & 0xff == 0
        assert graph.word(cam, 'xpp_menu_status') == 0
        (cam.root / 'result.json').write_text(json.dumps(dict(
            firmware_id='xt20-211',
            input_aids=[dict(address=hex(binding_native.helpers.POLL_COUNTER), size=4, value=8,
                             purpose='standard Camera GPIO polling-counter aid')],
            applied_actions=[dict(action=action, label=label, binding=sd_card['ids'][action])
                             for action, label in FUNCTION_CHOICES],
            drive_positions=DRIVE_POSITIONS,
            settings_sha256=hashlib.sha256(saved).hexdigest(),
            screenshots=sorted(image.name for image in cam.root.glob('*.png')),
        ), indent=2) + '\n')
    finally:
        cam.board.close()


def test_q_button_uses_saved_snap_focus_and_restores_quick_menu(tmp_path):
    reason = binding_native.helpers.available()
    if reason:
        pytest.skip(reason)
    card = binding_native.build_card(tmp_path)
    previous = json.dumps({'controls': {'dial': binding_native.saved_legacy_buttons(
        ('quick_menu_button',))}}).encode('ascii')
    cam = binding_native.boot_card(card, tmp_path, {binding_native.SETTINGS: previous}, 'q-button')
    cam.root = registry.ROOT / 'out/controls-labels-graphs' / f'q-button-{time.time_ns()}'
    cam.root.mkdir(parents=True)
    print(f'Native Q BUTTON screenshots: {cam.root}', flush=True)
    try:
        assert binding_native.card_settings(cam) == previous
        assert graph.word(cam, 'fujimod_bindings') == card['binding']
        assert binding_native.press_assigned(cam, 'K_Q') == [(42, 0), (42, 1)]
        assert graph.state(cam)[3] & 0xff == 0
        binding_native.open_buttons(cam)
        buttons, row = cam.stock['setup_button_table'], binding_native.control_row('Q BUTTON')
        graph.go(cam, buttons, row)
        graph.step(cam, 'RIGHT')
        popup = graph.state(cam)[0]
        assert graph.state(cam)[1] == binding_native.provider_choice()
        assert chooser_labels(cam) == ('QUICK MENU', *(label for _, label in FUNCTION_CHOICES[1:]),
                                       'SNAP FOCUS')
        save_settled(cam, 'q-button-choices.png')
        graph.go(cam, popup, 0)
        graph.step(cam, 'DISP_B')
        assert graph.word(cam, 'fujimod_bindings') == card['binding']
        assert binding_native.card_settings(cam) == previous
        graph.step(cam, 'RIGHT')
        graph.go(cam, popup, 0)
        graph.step(cam, 'EXE_M')
        graph.leave(cam)
        saved = binding_native.wait_saved(cam, {'quick_menu_button': 'stock'})
        assert graph.word(cam, 'fujimod_bindings') == 0
        cam.press('K_Q', hold=30_000_000, after=80_000_000)
        assert cam.word(cam.stock['menu_node'] + 4) == 2  # stock Quick Menu
        assert binding_native.card_settings(cam) == saved
        save_settled(cam, 'quick-menu-restored.png')
    finally:
        cam.board.close()
