"""AF RANGE and AF MISS rows on AF/MF SETTING: choices, persistence across a power cycle, and dormant FULL/HOLD.

A guide cannot force a focus miss, so extend-on-fail and the hyperfocal park are
covered by the built-C unit tests (test_pd_far.py, test_fallback.py); these
guides prove the rows, the stored state, the saved section and that the AF
hooks stay idle when both rows are off.
"""
import json

from tools.walkthroughs.card_json import card_json

from fujimod.walkthroughs import ref, walkthrough
from tools.emulator.prepare.card import CardBusy, CardChanged, CardFiles
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.target import stock_menus

RANGE = ref(menu='af_range_item')
MISS = ref(menu='af_miss_item')
FILE = {'FUJIMOD/SETTINGS.JSN': b'{}'}
BEGINS = 48  # af_fallback.begins


def row_key(camera, name):
    """A row's key on AF/MF SETTING, as the build gave its record."""
    return next(item['key'] for item in camera.inventory.items.values() if item['name'] == name)


def state(camera):
    base = camera.symbols['af_menu']
    return camera.word(base), camera.word(base + 4)


def begins(camera):
    return camera.word(camera.symbols['af_fallback'] + BEGINS)


def range_log(camera):
    log = camera.symbols['af_range_log']
    return tuple(camera.word(log + 4 * i) for i in range(4))


def loaded(camera):
    return camera.word(camera.symbols['af_range_settings'] + 32 + 5 * 4) > 0


def ready(camera):
    camera.return_to_shooting()
    assert camera.word('af_range_status') == 0
    camera.wait_until(lambda: loaded(camera), 'AF RANGE settings loaded', seconds=30)


def choose(camera, guide, item, index, name):
    ready(camera)
    camera.open_menu_item(item)
    with guide.step(name):
        select_value(camera, index)
    camera.press('menu')
    camera.return_to_shooting()


def saved(camera):
    media = CardFiles.for_board(camera.board)
    tree = media.tree()
    def paths(entries):
        for entry in entries:
            if entry['kind'] == 'directory':
                yield from paths(entry['children'])
            else:
                yield entry['path'].removeprefix('/')
    # SETTINGS.JSN is replaced through the card's power-safe temp-file
    # protocol. During replacement the target may briefly be absent; use the
    # same tree revision for the read so a concurrent change is reported as
    # CardChanged rather than mistaken for a malformed settings document.
    if 'FUJIMOD/SETTINGS.JSN' not in set(paths(tree['entries'])):
        return None
    try:
        return card_json(media.read('FUJIMOD/SETTINGS.JSN', revision=tree['revision'])).get('af_range')
    except json.JSONDecodeError:
        # A save in place can be mid-write; the next poll reads the sealed file.
        return None


def shoot(camera, guide):
    with guide.step('AF-S half-press and photograph'):
        camera.set_focus_mode('afs')
        press = camera.word('af_remeasure')
        camera.half_press_shutter()
        photo = camera.take_photo()
        assert photo['path'] and photo['bytes'] > 0
        assert camera.word('af_remeasure') > press, 'S1 policy hook did not run'
    camera.return_to_shooting()


def on_page(camera, guide):
    """Both rows follow AF/MF SETTING's stock rows."""
    keys = [row_key(camera, 'af_range_item'), row_key(camera, 'af_miss_item')]
    for item, key in ((RANGE, keys[0]), (MISS, keys[1])):
        with guide.step(t'Select {item.path()}'):
            camera.select_menu_item(item)
            menu = camera.menu()
            assert menu['pointer'] == camera.symbols['ui_af_mf_setting_node'], menu
            # The mod's two rows follow AF/MF SETTING's stock rows. The firmware
            # hides or reorders some decoded rows at run time (X70 shows
            # 0,5,2,3,6,7,8,9; X100T 0-7 of its 0-8), so check the stock part
            # against the body's decoded table rather than a fixed list.
            values = [row['value'] for row in menu['raw_items']]
            assert values[-len(keys):] == keys, menu
            node = stock_menus(camera.catalog.firmware_id).nodes.get(menu['pointer'])
            if node is not None:
                assert set(values[:-len(keys)]) <= {row['key'] for row in node['rows']}, menu
            assert menu['selected_item']['value'] == key, menu
    camera.press('menu')
    camera.return_to_shooting()


@card_files(FILE)
@walkthrough('FULL and HOLD are the defaults and leave the AF hooks idle')
def range_defaults(camera, guide):
    ready(camera)
    assert state(camera) == (0, 0)
    on_page(camera, guide)
    shoot(camera, guide)
    with guide.step('No range or fallback work with both rows off'):
        assert range_log(camera) == (0, 0, 0, 0)
        assert begins(camera) == 0, 'fallback captured a press while off'


def range_case(camera, guide, index, name):
    choose(camera, guide, RANGE, index, 'AF RANGE: ' + name)
    assert state(camera) == (index, 0)
    shoot(camera, guide)
    camera.wait_until(lambda: (saved(camera) or {}).get('range') == index, 'saved AF RANGE', seconds=30)
    with guide.step('AF RANGE saved with AF MISS untouched'):
        assert saved(camera) == {'range': index, 'miss': 0}
        assert begins(camera) == 0


@card_files(FILE)
@walkthrough('AF RANGE 0.3 M - INF')
def range_near(camera, guide):
    range_case(camera, guide, 1, '0.3 M - INF')


@card_files(FILE)
@walkthrough('AF RANGE 1 M - INF')
def range_far(camera, guide):
    range_case(camera, guide, 2, '1 M - INF')


@card_files(FILE)
@walkthrough('AF MISS HYPERFOCAL captures each press for the miss fallback')
def miss_hyperfocal(camera, guide):
    choose(camera, guide, MISS, 1, 'AF MISS: HYPERFOCAL')
    assert state(camera) == (0, 1)
    before = begins(camera)
    shoot(camera, guide)
    with guide.step('The fallback saw the press'):
        assert begins(camera) > before
    choose(camera, guide, MISS, 0, 'AF MISS: HOLD')
    assert state(camera) == (0, 0)
    before = begins(camera)
    shoot(camera, guide)
    with guide.step('HOLD is dormant again'):
        assert begins(camera) == before


@card_files(FILE)
@walkthrough('AF RANGE and AF MISS survive a power cycle', role='test')
def range_persistence(camera, guide):
    choose(camera, guide, RANGE, 2, 'AF RANGE: 1 M - INF')
    choose(camera, guide, MISS, 1, 'AF MISS: HYPERFOCAL')
    def both_saved():
        try:
            return saved(camera) == {'range': 2, 'miss': 1}
        except (CardBusy, CardChanged):
            return False  # the camera is still writing it
    camera.wait_until(both_saved, 'saved both rows', seconds=30)
    with guide.fixture('POWER off and cold boot with retained card'):
        camera.power_cycle()
    camera.wait_until(lambda: state(camera) == (2, 1), 'rows restored after boot', seconds=30)
    with guide.step('1 M - INF and HYPERFOCAL restored'):
        assert state(camera) == (2, 1)
    choose(camera, guide, RANGE, 0, 'AF RANGE: FULL')
    choose(camera, guide, MISS, 0, 'AF MISS: HOLD')
    camera.wait_until(lambda: saved(camera) == {'range': 0, 'miss': 0}, 'saved defaults', seconds=30)
    with guide.fixture('POWER off and cold boot again'):
        camera.power_cycle()
    camera.wait_until(lambda: loaded(camera), 'reload', seconds=30)
    with guide.step('FULL and HOLD retained'):
        assert state(camera) == (0, 0)
