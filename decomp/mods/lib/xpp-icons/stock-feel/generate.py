"""Compile native XPP assignment icons for the feature owners selected in the image."""
from hashlib import sha256
from pathlib import Path
from runpy import run_path

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[2]
ROOT = MODS.parents[1]

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs, run_generator
from decomp.tools.modicons import library_svg
from tools.gvff_from_svg import compile_svg


TONE_ICONS = ("vignette", "highlight_rolloff", "shadows", "shadow_hue",
              "highlights", "highlight_hue", "tone_balance")
ASSIGNMENT_ICONS_WITH_TABLE = {*TONE_ICONS, "build_overlay", "desqueeze_jpeg", "usb_debug"}
AUDITED_ASSIGNMENT_ICONS = ASSIGNMENT_ICONS_WITH_TABLE | {"outside_frame", "framing_guideline"}

# Existing hand-drawn X70 artwork uses the same palette ink as the new icons.
SVG_ICONS = {
    "tone-effects": {name: f"tone-effects/icons/{name}.svg" for name in (
        "vignette", "highlight_rolloff", "tone_balance")},
    "desqueeze-jpeg": {"desqueeze_jpeg": "desqueeze-jpeg/icons/desqueeze_jpeg.svg"},
    "usb-debug": {"usb_debug": "usb-debug/icons/usb_debug.svg"},
    "menu-order": {"film_effect": "icons/film-effect.svg"},
    "movie-film": {"movie_film": "icons/film-effect.svg"},
    "halation": {"mist_filter": "icons/mist-filter.svg"},
    "tone-curve": {"tone_curve": "icons/tone-curve.svg"},
    "monochromatic-color": {"monochromatic_color": "monochromatic-color/icons/monochromatic_color.svg"},
    "disposable": {
        "film_camera_mode": "disposable/icons/disposable.svg",
        "film_roll_counter": "icons/film-roll-counter.svg",
        "wind": "icons/wind.svg",
    },
    "recipes": {"load_recipe": "icons/load-recipe.svg",
                "qr_scanner": "recipe-qr-import/icons/qr_scanner.svg"},
    "jpeg-max": {
        "ultrafine_fn": "icons/ultrafine-fn.svg",
        "ultrafine_q": "icons/ultrafine-q.svg",
        "ultrafine_rec": "icons/ultrafine-rec.svg",
        "ultrafine_raw_fn": "icons/ultrafine-raw-fn.svg",
        "ultrafine_raw_q": "icons/ultrafine-raw-q.svg",
    },
    "menu-theme": {"menu_style": "icons/menu-style.svg"},
    "date-folders": {"folder_by_date": "icons/folder-by-date.svg"},
    "sd-volume-name": {"card_label_on_format": "icons/card-label-on-format.svg"},
    "f-log": {"f_log": "icons/f-log.svg"},
    "color-chrome": {
        "color_chrome": "color-chrome/icons/color_chrome.svg",
        "color_chrome_blue": "color-chrome/icons/color_chrome_blue.svg",
    },
    "desqueeze": {"desqueeze": "desqueeze/icons/desqueeze.svg"},
    "raw-view": {"raw_view": "raw-view/icons/raw_view.svg"},
    "ae-bkt-setting": {"ae_bkt": "ae-bkt-setting/icons/ae_bkt.svg"},
    "focus-bkt": {"focus_bkt": "focus-bkt/icons/focus_bkt.svg"},
    "interval-timer": {name: f"interval-timer/icons/{name}.svg"
                       for name in ("interval_priority", "interval_smoothing")},
    "software-nd": {"software_nd": "software-nd/icons/software_nd.svg"},
}


LIBRARY_ICONS = {
    "film-editor": {"film_editor": "film-editor.generated"},
    "tone-effects": {
        "shadows": "shadows.generated", "shadow_hue": "shadow-hue.generated",
        "highlights": "highlights.generated", "highlight_hue": "highlight-hue.generated",
    },
    "fujimod": {"build_overlay": "dev-tools"},
    "halation": {"halation": "halation"},
    "hud-layout": {"hud_layout": "hud-layout"},
    "snap-focus": {"snap_focus": "snap-focus"},
    "zone-focus": {"zone_focus": "zone-focus"},
}

