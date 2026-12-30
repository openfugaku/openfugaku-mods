"""All native MONOCHROMATIC COLOR values, with saved menu-state checks."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.outcomes import apply_menu_choice, select_choice, wait_for_choice_close
from tools.walkthroughs.menu_frames import gl_menu_style
from tools.walkthroughs.menu_labels import select_reference
from tools.walkthroughs.text_entry import shown_texts

from .toning import ALL_FILMS, AXES, STEPS, _film, _saved, label

ROOT = ref(menu='monochromatic_color_item')
AXIS_ITEMS = {
    key: ref(menu=item)
    for key, (item, _name, _film, _tint) in AXES.items()
}


def _signed(camera, name):
    value = camera.word(camera.symbols[name])
    return value - (1 << 32) if value >> 31 else value


def _verify_value(camera, guide, key, value):
    item_name, axis, _film, _tint = AXES[key]
    item = AXIS_ITEMS[key]
    field = item_name.removesuffix('_item')
    index = value + 9
    with guide.step(f'{axis}: {label(value)} applied', hold=0.35):
        assert _signed(camera, field) == value
        assert label(value) in shown_texts(camera), shown_texts(camera)

    if value == 0:
        camera.open_menu_item(item)
        with guide.step(f'{axis}: 0 selected', hold=1.2, still=key == 'magenta_green'):
            selected = camera.menu()['selected_item']
            assert selected['value'] == index, selected
            assert '0' in shown_texts(camera), shown_texts(camera)
            assert _signed(camera, field) == 0
        camera.press('back', navigation=True)
        if key == 'warm_cool':
            with guide.step(t'Choose {ROOT.path()}', still=True):
                camera.select_menu_item(ROOT)
                assert 'WC0 MG0' in shown_texts(camera), shown_texts(camera)


def _prepare_axis(key):
    _, axis, film, _ = AXES[key]

    @ALL_FILMS
    @walkthrough(f'Select the film for {axis}')
    def run(camera, guide):
        camera.set_focus_mode('mf')
        _film(camera, guide, film)
    run.walkthrough_factory = True
    return run


warm_cool_menu_ready = _prepare_axis('warm_cool')
magenta_green_menu_ready = _prepare_axis('magenta_green')


def _apply_value(camera, presenter, item, index):
    select_reference(camera, item)
    camera.press('menu', capture=False)
    camera.wait_until(lambda: presenter.popup_open(camera.board),
                      'monochromatic color choices opened', seconds=5)
    select_choice(camera, index)
    camera.press('menu', capture=False)
    wait_for_choice_close(camera)


def _axis_hero(key, start, cards):
    item_name, axis, _film, _tint = AXES[key]
    item = AXIS_ITEMS[key]

    @walkthrough(f'Choose every {axis} value', start_from=start, role='hero',
                 feature='monochromatic_color', hero=cards)
    def run(camera, guide):
        presenter = getattr(camera, 'focalized_ui_menu', None)
        focalized = presenter is not None and gl_menu_style(camera)
        if focalized:
            with guide.step(t'Choose {item.path()}'):
                select_reference(camera, item)
        for value in STEPS:
            if focalized:
                _apply_value(camera, presenter, item, value + 9)
            else:
                apply_menu_choice(camera, guide, item_name, value + 9, label(value), hold=0.35)
            camera.verify_option(item_name, value + 9,
                                 lambda camera, guide, value=value:
                                 _verify_value(camera, guide, key, value))
        if focalized:
            camera.half_press_shutter()
        camera.return_to_shooting()
        final = STEPS[-1]
        camera.wait_until(lambda: _saved(camera, key) == final,
                          f'{axis} {label(final)} saved', seconds=10)
        assert _signed(camera, item_name.removesuffix('_item')) == final
    run.walkthrough_factory = True
    return run


warm_cool = _axis_hero(
    'warm_cool', warm_cool_menu_ready,
    (ROOT, AXIS_ITEMS['warm_cool']))
magenta_green = _axis_hero(
    'magenta_green', magenta_green_menu_ready,
    AXIS_ITEMS['magenta_green'])
