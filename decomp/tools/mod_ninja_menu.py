"""Derive menu storage from linked ARM declarations and verify the final layout."""
import json

from decomp.tools import (
    mod_menu_artwork,
    mod_menu_page_roots,
    mod_menu_resources,
    mod_menu_rows,
    mod_menu_settings,
    mod_qfn_resources,
)
from decomp.tools.ninja_graph import write_if_changed


def _inspect(data, definitions):
    text = mod_menu_resources.inspect(data)
    settings = mod_menu_settings.inspect(data, text, definitions)
    rows = mod_menu_rows.inspect(data)
    artwork = mod_menu_artwork.inspect(data, text)
    return text, settings, rows, artwork


def _storage(text, settings, rows, artwork):
    # Only the offsets are used in the linker script. Resource and callback
    # addresses come from the verified final ELF, after sections have moved.
    offsets = [{"name": item["name"], "asset_offsets": item["asset_offsets"]}
               for item in artwork["items"]]
    return dict(menu_text=text, menu_settings=settings, menu_rows=rows,
                menu_artwork=dict(items=offsets))


def _linked_boundary_addresses(data, names):
    """Read exact linker boundaries, including local linker-script symbols."""
    from decomp.tools.mod_elf import load_elf

    elf = load_elf(data)
    result = {}
    for name in names:
        matches = [symbol for symbol in elf.iter_symbols()
                   if symbol.name == name and symbol["st_shndx"] not in ("SHN_UNDEF", "SHN_COMMON")]
        if len(matches) != 1:
            raise ValueError(f"linked menu boundary {name} has {len(matches)} defined symbols")
        result[name] = matches[0]["st_value"]
    return result


def plan(data, definitions):
    """Return the linker inputs, independent of the provisional ELF's addresses."""
    return _storage(*_inspect(data, definitions))


def emit_plan(output, data, definitions):
    write_if_changed(output, json.dumps(plan(data, definitions), sort_keys=True) + "\n")


def verified_metadata(data, definitions, storage, symbols, firmware, directory, roots_file):
    """Check planned sizes against the final ELF and emit menu manifest fields."""
    from decomp.tools import modicons

    text, settings, rows, artwork = _inspect(data, definitions)
    for name, current in _storage(text, settings, rows, artwork).items():
        if current != storage[name]:
            raise ValueError(f"{name.replace('_', ' ')} declarations differ after final link")

    def address(symbol):
        found = symbols.get(symbol)
        if found is not None:
            return f"0x{found['value']:08x}"
        raise ValueError(f"linked menu storage boundary is unavailable: {symbol}")

    result = {}
    if text["items"]:
        limit_bytes = 4 * len(text["items"])
        result["menu_text"] = dict(text, header_bytes=12, limits_bytes=limit_bytes,
                                   declaration_field_bytes=limit_bytes,
                                   ram_bytes=text["bytes"] + 20 + limit_bytes,
                                   storage_address=address("__x70_menu_text_start"))
    if settings["items"]:
        result["menu_settings"] = settings
    if rows["items"]:
        if rows["bytes"]:
            boundaries = _linked_boundary_addresses(data, (
                "__x70_menu_rows_start", "__x70_menu_rows_end"))
            start, end = (boundaries[name] for name in (
                "__x70_menu_rows_start", "__x70_menu_rows_end"))
            if end < start or end - start != rows["bytes"]:
                raise ValueError("linked menu rows boundaries differ from planned storage size")
            storage_address = f"0x{start:08x}"
        else:
            storage_address = "0x00000000"
        result["menu_rows"] = dict(rows, storage_address=storage_address)
    if any(item["page"] for item in rows["items"]):
        if roots_file is None:
            raise ValueError("Menu pages require the selected firmware's root lease policy")
        slots = json.loads(roots_file.read_text())["page_slots"]
        result["menu_page_roots"] = mod_menu_page_roots.inspect(data, slots)

    qfn = mod_qfn_resources.inspect(data, text["items"])
    if qfn["enabled"]:
        result["qfn_text"] = dict(qfn, limit_bytes=4, storage_address=address("__x70_qfn_column_ids"))
    if artwork["items"] or artwork["assets"]:
        result["menu_artwork"] = artwork
        if artwork["assets"]:
            from hashlib import sha256

            metrics, masks = modicons.linked_artwork(data, artwork, firmware)
            preview = directory / "menu-artwork.png"
            modicons.preview(masks, preview)
            artwork["metrics"] = metrics
            artwork["preview"] = dict(
                file=preview.name, sha256=sha256(preview.read_bytes()).hexdigest(),
                limits="Host artwork sheet; native layout, fonts and camera behavior require separate qualification",
            )
    return result
