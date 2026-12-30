"""Half-pressing the shutter inside each mod menu opener or choice returns to shooting.

ITEMS names every mod menu item that opens a card page or lists choices in the
x70-110 menu manifest and has a menu surface. Items that exist only as Q or Fn
assignments, qfn_stock_* rows and recipe file rows after the first are left out.
Discovery imports walkthroughs without a build, so the list is written here;
release validation checks each name against the X70 menu labels. Stock menu
kinds that handle keys themselves must not own a mod card page: see the stock
menu root ids section of DESIGN.md.

Each item is reached the way its owner reaches it: children open their parent
page first, and card-backed items get the card they need before opening.
"""
import json

from fujimod.walkthroughs import walkthrough
from emulator.viewer.shutter import TICKS_PER_SECOND
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.rows import ratio_page
from decomp.mods.controls.walkthroughs.controls import CARD as BINDINGS_CARD
from decomp.mods.controls.walkthroughs.picker import choose_row
from tools.walkthroughs.per_theme import in_stock_style
from tools.walkthroughs.target import compiled_menu_items
from tools.walkthroughs.applicability import needs
from tools.walkthroughs.menu_style import ITEM as MENU_STYLE_ITEM
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
from decomp.mods.recipes.walkthroughs._fixtures import LIBRARY_CARD
from decomp.mods.recipes.walkthroughs._helpers import (choose_item, on_page, open_library_list,
                                                       open_list_row, open_root, tree_shown,
                                                       wait_card)


SETTINGS = 'FUJIMOD/SETTINGS.JSN'
# A menu or scene left after the release (reported on the camera as SOUND SET-UP
# after a half-press on a recipe page) fails the second check.
SETTLE_SECONDS = 1.0
# The aspect-ratio editor lists the stock presets (11) and custom ratios in
# descending width/height. Row N is catalog position N, and only custom rows open
# a page. Each entry places a custom ratio at its position between presets.
PRESET_COUNT = 11
CUSTOM_BY_POSITION = ((3, 1), (11, 4), (5, 2), (19, 8), (21, 10), (29, 16), (8, 5), (7, 5),
                      (13, 10), (6, 5), (11, 10), (9, 10), (4, 5), (7, 10), (3, 5), (1, 2))
# _aspect_files puts a custom ratio at each of these places in turn.
RATIO_ROWS = {ratio_page(place): place for place in range(16)}
RECIPE_ROWS = ('recipes_list_row_0', 'recipes_setting_copy')
BINDING_CHILDREN = (('bindings_action_row',)
                    + tuple(f'bindings_position_{index}' for index in range(19)))


ITEMS = (
    'shape_aspect_item',
    'aspect_ratio_editor__rows__row0_page_item',
    'aspect_ratio_editor__rows__row1_page_item',
    'aspect_ratio_editor__rows__row2_page_item',
    'aspect_ratio_editor__rows__row3_page_item',
    'aspect_ratio_editor__rows__row4_page_item',
    'aspect_ratio_editor__rows__row5_page_item',
    'aspect_ratio_editor__rows__row6_page_item',
    'aspect_ratio_editor__rows__row7_page_item',
    'aspect_ratio_editor__rows__row8_page_item',
    'aspect_ratio_editor__rows__row9_page_item',
    'aspect_ratio_editor__rows__row10_page_item',
    'aspect_ratio_editor__rows__row11_page_item',
    'aspect_ratio_editor__rows__row12_page_item',
    'aspect_ratio_editor__rows__row13_page_item',
    'aspect_ratio_editor__rows__row14_page_item',
    'aspect_ratio_editor__rows__row15_page_item',
    'bug_report_shortcut',
    'bindings_action_row',
    'bindings_position_0', 'bindings_position_1', 'bindings_position_2', 'bindings_position_3',
    'bindings_position_4', 'bindings_position_5', 'bindings_position_6', 'bindings_position_7',
    'bindings_position_8', 'bindings_position_9', 'bindings_position_10', 'bindings_position_11',
    'bindings_position_12', 'bindings_position_13', 'bindings_position_14', 'bindings_position_15',
    'bindings_position_16', 'bindings_position_17', 'bindings_position_18',
    'bindings_row_af_ae_lock_button', 'bindings_row_aperture_ring',
    'bindings_row_auto_mode_selector_lever', 'bindings_row_command_control',
    'bindings_row_command_control_press', 'bindings_row_control_ring', 'bindings_row_drive_button',
    'bindings_row_exposure_compensation_dial', 'bindings_row_focus_mode_selector',
    'bindings_row_quick_menu_button', 'bindings_row_shutter_speed_dial',
    'date_folders_item',
    'shape_jpeg_item',
    'shape_desqueeze_item',
    'f_log_recording_item',
    'build_overlay_item',
    'screen_overlay_rendering_item',
    'usb_debug_item',
    'menu_style_item',
    'recipes_list_row_0', 'recipes_setting_copy',
    'sd_volume_name_item',
    'fujimod_page_item',
    'shape_item',
    'snap_focus_distance_item',
    'shape_surround_item',
)


def _aspect_files(row):
    # Presets fill positions 0-10. Row N needs a custom ratio at its own position;
    # rows 11 and up also need every custom position between 11 and N.
    first = row if row < PRESET_COUNT else PRESET_COUNT
    customs = [{'width': width, 'height': height} for width, height in CUSTOM_BY_POSITION[first:row + 1]]
    return {SETTINGS: json.dumps({'screen': {'custom_aspect_ratios': customs}}).encode('ascii')}


