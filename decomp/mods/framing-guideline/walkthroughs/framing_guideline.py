"""Keep every retained and added guide in the native picker."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.heroes import observe_options
from tools.walkthroughs.framing.exposure import assert_live_scene, auto_exposure
from tools.walkthroughs.framing.function import assign_function, open_function
from tools.walkthroughs.framing.outcomes import (ASPECTS, GUIDELINES, _graphics, apply_menu_choice,
                       assert_recording, body_firmware, expected_frame, guide_step, guideline_fraction, guideline_mask_fraction,
                       recording_ui, select_choice, wait_for_choice_close)
from tools.walkthroughs.menu_labels import new_style, open_value, select_reference
from tools.walkthroughs.stock_settings import value
from tools.walkthroughs.target import firmware_id, stock_menus, stock_setting_ids, stock_setting_opener

GUIDELINE_CHOICES = ('NONE', *GUIDELINES)

framing = ref(menu='shape_guideline_setup_item')
focal_guideline = ref(menu='shape_guideline_item')


def _display_custom_code():
    """The menu code of the body's DISP. CUSTOM SETTING checklist (X70 21, X100T 22)."""
    menus = stock_menus(firmware_id())
    wanted = stock_setting_ids(firmware_id())['UI_SETP_LCD_CUSTOM']
    codes = {node['code'] for node in menus.nodes.values() if node['setting'] == wanted}
    if len(codes) != 1:
        raise ValueError('No single DISP. CUSTOM SETTING checklist')
    return codes.pop()


DISPLAY_CUSTOM = _display_custom_code()
# FRAMING GUIDELINE is the checklist's first row, key 2, on the X70 (text
# 0x953) and the X100T (0x909). The checklist opens from SCREEN SET-UP on
# the X70 and from the SHOOTING MENU on the X100T.
display_framing_guideline = ref(menu=DISPLAY_CUSTOM, key=0x2,
                                via=stock_setting_opener('UI_SETP_LCD_CUSTOM'))


def prepare_live_framing(camera, guide, aspect_index=5):
    # The aspect comes from aspect-ratio where it is built; otherwise stock's.
    if 'shape_aspect_item' in camera.symbols:
        apply_menu_choice(camera, guide, 'shape_aspect_item', aspect_index,
                          ASPECTS[aspect_index].label)
    camera.return_to_shooting()
    camera.set_display_level('standard')
    enable_live_guideline(camera, guide)


def live_guideline_enabled(camera):
    # Passive observations of LCD_CUSTOM_GUIDE in stock profile zero.
    # X70: ui_profile_setting_read(0x239), case 0x8a860c, byte +0x10d.
    # X-E2: setting 0x237 -> 0x8a698c; 0x8a69a8 loads byte +0xa0
    # from 0xcb67a0 and 0x8a69ac extracts bit 4. Current-value case
    # 0x10a5a48 explicitly reads profile zero. Zero enables the guide.
    # X-E2S: setting 0x237 -> 0x8a6870 (jump table 0x8a4048) loads byte
    # +0xa0 from 0xcbd040 (stride 0x1684) and extracts bit 4; cases
    # 0x228..0x247 read the same bytes and bits as the X-E2's.
    # X100T: setting 0x228 -> ui_profile_setting_read 0x8a35b8 loads the
    # whole byte 0xc97bae + profile * 0x1710, as the X70 does.
    # X-T20: 0xbb8e24 case 0xbd1b58 stores UI_SETP_LCD_CUSTOM_GUIDE at
    # bank zero +0x16d. osd_element_shown at 0x23f988c treats zero as visible.
    # X-T2: the same dispatcher (0xbbd728, jump table 0xbbd764) sends setting
    # 718 (0x2ce) to case 0xbd7b68, which reads bank 0x119287c (stride 0x1724)
    # byte +0x168, the X-T20 case's shape.
    fields = {'x70-110': (0xc9bef0 + 0x10d, 0, 0xff),
              'x100t-111': (0xc97bae, 0, 0xff),
              'xe2-411': (0xcb67a0 + 0xa0, 4, 1),
              'xe2s-111': (0xcbd040 + 0xa0, 4, 1),
              'xt20-211': (0x114c36c + 0x16d, 0, 0xff),
              'xt2-441': (0x119287c + 0x168, 0, 0xff)}
    if camera.catalog.firmware_id not in fields:
        raise ValueError('LCD_CUSTOM_GUIDE observation is not qualified for this firmware')
    address, shift, mask = fields[camera.catalog.firmware_id]
    value = (camera.board.read_memory(address, 1, 0)[0] >> shift) & mask
    assert value in (0, 1), ('Unknown LCD_CUSTOM_GUIDE value', value)
    return value == 0


