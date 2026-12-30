"""Every choice CONTROL RING SETTING adds names its own menu icon, drawn at stock's size."""
import importlib.util
import json
from pathlib import Path
import re

from decomp.tools.modicons import library_svg
from tools.gvff_from_svg import compile_svg

MODS = Path(__file__).resolve().parents[3]
# Bodies with a control ring build the shared and EXR II sources.
OTHER_GENERATIONS = {'xpp', 'xp4', 'xp5', 'tests', 'walkthroughs'}
ACTION = re.compile(r'^FM_ACTION\((\w+)(?:(?!^FM_ACTION\().)*?;$', re.M | re.S)


RING = (MODS / 'lib/bindings/core/ring.c').read_text()


def ring_choices():
    """(mod, icon name) of each choice ring.c collects: the actions declared
    for a control. Some name their places by body, in a macro."""
    for source in sorted(MODS.glob('*/*.c')):
        if OTHER_GENERATIONS.isdisjoint(source.relative_to(MODS).parts):
            text = source.read_text()
            places = '|'.join(['FM_ASSIGN_CONTROL', *re.findall(r'^#define (\w+) .*FM_ASSIGN_CONTROL', text, re.M)])
            for match in ACTION.finditer(text):
                if re.search(rf'\b({places})\b', match[0]):
                    yield source.parent, match[1]


def icon_of(mod, choice):
    path = mod / 'assets.json'
    assets = json.loads(path.read_text()) if path.exists() else {}
    names = {**assets.get('icons', {}), **assets.get('actions', {})}
    icon = names.get(choice + '.menu.icon')
    while icon and 'reuse' in icon:
        icon = names[icon['reuse']]
    return icon


def test_every_ring_choice_names_its_own_menu_icon():
    choices = list(ring_choices())
    assert len(choices) >= 11, choices
    icons = {}
    for mod, choice in choices:
        icon = icon_of(mod, choice)
        assert icon, f'{mod.name}: {choice} is listed for the control ring and names no menu icon in assets.json'
        icons[choice] = (mod.name, json.dumps(icon, sort_keys=True))
    assert len(set(icons.values())) == len(icons), icons


def load(path):
    spec = importlib.util.spec_from_file_location(path.parent.name.replace('-', '_') + '_icons', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def ring_drawings():
    """Each mod-drawn picture of the list, compiled; stock's own artwork is
    already at its list size."""
    generated = dict(load(MODS / 'lib/framing/icons.py').resources())
    generated.update((symbol, compile_svg(library_svg(name))) for symbol, name in
                     load(MODS / 'lib/fujimod-page/icons.py').ICONS.items())
    exposure = MODS / 'lib/bindings/icons/exposure_compensation.svg'
    yield 'exposure_compensation', compile_svg(exposure.read_text())
    for mod, choice in ring_choices():
        icon = icon_of(mod, choice)
        if 'svg' in icon:
            yield choice, compile_svg((mod / icon['svg']).read_text())
        elif 'library' in icon:
            yield choice, compile_svg(library_svg(icon['library']))
        elif 'resource' in icon:
            yield choice, generated[icon['resource']]
        else:
            assert 'stock' in icon, (choice, icon)


def test_ring_list_draws_every_icon_at_stock_size():
    """Stock's pictures in this list ink a 36x25 plate. The list declares that
    height once for every added choice; an icon keeps the size by filling the
    shared 40x30 canvas with its plate."""
    assert '#define RING_ARTWORK_HEIGHT 25u\n' in RING
    choice = RING[RING.index('X70_STOCK_CHOICE('):]
    assert '.artwork_height=RING_ARTWORK_HEIGHT' in choice[:choice.index(';')]
    drawings = list(ring_drawings())
    assert len(drawings) >= 11, [name for name, _ in drawings]
    for name, vector in drawings:
        assert tuple(vector.size) == (40, 30), (name, vector.size)
        x = [v for path in vector.paths for v in path.coordinates[::2]]
        y = [v for path in vector.paths for v in path.coordinates[1::2]]
        bounds = min(x), max(x), min(y), max(y)
        assert all(abs(a - b) <= 1 for a, b in zip(bounds, (0, 39, 0, 30))), (name, bounds)
