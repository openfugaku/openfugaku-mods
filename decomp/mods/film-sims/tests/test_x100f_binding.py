"""The X100F release must link one picker and guard both native save paths."""

from decomp.tools import mod_ninja_xpp, mod_sd_card_a7
from tools import build_fujimod


def test_x100f_manual_release_uses_the_stored_value_picker():
    target = "x100f-212"
    selection = build_fujimod.image_selection(build_fujimod.read_selection(target), build_fujimod.XPP_MANUAL)
    names = set(selection["mods"])
    required = set(selection["required"][target])
    assert {"film-sims-x100f", "card-films", "date-stamp", "tone-effects",
            "raw-crop-file", "internal-data-backup"} <= required <= names
    # The native picker supplies HIDE FILMS. Tone Effects supplies the monochrome controls.
    assert not names & {"film-sims", "hide-films", "monochromatic-color", "sd-autostart"}

    request = mod_ninja_xpp.Request(("film-sims-x100f", "card-films"), target=target, mode="image", bare_image=True)
    selected = mod_ninja_xpp.with_mod_dependencies(request)
    _, _, mod = mod_sd_card_a7.toolchain_modules()
    body = mod_sd_card_a7.body_for_target(target)
    units = tuple(
        mod_ninja_xpp.mod_unit(path, mod, body, runtime=False, target_name=target)
        for path in selected.specs
    )
    picker = next(unit for unit in units if unit.owner == "film-sims-x100f")
    assert {"select.c", "film_menu.generated.c", "hide_films.c", "cards.c", "persist.c"} <= dict(picker.sources).keys()
    libraries, _ = mod_ninja_xpp.image_library_units(units, body, target)
    owners = {unit.owner for unit in libraries}
    assert {"lib-films/icon-packs", "lib-films/xt20-icons", "lib-film-storage"} <= owners
    assert "lib-films/picker" not in owners