def enable_live_guideline(camera, guide):
    if live_guideline_enabled(camera):
        return
    if new_style(camera):
        # The Focalized UI FRAMING GUIDELINE choice writes the same stock
        # display checkbox as the SCREEN SET-UP row. GRID 9 enables it.
        apply_menu_choice(camera, guide, 'shape_guideline_item', 1, GUIDELINE_CHOICES[1])
        camera.return_to_shooting()
        assert live_guideline_enabled(camera)
        return
    with guide.step(t'Choose {display_framing_guideline.path()}'):
        camera.select_menu_item(display_framing_guideline)
    with guide.step('Enable FRAMING GUIDELINE'):
        # MENU/OK commits a native checklist toggle. The toggle leaves the table and the
        # cursor where they are, so the press waits for the checkbox itself.
        camera.press_and_wait('menu', lambda: live_guideline_enabled(camera),
                              'enabled LCD_CUSTOM_GUIDE checkbox')
        assert live_guideline_enabled(camera)
        assert camera.menu()['menu_id'] == DISPLAY_CUSTOM
        assert camera.menu()['selected_item']['value'] == 2
    camera.return_to_shooting()


def save_live_view(camera, filename):
    from tools.walkthroughs.display import capture_display

    display = camera.capture() if hasattr(camera, 'osd_plane') else capture_display(camera)
    assert display is not None, 'No live view on the selected display output'
    camera.output.mkdir(parents=True, exist_ok=True)
    (camera.output / filename).write_bytes(display.png())


def _guideline(camera, guide, index):
    if 'framing_guideline_rows' in camera.symbols:
        return _native_guideline(camera, guide, index)
    # A crop with both horizontal/vertical boundaries exposes alignment errors.
    prepare_live_framing(camera, guide)
    if new_style(camera):
        apply_menu_choice(camera, guide, 'shape_guideline_item', index + 1, GUIDELINES[index])

        def verify(camera, guide):
            camera.return_to_shooting()
            with guide.step(f'View {GUIDELINES[index]} in the {ASPECTS[5].label} frame'):
                assert recording_ui(camera)['mode'] == 3
            assert_recording(camera, 5, surround=0, guideline=index)

        camera.verify_option('shape_guideline_item', index + 1, verify)
        return
    if index == 0:
        apply_menu_choice(camera, guide, 'shape_guideline_setup_item', 2, GUIDELINES[1])
    for index in (index,):
        with guide.step(t'Choose {framing.path()}'):
            camera.select_menu_item(framing)
        camera.press('right', navigation=True)
        with guide.step(f'Choose {GUIDELINES[index]}'):
            select_choice(camera, index + 1)
        camera.press('menu')

        # 4:3 where aspect-ratio set it (prepare_live_framing), else stock 3:2.
        aspect = 5 if 'shape_aspect_item' in camera.symbols else 4

        def verify(camera, guide):
            camera.return_to_shooting()
            with guide.step(f'View {GUIDELINES[index]} in the {ASPECTS[aspect].label} frame'):
                assert recording_ui(camera)['mode'] == 3
            assert_recording(camera, aspect, surround=0, guideline=index)

        camera.verify_option('shape_guideline_setup_item', index + 1, verify)