# Rows without artwork of their own show a related owner's icon.
SHARED_OWNERS = {
    "overlay-opacity": ("menu-theme", "hud-layout"),
    "effects-shuffle": ("menu-order",),
    "focus-peaking": ("aspect-ratio", "surround-view"),
}

# Owners drawn by `draw` besides the SVG sources; assets.json lists their component names.
PROCEDURAL_OWNERS = ("clarity", "d-range-priority", "film-borders", "date-stamp", "light-leaks",
                     "aspect-ratio", "surround-view", "framing-guideline")
OWNERS = tuple(sorted({*SVG_ICONS, *LIBRARY_ICONS, *PROCEDURAL_OWNERS, *SHARED_OWNERS}))
ICON_RECORD_LAYOUT = {
    "width_offset": 0, "height_offset": 2, "kind_offset": 4, "data_offset": 8,
    "width_bytes": 2, "height_bytes": 2, "kind_bytes": 1, "data_bytes": 4,
}


def unit_owners():
    """{component name: owner} for the owners' mod.json and xpp/mod.json units."""
    import json
    names = {}
    for owner in OWNERS:
        for spec in (MODS / owner / "mod.json", MODS / owner / "xpp/mod.json"):
            if spec.is_file():
                names[json.loads(spec.read_text())["name"]] = owner
    return names


def framing_value_icon(shaping, icon):
    """Fit the X70 guide frame into the native X-T20 value cell."""
    # X70 frame: x=0..39, y=6..36. X-T20 value-cell frame: x=1..50, y=2..40.
    paths = []
    for path in icon.paths:
        points = path.coordinates
        coordinates = [coordinate for x, y in zip(points[::2], points[1::2])
                       for coordinate in (1 + x * 49 / 39, 2 + (y - 6) * 38 / 30)]
        paths.append(path.with_geometry(path.segments, coordinates))
    return shaping["vector"](paths, 150, 42)


def setting_cell(shaping, icon):
    """Move the guide frame's 30 rows (y=6..36) into the 40x30 setting-icon cell."""
    return shaping["vector"]([path.with_geometry(path.segments, [
        value - 6 if index % 2 else value for index, value in enumerate(path.coordinates)])
        for path in icon.paths], 40, 30)


def draw(owner, inputs, *, rec_icon=True):
    for name, source in SVG_ICONS.get(owner, {}).items():
        if not rec_icon and name == "ultrafine_rec":
            continue
        path = (HERE if source.startswith("icons/") else MODS) / source
        inputs.add(path)
        yield name, compile_svg(path)
    for name, source in LIBRARY_ICONS.get(owner, {}).items():
        path = library_svg(source)
        inputs.add(path)
        yield name, compile_svg(path)
    # These X70 modes still keep their original procedural asset sources.
    if owner in {"clarity", "d-range-priority"}:
        generator = MODS / owner / "icon.py"
        inputs.update((generator, MODS / "lib/resources/plate_icon.py"))
        existing = run_path(str(generator))
        name = owner.replace("-", "_")
        motif = "contrast_motif" if owner == "clarity" else "priority_motif"
        yield name, existing["plate_icon"](existing[motif]())
    if owner in {"film-borders", "date-stamp", "light-leaks"}:
        generator = MODS / "lib/film-effects/icons.py"
        inputs.update((generator, MODS / "lib/resources/plate_icon.py",
                       generator.parent / "icons/film_borders.svg",
                       generator.parent / "icons/negative.svg"))
        name = owner.replace("-", "_")
        vectors = dict(run_path(str(generator))["vectors"]())
        yield "film_frame" if owner == "film-borders" else name, vectors[name + "_icon"]
        if owner == "film-borders":
            yield "negative_image", vectors["negative_icon"]
    if owner in {"aspect-ratio", "surround-view", "framing-guideline"}:
        generator = MODS / "lib/framing/icons.py"
        inputs.update((generator, MODS / "lib/resources/plate_icon.py"))
        shaping = run_path(str(generator))
        if owner == "aspect-ratio":
            yield "aspect_ratio", shaping["aspect_identity"]()
        elif owner == "surround-view":
            yield "outside_frame", shaping["surround_identity"]()
        else:
            golden_ratio = shaping["golden_grid"]()
            yield "framing_guideline", setting_cell(shaping, golden_ratio)
            yield "framing_stock", shaping["guideline_none_icon"]()
            yield "golden_ratio_value", framing_value_icon(shaping, golden_ratio)
            for name, rotation, mirror, _, _ in shaping["SPIRAL_POSITIONS"]:
                spiral = shaping["golden_spiral_icon"](rotation, mirror)
                yield f"golden_spiral_{name}_value", framing_value_icon(shaping, spiral)
            symmetry = shaping["dynamic_symmetry_icon"]()
            yield "dynamic_symmetry_value", framing_value_icon(shaping, symmetry)


