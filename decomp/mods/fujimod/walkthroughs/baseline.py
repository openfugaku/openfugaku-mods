"""Baseline tours: one boot visits many settings, commits each choice with
MENU/OK and reads it back through the native menu. Each tour names menus and
choices, so the same source runs in the FUJIMOD and STOCK menu styles."""
from fujimod.walkthroughs import ref, walkthrough

from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.per_theme import for_stock_style


def commit(camera, guide, item, index, label):
    """Choose `index` in `item`'s list with MENU/OK, then open the list again:
    its cursor starts on the stored choice."""
    reference = ref(menu=item)
    camera.select_menu_item(reference)
    camera.open_menu_item(reference)
    select_choice(camera, index)
    camera.press('ok', navigation=True)
    camera.open_menu_item(reference)
    with guide.step(label):
        assert camera.menu()['selected_item']['value'] == index, (item, index)
    camera.press('back', navigation=True)


# One choice on each FILM EFFECTS page; a row's mod may not be built.
FILM_EFFECTS = (
    ('halation_strength_item', 2, 'HALATION > STRENGTH keeps MEDIUM'),
    ('light_leaks_level_item', 1, 'LIGHT LEAKS > LEAKS keeps SUBTLE'),
    ('borders_enabled_item', 1, 'FILM BORDERS keeps ON'),
    ('date_stamp_on_item', 1, 'DATE STAMP keeps ON'),
    ('film_grain_graininess_item', 1, 'GRAIN EFFECT keeps WEAK'),
    ('color_chrome_effect_item', 1, 'COLOR CHROME EFFECT keeps WEAK'),
)


@walkthrough('Commit one choice on every FILM EFFECTS page', role='tour')
def film_effects(camera, guide):
    committed = 0
    for item, index, label in FILM_EFFECTS:
        if item not in camera.symbols:
            continue
        commit(camera, guide, item, index, label)
        committed += 1
    assert committed, 'no FILM EFFECTS mod is built'
    camera.return_to_shooting()


for_stock_style(film_effects)