def _native_guideline(camera, guide, index, aspect=5, *, prepared=False):
    """Apply the checked X-T20 popup choice and compare its REC scanout with the grid hidden.

    `prepared` says the aspect ratio and the display level are already set."""
    import numpy as np

    if not prepared:
        apply_menu_choice(camera, guide, 'shape_aspect_item', aspect, ASPECTS[aspect].label)
        camera.return_to_shooting()
        camera.set_display_level('standard')
    setting = stock_setting_opener('UI_SETP_OSD_FRAME', firmware=camera.catalog.firmware_id)
    key = (0, 3, 1, 4, 5, 6, 7, 8, 9)[index]
    expected = key if index >= 3 else 0xffffffff
    with guide.step(f'Choose {GUIDELINES[index]}'):
        camera.open_menu_item(setting)
        assert camera.select_menu_option_if_available(key), (GUIDELINES[index], key)
    camera.press('menu')
    camera.return_to_shooting()
    assert camera.word('shape_guide') == expected
    if index < 3:
        # The stock UI_SETP_OSD_FRAME setter stores the key in bank zero: X-T20 case
        # 0xbce3ac at +0x162; X-T2 case 0xbd43c0 (setting 0x112) at +0x15d.
        bank = {'xt20-211': 0x114c36c + 0x162, 'xt2-441': 0x119287c + 0x15d}
        assert camera.board.read_memory(bank[camera.catalog.firmware_id], 1, 0)[0] == key

    def set_visibility(enabled):
        if live_guideline_enabled(camera) != enabled:
            camera.select_menu_item(display_framing_guideline)
            camera.press_and_wait('menu', lambda: live_guideline_enabled(camera) == enabled,
                                  'the native FRAMING GUIDELINE checkbox')
            camera.return_to_shooting()

    def lcd():
        assert camera.mode() == camera.catalog.modes['record'] and not camera.menu_active()
        frame = camera.capture()
        return np.frombuffer(frame.pixels(), dtype=np.uint8).reshape(frame.height, frame.width, 3)

    with guide.step('Hide the shooting guideline'):
        set_visibility(False)
        hidden = lcd()
    with guide.step(f'View {GUIDELINES[index]} in the {ASPECTS[aspect].label} frame'):
        set_visibility(True)
        shown = lcd()
        assert hidden.shape == shown.shape
        height, width, _ = shown.shape
        assert height == 480 and width in (640, 720), shown.shape
        darker = (hidden.astype(np.int16) - shown).mean(axis=2) >= 12
        if index == 2 and aspect == 4 and width == 720:
            # Stock draws HD FRAMING itself here, just outside the 16:9 area: rows 36-37 and
            # 441-442 on the X-T20's 720-pixel LCD, where the shared geometry has the X70's 37 and 440.
            fraction, alignment = float(darker[[36, 37, 441, 442]].mean()), (0, 0)
        else:
            fraction, alignment = guideline_mask_fraction(
                darker, expected_frame(aspect, 100, width, camera.catalog.firmware_id), index, width)
        guide.report['native_guideline'] = dict(key=key, index=index, fraction=fraction, alignment=alignment)
        assert fraction > (.08 if index >= 4 else .55), (GUIDELINES[index], fraction, alignment)


@walkthrough('Choose GOLDEN RATIO', role='test', feature='framing_guideline')
def golden_ready(camera, guide):
    prepare_live_framing(camera, guide)
    golden = GUIDELINES.index('GOLDEN RATIO')
    if new_style(camera):
        apply_menu_choice(camera, guide, 'shape_guideline_item', golden + 1, GUIDELINES[golden])
        camera.wait_until(lambda: camera.word('shape_guide') == golden + 1,
                          'committed GOLDEN RATIO guide')
        return
    with guide.step(t'Choose {framing.path()}'):
        camera.select_menu_item(framing)
    camera.press('right', navigation=True)
    with guide.step('Choose GOLDEN RATIO'):
        select_choice(camera, golden + 1)
    camera.press('menu')
    camera.return_to_shooting()
    camera.wait_until(lambda: camera.word('shape_guide') == golden + 1,
                      'committed GOLDEN RATIO guide')