def _recipe_list(camera, guide):
    wait_card(camera, count=10)
    open_root(camera, guide)
    open_library_list(camera, guide)


def _recipe_page(camera, guide):
    _recipe_list(camera, guide)
    open_list_row(camera, 0)


def _open_recipe_row(camera, name):
    """OK on the focused custom setting row `name`. The tree's row is
    computed: a list row is its setting's page, and COPY lists its
    destinations over the page."""
    if not tree_shown(camera):
        camera.open_menu_item(name)
        return
    copy = name == 'recipes_setting_copy'
    camera.press('menu')
    camera.wait_until(lambda: on_page(camera, 'recipes_setting_page') != copy,
                      f'{name} open', seconds=10)


def _mod_action(control=None):
    # Position controls expose FUNCTION and a value for every physical notch.
    def setup(camera, guide):
        identifier = control
        if identifier is None:
            stock = StockInputs(camera.inventory.manifest['target'])
            selected = max((row for row in stock.controls()['controls']
                            if row['kind'] == 'position' and row['id'] in stock.profile['binding_controls']),
                           key=lambda row: len(row['notches']))
            identifier = 'bindings_row_' + selected['id']
        # Bind the first action this build links: its first mod action, or
        # the first native one where it links none (the X-E2S release).
        choices=camera.inventory.binding_choices[camera.symbols['bindings_action_row']]
        if choices['mod_owners']:
            owner,index=choices['mod_owners'][0],1+len(choices['native_owners'])
        else:
            owner,index=choices['native_owners'][0],1
        item=camera.inventory.items.get(owner)
        label=item['label_text'] if item else 'the first action'
        camera.open_menu_item(identifier)
        camera.open_menu_item('bindings_action_row')
        choose_row(camera,guide,'bindings_action_row',index,f'Choose {label}')
    return setup


def _setup(name):
    if name in BINDING_CHILDREN:
        return _mod_action()
    if name == 'recipes_list_row_0':
        return _recipe_list
    if name == 'recipes_setting_copy':
        return _recipe_page
    return None


def _files(name):
    if name in RATIO_ROWS:
        return _aspect_files(RATIO_ROWS[name])
    if name in BINDING_CHILDREN:
        return BINDINGS_CARD
    if name in RECIPE_ROWS:
        return LIBRARY_CARD
    return None


def _half_press(name, setup, files):
    @walkthrough(f'Half-press the shutter in {name}', role='test')
    def half_press(camera, guide):
        if setup is not None:
            setup(camera, guide)
        with guide.step(f'Choose {name}'):
            if name in RECIPE_ROWS:
                choose_item(camera, name)
            else:
                camera.select_menu_item(name)
        if name in RECIPE_ROWS:
            _open_recipe_row(camera, name)
        else:
            camera.open_menu_item(name)
        # A computed page of the tree is none of stock's menus: it has no id.
        menu_id = camera.menu().get('menu_id') or 0
        with guide.step('Half-press the shutter'):
            camera.half_press_shutter()
            # Stock closes its menu scene (0x8b) onto the shooting page up to
            # ~0.3 s after the release. half_press_shutter() settles on the
            # located screen, which reports REC before that scene switch, so
            # give the switch its window; the settled check below still holds
            # the shooting page.
            camera.wait_until(camera.shooting_display, 'shooting page after the half-press', seconds=1)
        record = camera.catalog.modes['record']
        for when in ('right after', f'{SETTLE_SECONDS:g} s after'):
            if when != 'right after':
                until = camera.board.virtual_ticks + int(SETTLE_SECONDS*TICKS_PER_SECOND)
                camera.wait_until(lambda: camera.board.virtual_ticks >= until, 'settle after the half-press',
                                  seconds=SETTLE_SECONDS + 1, until_tick=until)
            mode = camera.session.sample(False)['ui']['mode']
            opened = camera.menu()['menu_id'] if camera.menu_is_open() else None
            assert opened is None, (
                f'{name} (menu id {menu_id:#x}): menu {opened:#x} open {when} a shutter half-press')
            assert mode == record, (
                f'{name} (menu id {menu_id:#x}) in UI mode {mode} {when} a shutter half-press; expected REC {record}')
            assert camera.shooting_display(), (
                f'{name} (menu id {menu_id:#x}): scene {camera.render_probe()["current_page"]:#x} displayed {when} a shutter half-press')
    half_press.walkthrough_factory = True
    guide = card_files(files)(half_press) if files is not None else half_press
    # The CONTROLS setup picks its action in stock's pages; Focalized UI computes its
    # own, and lists the FUJIMOD page's rows on SHOOTING MENU.
    return in_stock_style(guide) if name in (*BINDING_CHILDREN, 'fujimod_page_item') else guide


_compiled=compiled_menu_items()
_fujimod_children = {'hud_layout_item', 'hide_films_item', 'disposable_item',
                     'pixel_map_item', 'recipe_exif_item', 'zone_focus_item'}
_items=ITEMS if _compiled is None else tuple(dict.fromkeys((
    *(name for name in ITEMS if name in _compiled and
      (name != 'fujimod_page_item' or _compiled.intersection(_fujimod_children))),
    *sorted(name for name in _compiled if name.startswith('bindings_row_')))))
for _name in _items:
    case = _half_press(_name, _setup(_name), _files(_name))
    # MENU STYLE's row hides itself when STOCK is the only offered style (no
    # Focalized UI and no menu-theme), so its half-press case has no row to open.
    if _name == 'menu_style_item':
        case = needs(MENU_STYLE_ITEM, 'FUJIMOD')(case)
    globals()['half_press_' + _name] = case
del case
