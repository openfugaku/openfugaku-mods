"""HIDE FEATURES: SHOW and HIDE for two features, their menu rows and the saved set."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.menu_labels import arranged_record_listed, new_style
from tools.walkthroughs import saved_settings

# mod.json feature keys and the FUJIMOD page row each feature owns.
FEATURES = {'recipe_exif': (260, 'recipe_exif_item', 4, 'RECIPE IN EXIF'),
            'disposable': (80, 'disposable_item', 5, 'DISPOSABLE')}
HIDE_FEATURES = ref(menu='fm_features_shooting_row')


def _row(key):
    return f'fm_feature_row_{key}'


def _saved(camera):
    mods = saved_settings.section(camera, 'mods', {})
    if mods is None:
        return None
    return set(mods.get('hidden', []))


def _fujimod_rows(camera):
    """Keys of the shown rows of the FUJIMOD page."""
    camera.return_to_shooting()
    camera.select_menu_item(ref(menu='fujimod_page_item'))
    camera.open_menu_item(ref(menu='fujimod_page_item'))
    menu = camera.menu()
    return {row['value'] for row, status in zip(menu['raw_items'], menu['item_statuses']) if status != 3}


def _assert_visibility(camera, item, row, shown):
    if new_style(camera) and 'Focalized_placeShootingLink' in camera.symbols:
        camera.select_menu_item(HIDE_FEATURES)
        assert arranged_record_listed(camera, ref(menu=item)) == shown, (item, shown)
    else:
        rows = _fujimod_rows(camera)
        assert (row in rows) == shown, rows
        assert 0x1a4 in rows, rows


@walkthrough('HIDE FEATURES')
def page(camera, guide):
    with guide.step(t'Choose {HIDE_FEATURES.path()}'):
        camera.select_menu_item(HIDE_FEATURES)
    camera.open_menu_item(HIDE_FEATURES)
    with guide.step('HIDE FEATURES'):
        camera.select_menu_item(ref(menu=_row(FEATURES['recipe_exif'][0])))


def _show_and_hide(name):
    key, item, row, label = FEATURES[name]

    @walkthrough(f'HIDE FEATURES hides and shows {label}')
    def run(camera, guide):
        hidden = set()
        for hide in (1, 0):
            apply_menu_choice(camera, guide, _row(key), hide, 'HIDE' if hide else 'SHOW')
            hidden.discard(key)
            if hide:
                hidden.add(key)

            def verify(camera, guide):
                camera.return_to_shooting()
                camera.wait_until(lambda: _saved(camera) == hidden, 'hidden features saved', seconds=15)
                with guide.step(f'{label} is hidden' if hide else f'{label} is shown'):
                    _assert_visibility(camera, item, row, not hide)
                if not hide:
                    camera.select_menu_item(ref(menu=item))
                    camera.open_menu_item(ref(menu=item))
                    with guide.step(f'{label} opens'):
                        assert camera.menu()['setting_id'] == camera.setting_id(
                            camera.inventory.items[camera.symbols[item]])

            camera.verify_option(_row(key), hide, verify)
    run.walkthrough_factory = True
    run.__name__ = f'show_and_hide_{name}'
    return run


show_and_hide_recipe_exif = _show_and_hide('recipe_exif')
show_and_hide_disposable = _show_and_hide('disposable')


@walkthrough('Hidden features survive power-on')
def persistence(camera, guide):
    key, item, row, _ = FEATURES['disposable']
    apply_menu_choice(camera, guide, _row(key), 1, 'HIDE')
    camera.return_to_shooting()
    camera.wait_until(lambda: _saved(camera) == {key}, 'hidden features saved', seconds=15)
    with guide.fixture('Power-cycle with the same emulated card'):
        camera.power_cycle()
    camera.wait_until(lambda: _saved(camera) == {key}, 'hidden features read', seconds=15)
    with guide.step('DISPOSABLE stays hidden after power-on'):
        _assert_visibility(camera, item, row, False)
        _, recipe, recipe_row, _ = FEATURES['recipe_exif']
        _assert_visibility(camera, recipe, recipe_row, True)
