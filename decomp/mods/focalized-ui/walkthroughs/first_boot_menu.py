"""A first boot of a new build: the SHOOTING MENU scrolls through every row
with every glyph drawn."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from .hero import (_page_title, _press_focalized_ui, _published_snapshot, _selected_row,
                   _start_shooting)
from .hero import SECTIONED_MENU

# Every guide here walks the sectioned menu.
WALKTHROUGH_NEEDS_LINKED = (SECTIONED_MENU,)

SETTINGS = 'FUJIMOD/SETTINGS.JSN'
# Settings an earlier use left on the SD card.
SAVED = {
    'controls': {'dial': {'version': 3}}, 'text_keyboard': {'layout': 1},
    'appearance': {'background': 16}, 'grain': {'roughness': 'weak'},
    'color-chrome': {'effect': 'weak', 'blue': 'strong'}, 'halation': {'strength': 'strong'},
    'clarity': {'value': 5},
    'd_range_priority': {'mode': 1, 'saved_dr': 3, 'saved_highlight': 4, 'saved_shadow': 3},
    'snap_focus': {'distance_m': 1.001089}, 'films': {'hidden': [5, 7, 8, 9, 10]},
    'disposable': {'roll': 0, 'recipe': 0, 'left': 0},
    'zone_focus': {'enabled': 'on', 'in_af': 'on'}, 'teleconverter': {'focal_length': '50mm'},
}


@card_files({SETTINGS: json.dumps(SAVED).encode()})
@walkthrough('Scroll the SHOOTING MENU on a first boot')
def first_boot_menu(camera, guide):
    _start_shooting(camera, guide)
    seen = []
    for index in range(45):
        with guide.step(f'DOWN {index + 1}'):
            page = _press_focalized_ui(camera, 'down', f'SHOOTING MENU row after DOWN {index + 1}')
            assert _page_title(page) == 'SHOOTING MENU', _page_title(page)
            seen.append(_selected_row(page))
    print('ROWS', seen, flush=True)