@walkthrough('Assign Framing Guideline to Fn', role='test', feature='framing_guideline')
def guideline_fn_ready(camera, guide):
    auto_exposure(camera, guide)
    enable_live_guideline(camera, guide)
    assert value(camera, 'aspect') == 1
    assign_function(camera, guide, 'shape_guideline_item')
    camera.set_display_level('standard')
    guide.report['guideline_visibility'] = dict(
        guide=camera.word('shape_guide'),
        display_mode=guide.report['display_levels'][-1]['native_mode'],
        current_page=(camera.display_level() if hasattr(camera, 'osd_plane')
                      else camera.render_probe()['current_page']),
        lcd_custom_guide_enabled=live_guideline_enabled(camera))
    save_live_view(camera, 'grid-9-ready.png')
    with guide.step('GRID 9 shooting view'):
        assert_recording(camera, 4, surround=0, guideline=0)


def guideline_observations(images, index, firmware=None):
    """Check native guide pixels where Fn's title, caption and sidebar leave the scene clear."""
    from tools.walkthroughs.framing.outcomes import _fraction, guideline_lines
    observations = []
    for pixels in images:
        viewport = pixels.shape[1]
        aspect = next(index for index, item in enumerate(ASPECTS) if item.label == '3:2')
        frame = expected_frame(aspect, 100, viewport, firmware)
        rectangles = []
        for x, y, width, height in guideline_lines(frame, index, viewport):
            # Native Fn's sidebar begins at x519; its caption spans y218..262.
            # Keep the spiral's interior visible on both sides of that caption.
            for left, top, right, bottom in ((8, 55, 510, 210), (8, 270, 510, 445)):
                clipped_x, clipped_y = max(x, left), max(y, top)
                clipped_right, clipped_bottom = min(x + width, right), min(y + height, bottom)
                if clipped_right > clipped_x and clipped_bottom > clipped_y:
                    rectangles.append((clipped_x, clipped_y, clipped_right-clipped_x, clipped_bottom-clipped_y))
        assert rectangles, (GUIDELINES[index], frame, viewport)
        # Stock grids and GOLDEN RATIO draw solid 2 px lines (alpha 127).
        # The EXR II spiral preview draws the body's vector golden-spiral
        # resource (custom_guides.c spiral()): its curve centers are alpha
        # 127 but its 1.3 px divider bars rasterize at alpha 95. Accept both
        # guide inks; the lower solid alpha keeps NONE's dark caption pixels
        # (alpha 86) out of the check.
        ink = lambda a: (a[:, :, :3].max(axis=2) < 8) & (
            (a[:, :, 3] == 95) | ((a[:, :, 3] >= 120) & (a[:, :, 3] <= 135)))
        fraction = _fraction(pixels, rectangles, ink)
        observations.append(dict(viewport=viewport, fraction=fraction))
    return observations


def assert_guideline_preview(camera, guide, index):
    observations = guideline_observations(_graphics(camera), index, body_firmware(camera))
    assert any(row['fraction'] > (.08 if index >= 4 else .55) for row in observations), (
        'Native Fn guideline preview is missing', GUIDELINES[index], observations)
    guide.report.setdefault('guideline_preview_checks', []).append(dict(
        guideline=GUIDELINES[index],
        screenshot=guide.report['steps'][-1]['screenshot'] if guide.report['steps'] else None,
        observations=observations))


def assert_column_artwork(camera, guide, selected):
    """Every visible row of the native Fn ruler shows its guide artwork.

    The ruler's rows are 49 pixels apart, centered on the selected row at
    y240, inside x532..590. A stock glyph row once vanished whenever the
    selected caption was mod text, so check rows on both sides.
    """
    rows = []
    for pixels in _column_graphics(camera):
        for offset in range(-4, 5):
            index, center = selected + offset, 240 + offset * 49
            if not 0 <= index < len(GUIDELINE_CHOICES) or not 30 <= center <= 450:
                continue
            area = pixels[center-18:center+18, 532:590]
            ink = int(((area[:, :, :3].min(axis=2) > 200) & (area[:, :, 3] > 200)).sum())
            rows.append(dict(choice=GUIDELINE_CHOICES[index], ink=ink))
    assert rows and all(row['ink'] > 100 for row in rows), ('Fn ruler artwork is missing', rows)
    guide.report.setdefault('guideline_column_checks', []).append(dict(selected=selected, rows=rows))


