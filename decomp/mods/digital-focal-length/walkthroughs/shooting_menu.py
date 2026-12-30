"""Every DIGITAL FOCAL LENGTH choice in the SHOOTING MENU, applied natively and saved."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.framing.outcomes import select_choice

from ._focal import (remember_zoom, FOCAL_LENGTH, FOCAL_LENGTHS, ROW_LABEL, applied, card_choice, choose_title,
                     saved, text_objects, wait_saved)

WIDE_LENGTHS = ('21mm', '26mm', '38mm')
# ui_input_settings.lens_conv_setting: WIDE CONVERSION LENS ON.
LENS_CONVERSION = 0x650


def row_value(camera):
    """The value drawn right of the DIGITAL FOCAL LENGTH label."""
    from tools.walkthroughs.menu_labels import _new_style
    if _new_style(camera):
        from tools.focalized_ui.drawn_text import drawn_scroll_view
        from tools.focalized_ui.row_query import app_row

        snapshot = camera.focalized_ui_menu.snapshot(camera.board)
        assert snapshot is not None, 'Focalized UI has no settled menu snapshot'
        label = bytes(snapshot.focused_label.utf8).split(b'\0', 1)[0].decode('utf-8')
        value = bytes(snapshot.focused_value.utf8).split(b'\0', 1)[0].decode('utf-8')
        assert label == ROW_LABEL, (label, snapshot.focused)
        row = app_row(camera.board, camera.symbols, snapshot.focused)
        assert row is not None, snapshot.focused
        rendered_label = bytes(row.label.utf8).split(b'\0', 1)[0].decode('utf-8')
        rendered_value = bytes(row.value.utf8).split(b'\0', 1)[0].decode('utf-8')
        assert rendered_label == label and rendered_value == value, (row, label, value)
        assert row.icon_role or row.icon_glyph or row.icon_vector, row

        view = drawn_scroll_view(camera.board, camera.symbols, {label, value})
        assert view is not None, (label, value)
        labels, values = view['boxes'].get(label), view['boxes'].get(value)
        assert labels is not None and values is not None, (view, label, value)
        assert values[0] >= labels[2], ('value overlaps the label', labels, values)
        return value

    objects = text_objects(camera)
    rows = [o for o in objects if o['text'].endswith(ROW_LABEL)]
    assert len(rows) == 1, objects
    row = rows[0]
    # The stock row icon stays beside the new name (one native text run).
    assert 0xf000 <= ord(row['text'][0]) <= 0xfaff, row
    values = [o for o in objects if o['y'] == row['y'] and o is not row]
    assert len(values) == 1, (row, values)
    assert values[0]['x'] >= row['x'] + row['width'], ('value overlaps the label', row, values)
    return values[0]['text']


def choices(camera):
    """Choice-list captions in their on-screen order."""
    objects = sorted((o for o in text_objects(camera) if o['text'].endswith('mm')), key=lambda o: o['y'])
    return [o['text'] for o in objects if o['x'] > 200]


def read_menu(camera, guide, step, title, lengths=FOCAL_LENGTHS):
    camera.select_menu_item(FOCAL_LENGTH)
    camera.press('down')
    camera.press('up')
    with guide.step(title):
        camera.capture()
        assert row_value(camera) == lengths[step]
        assert applied(camera, step)
    camera.return_to_shooting()


def choose_and_check(camera, guide, step, lengths=FOCAL_LENGTHS):
    camera.return_to_shooting()
    with guide.step(choose_title(FOCAL_LENGTH)):
        camera.select_menu_item(FOCAL_LENGTH)
    camera.open_menu_item(FOCAL_LENGTH)
    with guide.step(f'Choose {lengths[step]}'):
        select_choice(camera, step)
        assert choices(camera) == list(lengths), choices(camera)
        assert any(o['text'].endswith(ROW_LABEL) for o in text_objects(camera))
    camera.press('menu')
    camera.return_to_shooting()
    with guide.step(f'Shoot at {lengths[step]}'):
        assert applied(camera, step)
        assert saved(camera) == step


@remember_zoom
@walkthrough('Choose DIGITAL FOCAL LENGTH')
def focal_length(camera, guide):
    for step in (1, 2, 0):
        choose_and_check(camera, guide, step)
        wait_saved(camera, step)
        read_menu(camera, guide, step, f'View DIGITAL FOCAL LENGTH showing {FOCAL_LENGTHS[step]}')
    assert card_choice(camera) == '28mm'


@remember_zoom
@walkthrough('View DIGITAL FOCAL LENGTH with WIDE CONVERSION LENS')
def wide_conversion_lens(camera, guide):
    def lens(on):
        camera.return_to_shooting()
        camera.select_menu_item(FOCAL_LENGTH)
        camera.press('up')
        with guide.step('Choose WIDE CONVERSION LENS'):
            assert any(o['text'].endswith('WIDE CONVERSION LENS') for o in text_objects(camera))
        camera.press('right', navigation=True)
        with guide.step('Choose ON' if on else 'Choose OFF'):
            camera.until('down', lambda menu: menu['selected_item']['value'] == int(on), 4)
        camera.press('menu')
        camera.return_to_shooting()
        assert word_lens(camera) == int(on)
    lens(True)
    for step in (1, 2, 0):
        choose_and_check(camera, guide, step, WIDE_LENGTHS)
        read_menu(camera, guide, step, f'View DIGITAL FOCAL LENGTH showing {WIDE_LENGTHS[step]}', WIDE_LENGTHS)
    lens(False)
    read_menu(camera, guide, 0, 'View DIGITAL FOCAL LENGTH showing 28mm')


def word_lens(camera):
    return camera.word(camera.symbols['ui_input_settings'] + LENS_CONVERSION)