def generate(out, firmware, owners):
    stock = StockInputs(firmware)
    if stock.entry["generation"]["processor"] != "X-Processor Pro":
        raise StockInputError(f"{firmware}: native assignment artwork requires X-Processor Pro")
    # The X-E3 1.32 facts do not locate its menu icon records; it uses the same
    # native assignment artwork without the X-T20 record-layout check.
    if firmware != "xe3-132":
        resources = stock.fact("menu_resources")
        if resources.get("stride") != 12 or resources.get("layout") != ICON_RECORD_LAYOUT:
            raise StockInputError(f"{firmware}: incompatible stock icon record layout")
    # The build passes the selected component names listed in assets.json.
    units = unit_owners()
    unknown = set(owners) - units.keys()
    if unknown:
        raise ValueError(f"Unknown native assignment artwork components: {', '.join(sorted(unknown))}")
    chosen = {units[name] for name in owners}
    chosen.update(shared for owner in tuple(chosen) for shared in SHARED_OWNERS.get(owner, ()))
    # Aspect Ratio supplies the Outside Frame Display row when built by itself.
    if "aspect-ratio" in chosen:
        chosen.add("surround-view")
    inputs = {Path(__file__).resolve(), ROOT / "tools/gvff.py", ROOT / "tools/gvff_from_svg.py"}
    lines = ["/* Generated XPP artwork. */", '#include "xpp_stock_feel_icons.h"', ""]
    for owner in sorted(chosen):
        for name, vector in draw(owner, inputs, rec_icon=firmware == "xt20-211"):
            symbol = f"fm_stock_icon_{name}"
            width, height = (int(value) for value in vector.size)
            if name.endswith("_value"):
                limit = (150, 42)
                # The stock-reader audit names each value vector's linked span.
                linkage = ""
            else:
                limit = (80, 48) if name.endswith("_q") else (40, 36)
                # These objects have named native reader declarations.
                linkage = "" if name == "film_editor" or name in AUDITED_ASSIGNMENT_ICONS else "static "
            if width > limit[0] or height > limit[1]:
                raise ValueError(f"{name}: {width}x{height} exceeds the native icon viewport")
            data = vector.serialize()
            placement = (f"XPP_ICON_VECTOR_WITH_TABLE({symbol})" if name in ASSIGNMENT_ICONS_WITH_TABLE
                         else "__attribute__((aligned(4)))")
            lines.append(f"{linkage}const unsigned char {symbol}_gvff[] {placement} = {{")
            lines.extend("    " + ", ".join(f"0x{byte:02x}" for byte in data[offset:offset + 16]) + ","
                         for offset in range(0, len(data), 16))
            lines.extend(("};", f"XPP_ICON({symbol}, {width}, {height}, {symbol}_gvff);", ""))
    out.mkdir(parents=True, exist_ok=True)
    (out / "xpp_stock_feel.generated.c").write_text("\n".join(lines))
    return stock.inputs | {str(path.relative_to(ROOT)): sha256(path.read_bytes()).hexdigest() for path in inputs}


if __name__ == "__main__":
    run_generator(generate, selection=True)
