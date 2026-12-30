"""SET UP > USER SETTING > DATE/TIME in an X-Processor 4 Focal menu, by native keys: the editor Focal draws itself.

Every X-Processor 4 Focal body draws DATE/TIME with the same editor (focalized-ui/date_time_editor.c on the body's
clock, date_time_clock_xt3_511.c): seven fields (three date parts, hour, minute, the stock date format, AM/PM).
`walk` opens it on the camera clock and the stock date format, checks that BACK leaves the clock as it was and that
OK writes a stepped year, then sets the year back. `set_date` gives the camera clock another date. `nav` is the body's focal_nav module, already on the page that
lists DATE/TIME."""

DATE_FIELDS = 7   # date_time_editor.c FIELD_COUNT
EDITOR_TEXT = 20  # xt3_menu_screen.c XT3_EDITOR_TEXT
FIELD_FORMAT = 5  # date_time_editor.c FIELD_FORMAT
FIELD_AM_PM = 6   # date_time_editor.c FIELD_AM_PM
YEAR_MAX = 2050   # date_time_editor.c YEAR_MAX


def fields(camera, nav):
    """The editor's field texts as the page shows them (xt3_menu_screen.c xt3_editor_text)."""
    data = bytes(camera.read(nav.local_symbol(camera, 'xt3_editor_text'), DATE_FIELDS * EDITOR_TEXT))
    return [data[i * EDITOR_TEXT:(i + 1) * EDITOR_TEXT].split(b'\0')[0].decode() for i in range(DATE_FIELDS)]


def open_editor(camera, nav, depth):
    """OK on DATE/TIME: Focal's editor opens one level down (not stock's screen)."""
    nav.goto_row(camera, 'DATE/TIME')
    camera.press('menu_ok', until=lambda: nav.state(camera).editor == 1 and nav.state(camera).depth == depth + 1,
                 description='the DATE/TIME editor')
    assert camera.page_kind() == 'editor', camera.page_kind()
    return fields(camera, nav)


def close_editor(camera, nav, key, depth):
    camera.press(key, until=lambda: nav.state(camera).editor == 0 and nav.state(camera).depth == depth,
                 description=f'{key} to close the editor')


def step_field(camera, nav, field, steps):
    """RIGHT to field `field`, then UP (`steps` > 0) or DOWN, each press waiting for the text to change."""
    while nav.state(camera).editor_field != field:
        cursor = nav.state(camera).editor_field
        camera.press('right', until=lambda cursor=cursor: nav.state(camera).editor_field != cursor,
                     description=f'editor field {field}')
    for _ in range(abs(steps)):
        before = fields(camera, nav)
        camera.press('up' if steps > 0 else 'down', until=lambda before=before: fields(camera, nav) != before,
                     description='the field to step')


def set_date(camera, nav, steps):
    """Step the three date fields UP by `steps`, left to right, and write the date with OK; the editor's field texts
    when it opens again on the camera clock."""
    depth = nav.state(camera).depth
    open_editor(camera, nav, depth)
    for field, count in enumerate(steps):
        step_field(camera, nav, field, count)
    staged = fields(camera, nav)
    close_editor(camera, nav, 'menu_ok', depth)
    written = open_editor(camera, nav, depth)
    assert written[:3] == staged[:3], (written, staged)
    close_editor(camera, nav, 'back', depth)
    return written


def walk(camera, guide, nav):
    depth = nav.state(camera).depth
    shown = open_editor(camera, nav, depth)
    with guide.step('Open DATE/TIME'):
        pass
    # The editor reads the camera clock and the stock date format, whose caption is stock's own.
    assert nav.state(camera).editor_field == 0, nav.state(camera).editor_field
    years = [text for text in shown[:3] if len(text) == 4]
    assert len(years) == 1 and 2000 <= int(years[0]) <= YEAR_MAX, shown
    assert all(text.isdigit() for text in shown[:5]), shown
    assert shown[FIELD_FORMAT] and shown[FIELD_AM_PM] in ('AM', 'PM'), shown
    year, field = years[0], shown.index(years[0])
    step = 1 if int(year) < YEAR_MAX else -1
    # BACK leaves the clock as it was.
    step_field(camera, nav, field, step)
    staged = fields(camera, nav)
    with guide.step(f'Step the year to {staged[field]}'):
        pass
    close_editor(camera, nav, 'back', depth)
    with guide.step('BACK closes DATE/TIME'):
        pass
    again = open_editor(camera, nav, depth)
    assert again[field] == year and again[FIELD_FORMAT] == shown[FIELD_FORMAT], (again, shown)
    # OK writes the stepped year to the camera clock: the editor opens on it.
    step_field(camera, nav, field, step)
    close_editor(camera, nav, 'menu_ok', depth)
    written = open_editor(camera, nav, depth)
    with guide.step(f'OK sets the year {written[field]}'):
        pass
    assert written[field] == staged[field], (written, staged)
    step_field(camera, nav, field, -step)
    close_editor(camera, nav, 'menu_ok', depth)
    restored = open_editor(camera, nav, depth)
    with guide.step(f'OK sets the year back to {restored[field]}'):
        pass
    assert restored[field] == year, (restored, year)
    close_editor(camera, nav, 'back', depth)
    assert camera.focal_health().error == 0
