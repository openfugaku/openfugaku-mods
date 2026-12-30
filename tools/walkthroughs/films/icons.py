"""Film icon oracles: the native record each surface reads and its drawn ink.

The record check reads the picker node's own child and record tables (the
words stock reads for the selected choice); the pixel check requires icon
ink on the selected plate of the screenshot just taken: dark ink on stock's
white plate, white artwork on GL GUI's gray plate. Expected
artwork comes from the compiled film_icon_names (by slug) and
film_custom_icons, never from a host copy of the vectors.
"""
import struct

from PIL import Image

from ..menu_frames import gl_menu_style
from .observe import memory
from .selection import picker

# Shooting/Fn pickers draw record word 5; the Q picker draws word 0.
PICKER_WORD, Q_WORD = 5, 0
# The film picker strip keeps its cursor row at a fixed LCD position.
PICKER_BOX = (530, 220, 590, 258)
# A Q tile's value is drawn from LCD (44, 72) + (180, 96) * (column, row).
Q_ORIGIN, Q_PITCH, Q_SIZE = (44, 72), (180, 96), (90, 48)
MIN_INK = 40


def icon_names(camera):
    """{slug: (picker, q)} from the compiled film_icon_names and film_custom_icons."""
    from .catalog import ICONS_SECTION
    names = {}
    for name, picker_icon, q_icon in struct.iter_unpack(
            '<16s2I', camera.inventory.unloaded_section(ICONS_SECTION)):
        names[name.split(b'\0', 1)[0].decode('ascii')] = (picker_icon, q_icon)
    return names


def expected_icons(camera, slug):
    names = icon_names(camera)
    slug = slug.replace('_', '-')
    assert slug in names, f'No linked film artwork named {slug}'
    problems = icon_faults(names, slug)
    assert not problems, (slug, problems)
    return names[slug]


def icon_faults(names, slug):
    """What is wrong with a film's own artwork in {slug: (picker, q)}: a surface
    that draws other films' icons but none for it, or another film's icon."""
    found = {}
    for index, surface in enumerate(('picker', 'q')):
        icon = names[slug][index]
        others = {other: icons[index] for other, icons in names.items() if other != slug}
        if not icon:
            if any(others.values()):
                found[surface] = 'no icon'
        elif shared := sorted(other for other, value in others.items() if value == icon):
            found[surface] = 'shares the icon of ' + ', '.join(shared)
    return found


def record_icon(camera, key, *, name='film_picker', word=PICKER_WORD):
    """The icon word stock reads for choice key in the named picker's records."""
    node = picker(camera, name)['node']
    layout = camera.catalog.menu_layout
    children, = struct.unpack('<I', memory(camera, node + layout.fields['item_array'], 4))
    records, = struct.unpack('<I', memory(camera, node + layout.fields['handlers_pointer'], 4))
    for index in range(64):
        child, = struct.unpack('<I', memory(camera, children + layout.row_size * index + layout.row_key, 4))
        if child == key:
            return struct.unpack('<I', memory(camera, records + 4 * layout.caption_words * index + 4 * word, 4))[0]
        if child == layout.sentinel:
            break
    raise AssertionError(f'Choice {key} is not in {name}')


def ink(camera, path, box):
    """Icon pixels on the selected plate inside box: dark on stock's white
    plate, white on GL GUI's gray (about 105) plate."""
    with Image.open(path) as image:
        pixels = image.convert('RGB').crop(box).getdata()
    if gl_menu_style(camera):
        return sum(1 for pixel in pixels if min(pixel) >= 200)
    return sum(1 for pixel in pixels if max(pixel) < 80)


def screenshot(camera, guide):
    """The last step's screenshot, or, while a prerequisite replays (its steps
    are not recorded), the published screen read back now."""
    steps = guide.report.get('steps') or []
    if steps and steps[-1].get('screenshot'):
        return camera.output / steps[-1]['screenshot']
    from io import BytesIO
    return BytesIO(camera.capture().png())


def assert_picker_icon(camera, guide, key, slug):
    """After a step showing the picker strip with choice key under the cursor.

    The shooting, Fn and custom-setting pickers share the artwork: the menu
    row value, picker strip, Fn list and recipe/custom rows read word 5."""
    expected = expected_icons(camera, slug)[0]
    # Only bodies with the EDIT/SAVE CUSTOM SETTING editor have its picker.
    custom = ('film_custom_picker',) if 'film_custom_picker' in camera.symbols else ()
    for name in ('film_picker', 'film_fn_picker', *custom):
        actual = record_icon(camera, key, name=name)
        assert actual == expected, f'{name} draws {actual:#x} for choice {key}, not {slug} {expected:#x}'
    drawn = ink(camera, screenshot(camera, guide), PICKER_BOX)
    assert drawn >= MIN_INK, f'No {slug} icon ink in the picker strip ({drawn} pixels)'
    guide.report.setdefault('film_icons', []).append(
        dict(surface='picker', key=key, slug=slug, resource=expected, ink=drawn))


def assert_q_icon(camera, guide, key, slug, tile):
    """After a step showing the selected Film Simulation Q tile."""
    expected = expected_icons(camera, slug)[1]
    actual = record_icon(camera, key, name='film_q_picker', word=Q_WORD)
    assert actual == expected, f'Q draws {actual:#x} for choice {key}, not {slug} {expected:#x}'
    column, row = tile % 4, tile // 4
    x, y = Q_ORIGIN[0] + Q_PITCH[0] * column, Q_ORIGIN[1] + Q_PITCH[1] * row
    drawn = ink(camera, screenshot(camera, guide), (x, y, x + Q_SIZE[0], y + Q_SIZE[1]))
    assert drawn >= MIN_INK, f'No {slug} icon ink in the Q tile ({drawn} pixels)'
    guide.report.setdefault('film_icons', []).append(
        dict(surface='q', key=key, slug=slug, resource=expected, ink=drawn))


def film_slug(film):
    """The artwork slug a compiled film declares: its own, or its card's icon."""
    from .catalog import card_document
    return card_document(film)['icon'] if film.value >= 200 else film.slug
