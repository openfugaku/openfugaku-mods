"""GRAIN EFFECT across a card swap: each card keeps its own
FUJIMOD/SETTINGS.JSN, and GRAIN EFFECT shows the inserted card's values.

Stock stops the supply when the card switch opens (the native power-off
control in software-nd/tests/card_trace.py), and the X70 manual says to turn
the camera off before removing the card. Each swap therefore happens powered
off. lib/settings/tests/test_persistence.py covers the settings replacement."""
import json
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import replacement_card
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs import saved_settings

SETTINGS = 'FUJIMOD/SETTINGS.JSN'
GRAININESS = ref(menu='film_grain_graininess_item')
SIZE = ref(menu='film_grain_size_item')
# The second card's own document: grain plus a section no installed mod owns.
OTHER = {'grain': {'roughness': 'weak', 'size': 'large'}, 'unowned': {'kept': True}}
# x70_settings_file.registered: 1 waiting for a document, 2 loaded.
REGISTERED = 108


def _saved(camera):
    document = saved_settings.saved(camera)
    return document if isinstance(document, dict) else None


def _loaded(camera):
    return camera.word(camera.symbols['film_grain_settings'] + REGISTERED) == 2


def _swap(camera, guide, files, label):
    """Turn POWER off, insert another FujiMod SD card and turn it on again."""
    camera.return_to_shooting()
    medium = replacement_card(camera, files)
    with guide.fixture(f'Turn POWER off, insert {label} and turn it on again'):
        camera.power_cycle(card_medium=medium, card_present=True)
    camera.wait_until(lambda: _loaded(camera), f'{label} settings loaded', seconds=10)
    camera.return_to_shooting()


def _view(camera, guide, item, index, label):
    with guide.step(t'View {item.path()}: {label}'):
        camera.select_menu_item(item)
    row = camera.menu()['selected_item']['value']
    camera.open_menu_item(item)
    with guide.step(f'{label} is current'):
        assert camera.menu()['selected_item']['value'] == index
    camera.press('back')
    assert camera.menu()['selected_item']['value'] == row, ('BACK left the row that opened the popup', camera.menu())


@walkthrough('Save a GRAIN EFFECT strength on the first card', role='test')
def strength_on_first_card(camera, guide):
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 2, 'STRONG')

    def strong(camera, guide):
        with guide.step('View STRENGTH STRONG saved to the first card'):
            camera.wait_until(lambda: (_saved(camera) or {}).get('grain', {}).get('roughness') == 'strong',
                              'STRENGTH STRONG saved', seconds=10)
            assert camera.word('film_grain_graininess') == 2
    camera.verify_option('film_grain_graininess_item', 2, strong)


@walkthrough('Keep each card\'s grain settings across a card swap', role='test',
             start_from=strength_on_first_card)
def swap(camera, guide):
    other = json.dumps(OTHER).encode('ascii')
    _swap(camera, guide, {SETTINGS: other}, 'a card with its own settings')
    assert (camera.word('film_grain_graininess'), camera.word('film_grain_size')) == (1, 1)
    _view(camera, guide, GRAININESS, 1, 'WEAK')
    _view(camera, guide, SIZE, 1, 'LARGE')
    camera.return_to_shooting()
    # Other mods may add their own sections to the card; grain and the unowned one stay as they were.
    saved = _saved(camera)
    assert {key: saved.get(key) for key in OTHER} == OTHER, ('The first card\'s settings reached the second card', saved)

    apply_menu_choice(camera, guide, 'film_grain_size_item', 0, 'SMALL')

    def small(camera, guide):
        with guide.step('View SIZE SMALL saved with the second card\'s STRENGTH'):
            camera.wait_until(lambda: (_saved(camera) or {}).get('grain') == {'roughness': 'weak'},
                              'SIZE SMALL saved', seconds=10)
            assert camera.word('film_grain_graininess') == 1
    camera.verify_option('film_grain_size_item', 0, small)

    _swap(camera, guide, {}, 'a card without SETTINGS.JSN')
    assert (camera.word('film_grain_graininess'), camera.word('film_grain_size')) == (0, 0)
    _view(camera, guide, GRAININESS, 0, 'OFF')
    camera.return_to_shooting()
    assert 'grain' not in (_saved(camera) or {}), 'A card without settings received another card\'s values'
