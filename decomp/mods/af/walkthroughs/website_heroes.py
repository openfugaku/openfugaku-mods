"""AF RANGE and AF MISS: every menu value, applied and persisted."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.outcomes import commit_menu_choice
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.text_entry import shown_texts
from tools.emulator.prepare.card import CardBusy, CardChanged

from .range import FILE, MISS, RANGE, ready, saved, state

RANGE_LABELS = ('FULL', '0.3 M - INF', '1 M - INF')
MISS_LABELS = ('HOLD', 'HYPERFOCAL')


def _apply(camera, guide, item, item_name, index, label, expected):
    camera.open_menu_item(item)
    with guide.step(label, still=index == 1):
        select_value(camera, index)
        assert camera.menu()['selected_item']['value'] == index
    commit_menu_choice(camera, capture=False)

    def verify(camera, guide):
        camera.wait_until(lambda: state(camera) == expected,
                          f'{label} applied', seconds=10)
        def persisted():
            try:
                values = saved(camera) or {}
            except (CardBusy, CardChanged):
                return False
            return (values.get('range', 0), values.get('miss', 0)) == expected
        camera.wait_until(persisted,
                          f'{label} saved', seconds=30)
        with guide.step(f'{label} applied'):
            assert state(camera) == expected
            option_label = label.split(': ', 1)[-1]
            assert option_label in shown_texts(camera), shown_texts(camera)

    camera.verify_option(item_name, index, verify)


@card_files(FILE)
@walkthrough('Choose every AF RANGE value', role='hero', hero=RANGE)
def range_hero(camera, guide):
    ready(camera)
    for index in (1, 2, 0):
        expected = (index, state(camera)[1])
        _apply(camera, guide, RANGE, 'af_range_item', index,
               'AF RANGE: ' + RANGE_LABELS[index], expected)
    camera.return_to_shooting()
    assert state(camera) == (0, 0)
    assert saved(camera) == {'range': 0, 'miss': 0}


@card_files(FILE)
@walkthrough('Choose every AF MISS value', role='hero', hero=MISS)
def miss_hero(camera, guide):
    ready(camera)
    for index in (1, 0):
        expected = (state(camera)[0], index)
        _apply(camera, guide, MISS, 'af_miss_item', index,
               'AF MISS: ' + MISS_LABELS[index], expected)
    camera.return_to_shooting()
    assert state(camera) == (0, 0)
    assert saved(camera) == {'range': 0, 'miss': 0}