def _column_graphics(camera):
    return [pixels for pixels in _graphics(camera) if pixels.shape[1] == 720]


def assert_no_guideline(camera, guide):
    images = _graphics(camera)
    observations = [dict(guideline=label, pixels=guideline_observations(images, index, body_firmware(camera)))
                    for index, label in enumerate(GUIDELINES)]
    assert all(row['fraction'] < .02 for item in observations for row in item['pixels']), (
        'NONE still shows guideline pixels', observations)
    guide.report.setdefault('guideline_none_checks', []).append(dict(
        screenshot=guide.report['steps'][-1]['screenshot'] if guide.report['steps'] else None,
        observations=observations))


def _wait_for_published_guideline(camera, index):
    # The first shooting frame can still carry the retiring Focal menu.
    # Check the chosen guide in scanout after the menu relinquishes its layer.
    minimum_fraction = .08 if index >= 4 else .55

    def visible():
        for pixels in _graphics(camera):
            width = pixels.shape[1]
            fraction, _ = guideline_fraction(pixels, expected_frame(4, 100, width, body_firmware(camera)), index, width)
            if fraction > minimum_fraction:
                return True
        return False

    camera.wait_until(visible, GUIDELINES[index] + ' on the shooting display',
                      seconds=1, track_frames=False)


@walkthrough('Prepare the framing guideline menu preview', role='test', feature='framing_guideline')
def guideline_hero_ready(camera, guide):
    auto_exposure(camera, guide)
    # Both choices are made on the page the first one opens, so the display
    # level is set once in REC before the menu, not between two visits.
    camera.set_display_level('standard')
    # Without aspect-ratio the native frame is already aspect 4 (3:2).
    if 'shape_aspect_item' in camera.symbols:
        apply_menu_choice(camera, guide, 'shape_aspect_item', 4, ASPECTS[4].label)
    if 'framing_guideline_rows' in camera.symbols:
        camera.return_to_shooting()
        enable_live_guideline(camera, guide)
        with guide.step('GRID 9 shooting view'):
            assert live_guideline_enabled(camera)
        return
    apply_menu_choice(camera, guide, 'shape_guideline_item', 1, GUIDELINE_CHOICES[1])
    camera.return_to_shooting()
    if camera.menu_active():
        camera.press('back', navigation=True, capture=False)
        camera.wait_until(lambda: not camera.menu_active(),
                          'shooting view after guideline setup', track_frames=False)
    with guide_step(guide, 'GRID 9 shooting view', hold=1.5):
        assert not camera.menu_active()
        assert live_guideline_enabled(camera)
        _wait_for_published_guideline(camera, 0)
        assert_recording(camera, 4, surround=0, guideline=0)


@walkthrough('Grid and HD Framing Guidelines', start_from=guideline_hero_ready, role='hero',
             feature='framing_guideline', hero=focal_guideline)
def framing_guidelines(camera, guide):
    if 'framing_guideline_rows' in camera.symbols:
        for index in (1, 0, 2):
            _native_guideline(camera, guide, index, 4, prepared=True)
    elif new_style(camera):
        _apply_menu_options(camera, guide, (2, 1, 3, 0))
    else:
        _apply_stock_menu_options(camera, guide)


@walkthrough('Golden Ratio and Dynamic Symmetry', start_from=guideline_hero_ready, role='test',
             feature='framing_guideline')
def proportion_guidelines(camera, guide):
    if 'framing_guideline_rows' in camera.symbols:
        for index in (3, 8):
            _native_guideline(camera, guide, index, 4, prepared=True)
    elif new_style(camera):
        _apply_menu_options(camera, guide, (4, 9))
    else:
        _apply_stock_menu_options(camera, guide, (4, 9))


@walkthrough('Every Golden Spiral position', start_from=guideline_hero_ready, role='test',
             feature='framing_guideline')
def spiral_guidelines(camera, guide):
    if 'framing_guideline_rows' in camera.symbols:
        for index in (4, 5, 6, 7):
            _native_guideline(camera, guide, index, 4, prepared=True)
    elif new_style(camera):
        _apply_menu_options(camera, guide, (5, 6, 7, 8))
    else:
        _apply_stock_menu_options(camera, guide, (5, 6, 7, 8))


