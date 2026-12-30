"""Choose every value of a mod's own menu rows and check what each choice applied and saved."""
from fujimod.walkthroughs import ref
from tools.walkthroughs import saved_settings
from tools.walkthroughs.framing.outcomes import select_choice


def choose_value(camera, guide, item, index, label, *, limit=20):
    """Open `item`'s list from its menu row, move to choice `index` and press MENU/OK."""
    camera.open_menu_item(ref(menu=item))
    with guide.step(f'Choose {label}'):
        select_choice(camera, index, limit=limit)
    camera.press('menu')


def every_value(camera, guide, item, name, choices, *, applied, section, saved, limit=20):
    """Apply each (index, label) of `choices` through the row.

    `applied(index)` says whether the mod runs on that choice, and `saved(document, index)` whether the
    saved `section` of SETTINGS.JSN holds it."""
    for index, label in choices:
        choose_value(camera, guide, item, index, f'{name} {label}', limit=limit)

        def verify(camera, guide, index=index, label=label):
            camera.return_to_shooting()

            def kept():
                document = saved_settings.section(camera, section, {})
                return document is not None and saved(document, index)

            camera.wait_until(kept, f'{name} {label} saved', seconds=15)
            with guide.step(f'{name} is {label}'):
                assert applied(index), (item, index)

        camera.verify_option(item, index, verify)