@walkthrough('Apply every Framing Guideline through Fn', start_from=guideline_fn_ready,
             role='test', feature='framing_guideline')
def fn_options(camera, guide):
    _apply_fn_options(camera, guide)


def _apply_fn_options(camera, guide):
    for choice in (2, 1, 3, 4, 5, 6, 7, 8, 9, 0):
        open_function(camera, 'shape_guideline_item')
        offered = [row['value'] for row, status in zip(
            camera.menu()['raw_items'], camera.menu()['item_statuses']) if status < 2]
        assert offered == list(range(len(GUIDELINE_CHOICES))), offered
        with guide.step(f'Choose {GUIDELINE_CHOICES[choice]}'):
            observe_options(camera, guide, 'framing-guideline/shape_guideline_item')
            current = camera.menu()['selected_item']['value']
            for _ in range(abs(choice - current)):
                camera.dial(1 if choice > current else -1)
            assert camera.menu()['selected_item']['value'] == choice
        assert_column_artwork(camera, guide, choice)
        if choice:
            assert_guideline_preview(camera, guide, choice - 1)
        else:
            assert_no_guideline(camera, guide)
        camera.press('menu')
        def verify(camera, guide):
            camera.return_to_shooting()
            save_live_view(camera, f'fn-committed-{choice}.png')
            with guide.step(f'{GUIDELINE_CHOICES[choice]} shooting view'):
                if choice:
                    # The stock grids keep shape_guide at -1; GOLDEN RATIO onward store their choice.
                    assert camera.word('shape_guide') == (0xffffffff if choice < 4 else choice)
                    assert_recording(camera, 4,
                                     surround=0, guideline=choice - 1)
            if not choice:
                assert_no_guideline(camera, guide)
            assert live_guideline_enabled(camera) == bool(choice)
        camera.verify_option('shape_guideline_item', choice, verify)


def _observe_menu_options(camera, guide):
    observe_options(camera, guide, 'framing-guideline/shape_guideline_item')
    offered = [row['value'] for row, status in zip(
        camera.menu()['raw_items'], camera.menu()['item_statuses']) if status < 2]
    assert offered == list(range(len(GUIDELINE_CHOICES))), offered


def _observe_stock_menu_options(camera, guide):
    # The projected stock popup is a linked copy of the row, which the menu
    # tree does not name; check every option stock offers on it instead.
    offered = [row['value'] for row, status in zip(
        camera.menu()['raw_items'], camera.menu()['item_statuses']) if status < 2]
    assert offered == list(range(len(GUIDELINE_CHOICES))), offered


def _apply_menu_options(camera, guide, choices):
    """Apply these guides through the Focalized SHAPE & ASPECT picker."""
    camera.return_to_shooting()
    for index, choice in enumerate(choices):
        label = GUIDELINE_CHOICES[choice]
        apply_menu_choice(camera, guide, 'shape_guideline_item', choice, label, hold=0.4,
                          row_step=index == 0, capture_commit=False,
                          observe=_observe_menu_options if index == 0 else None)
        camera.verify_option('shape_guideline_item', choice, _verify_choice(choice))


def _apply_stock_menu_options(camera, guide, choices=(2, 1, 3, 4, 5, 6, 7, 8, 9, 0)):
    """Apply each guide through stock's own FRAMING GUIDELINE row.

    Stock's menu costs several captures per REC round trip, so the row is
    left open while every choice is applied; a few choices also show the
    shooting view, and the rest assert the committed setting in place.
    """
    row = None
    for choice in choices:
        label = GUIDELINE_CHOICES[choice]
        reference = ref(menu='shape_guideline_item')
        # The commit leaves stock's cursor on the row: re-read the whole
        # label route only when the row is not already the focused one.
        if row is None or not camera.menu_active():
            row = select_reference(camera, reference)
        else:
            focused = camera.menu()['selected_item']
            if focused is None or focused['value'] != row['key']:
                row = select_reference(camera, reference)
        open_value(camera, reference, row=row)
        if choice in STOCK_MENU_VIEWS:
            with guide.step(f'Choose {label}', hold=0):
                _observe_stock_menu_options(camera, guide)
                select_choice(camera, choice)
        else:
            select_choice(camera, choice)
        camera.press('menu', capture=False)
        wait_for_choice_close(camera)
        camera.verify_option('shape_guideline_item', choice, _verify_stock_choice(choice))


# Choices whose shooting view the stock run illustrates. The prerequisite
# already shows GRID 9; the others assert the committed setting in place so
# the ten choices fit the walkthrough's CPU budget.
STOCK_MENU_VIEWS = (2, 4, 0)


def _verify_stock_choice(choice):
    label = GUIDELINE_CHOICES[choice]

    def committed(camera):
        # NONE turns the shared display check box off; it keeps the guide
        # value stock's OSD frame bits cannot express.
        if choice:
            assert camera.word('shape_guide') == (0xffffffff if choice < 4 else choice)
        else:
            assert not live_guideline_enabled(camera)
        assert live_guideline_enabled(camera) == bool(choice)

    def verify(camera, guide):
        if choice in STOCK_MENU_VIEWS:
            camera.return_to_shooting()
            with guide.step(f'{label} shooting view', hold=0,
                            still=choice == 4):
                committed(camera)
                if choice:
                    assert_recording(camera, 4, surround=0, guideline=choice - 1)
                else:
                    assert_recording(camera, 4, surround=0)
            if not choice:
                assert_no_guideline(camera, guide)
            return
        with guide.step(f'{label} applied', hold=0):
            committed(camera)
    return verify


def _verify_choice(choice, *, hold=0.4):
    label = GUIDELINE_CHOICES[choice]

    def verify(camera, guide):
        camera.return_to_shooting()
        with guide.step(f'{label} shooting view', hold=hold, still=choice == 4):
            if choice:
                _wait_for_published_guideline(camera, choice - 1)
                assert camera.word('shape_guide') == (0xffffffff if choice < 4 else choice)
                assert_recording(camera, 4, surround=0, guideline=choice - 1)
            else:
                assert_recording(camera, 4, surround=0)
        assert live_guideline_enabled(camera) == bool(choice)
        if not choice:
            assert_no_guideline(camera, guide)
    return verify


@walkthrough('Choose GOLDEN SPIRAL - BOTTOM LEFT', role='test', feature='framing_guideline')
def golden_spiral_ready(camera, guide):
    prepare_live_framing(camera, guide, aspect_index=4)
    spiral = GUIDELINES.index('GOLDEN SPIRAL - BOTTOM LEFT')
    if new_style(camera):
        apply_menu_choice(camera, guide, 'shape_guideline_item', spiral + 1, GUIDELINES[spiral])
    else:
        with guide.step(t'Choose {framing.path()}'):
            camera.select_menu_item(framing)
        camera.press('right', navigation=True)
        with guide.step(f'Choose {GUIDELINES[spiral]}'):
            select_choice(camera, spiral + 1)
        camera.press('menu')
    camera.return_to_shooting()


# Keep the standalone spiral view checked alongside the full Fn hero.
@walkthrough('The golden spiral guide', start_from=golden_spiral_ready, role='test',
             feature='framing_guideline')
def golden_spiral(camera, guide):
    spiral = GUIDELINES.index('GOLDEN SPIRAL - BOTTOM LEFT')
    with guide.step(GUIDELINES[spiral], hold=3, still=True):
        assert recording_ui(camera)['mode'] == 3
        _wait_for_published_guideline(camera, spiral)
    save_live_view(camera, 'golden-spiral-bottom-left-live-view.png')
    assert_recording(camera, 4, surround=0, guideline=spiral)


def _option(index):
    @walkthrough(f'Choose {GUIDELINES[index]}')
    def selected(camera, guide):
        _guideline(camera, guide, index)
    selected.walkthrough_factory = True
    return selected


for _index in range(len(GUIDELINES)):
    globals()[f'guideline_{_index+1}'] = _option(_index)
