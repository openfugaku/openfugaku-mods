#!/usr/bin/env python3
"""Generate checked screen-cache ABI constants and compile-time assertions."""
import hashlib
import json
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]

from decomp.tools import stock_symbols
from tools import stock_facts
from decomp.tools import mod_port
from decomp.tools import stock_code
from tools import function_bounds
from tools import function_peers
from tools import firmware_registry as registry
from tools.bringup.locators import screen_cache_hooks, screen_cache_objects, ui_overlay
from tools.bringup.locators.corpus import Corpus
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, run_generator


SOURCE = "x70-110"
TARGETS = {"xe2-411", "xe2s-111", "x30-103", "x100t-111", "xt1-552", "xt10-131"}

# Stock symbols referenced by screen_cache.c. The layout locators independently
# pin the hook bodies, resource helpers, and native globals; the remaining
# direct calls stay bound to the selected target's reviewed symbol map.
FUNCTION_UNITS = {
    "egl_copy_surface_to_pixmap": "main",
    "graphics_allocate_locked": "main",
    "graphics_release_heap_address": "main",
    "ov48b_clear_resource_object": "overlay48",
    "ov48b_create_object_handle": "overlay48",
    "ov48b_transform_geometry": "overlay48",
    "render_stage_frame": "main",
    "vgc_client_finish": "main",
    "vgc_client_mask_rectangle": "main",
    "vgc_set_float_vector": "main",
    "vglib_configure_display": "main",
    "vglib_delete_image_object": "main",
    "vglib_delete_shape_object": "main",
    "vglib_lock": "main",
    "vglib_object_set_visible_api": "main",
    "vglib_unlock": "main",
    "vglib_update_display_surfaces": "main",
}
DATA_UNITS = {
    "ov48b_halfwords": "main",
    "ov48b_object_lists": "main",
    "ov48b_palette": "main",
    "ov48b_updates": "main",
    "render_state": "main",
}

ABI = {
    "object_list": {"count": 20, "stride": 8, "size": 8,
                    "head": 0, "tail": 4},
    "resource_object": {"size": 0xd4, "next": 0, "handle": 4,
                         "kind": 0x14, "bank": 0x56},
    "palette": {"size": 0x48, "reuse_disabled": 0x44},
    "halfwords": {"size": 0x12, "count": 8, "value_width": 2,
                   "values": 0, "wide_text_units": 0x10, "alignment": 2},
    "vglib_object": {"operations": 0xc0},
    "vglib_operations": {"size": 0xa8, "count": 42,
                          "set_visible": 0, "draw": 0xa0},
    "render_state": {"viewport_parameter": 0x148, "egl_display": 0x84},
    "native_object": {"pixels": 0x1c, "pixel_word": 7},
    "update_queue": {"queued": 0x4bec, "field_width": 4},
}


def _abi(firmware_id):
    """The checked ABI with the body's own update-state and palette fields."""
    layout = screen_cache_objects.layout(firmware_id)
    abi = {group: dict(fields) for group, fields in ABI.items()}
    abi["palette"] = {"size": layout["palette_bytes"],
                      "reuse_disabled": layout["palette_reuse_disabled"]}
    abi["update_queue"] = {"queued": layout["update_queued"], "field_width": 4}
    return abi


def _x70_layout(firmware_id):
    return screen_cache_objects.layout(firmware_id) == screen_cache_objects.X70_LAYOUT


def _same(actual, expected, label):
    if actual != expected:
        raise StockInputError("Screen-cache " + label + " differs from the checked ABI")


def _address(row, label):
    try:
        return int(row["other_address"], 0)
    except (KeyError, TypeError, ValueError) as error:
        raise StockInputError("Screen-cache symbol is not located: " + label) from error


def _proof(firmware_id):
    if firmware_id == SOURCE:
        try:
            hooks = screen_cache_hooks.locate_source()
            objects = screen_cache_objects.locate_source()
        except (ValueError, KeyError, IndexError) as error:
            raise StockInputError("X70 screen-cache source contract is unavailable: " + str(error)) from error
        return dict(firmware_id=SOURCE, proof_kind="checked-source-contract",
                    hooks=hooks, objects=objects,
                    limits="Checked X70 source bodies, callsites, roots, and struct consumers; no target comparison or execution claim.")
    if firmware_id not in TARGETS:
        raise StockInputError("Screen-cache layout is unsupported for selected firmware")
    try:
        hooks = screen_cache_hooks.locate(firmware_id)
        corpus = Corpus(firmware_id)
        objects = screen_cache_objects.locate(corpus)
    except (ValueError, KeyError, IndexError) as error:
        raise StockInputError("Screen-cache stock ABI proof is unavailable: " + str(error)) from error
    return dict(firmware_id=firmware_id, proof_kind="checked-target-contract",
                hooks=hooks, objects=objects,
                limits="Complete target/source instruction and table contracts; RAM roots are checked by their stock consumers and are not image-backed bytes.")


def _function_pin(name, proof):
    hooks = proof["hooks"]
    objects = proof["objects"]
    side = hooks.get("target", hooks["source"])
    if name == "vglib_update_display_surfaces":
        return side["action"]
    if name == "render_stage_frame":
        return side["render_stage_frame"]["body"]
    if name == "vglib_configure_display":
        return side["configure_display"].get("body", side["configure_display"])
    if name in ("ov48b_clear_resource_object", "ov48b_create_object_handle",
                "vglib_object_set_visible_api"):
        return objects["proofs"][name]["target"]
    return None


def _function_body(row, read, name):
    try:
        ranges = json.loads(row.get("other_ranges", ""))
    except (TypeError, json.JSONDecodeError) as error:
        raise StockInputError("Screen-cache symbol has no complete mapped body: " + name) from error
    address = _address(row, name)
    if (row.get("kind") != "function" or not ranges
            or any(type(span) is not list or len(span) != 2
                   or type(span[0]) is not int or type(span[1]) is not int
                   or span[0] % 4 or span[1] <= span[0]
                   or (span[1] - span[0]) % 4
                   for span in ranges)
            or ranges[0][0] != address
            or any(left[1] > right[0] for left, right in zip(ranges, ranges[1:]))):
        raise StockInputError("Screen-cache function map lacks a complete body: " + name)
    digest = stock_code.range_hash(read, ranges)
    pinned = row.get("other_sha256")
    if pinned and digest != pinned:
        raise StockInputError("Screen-cache mapped function bytes changed: " + name)
    return dict(ranges=ranges, size=sum(end - start for start, end in ranges),
                sha256=digest)


def _expected_functions(proof):
    hooks = proof["hooks"].get("target", proof["hooks"]["source"])
    objects = proof["objects"]
    expected = {
        "ov48b_clear_resource_object": objects["proofs"]["ov48b_clear_resource_object"]["target"]["address"],
        "ov48b_create_object_handle": objects["proofs"]["ov48b_create_object_handle"]["target"]["address"],
        "render_stage_frame": hooks["render_stage_frame"]["entry"],
        "vglib_configure_display": hooks["configure_display"]["entry"],
        "vglib_object_set_visible_api": objects["proofs"]["vglib_object_set_visible_api"]["target"]["address"],
        "vglib_update_display_surfaces": hooks["action"]["entry"],
    }
    # All X70 source APIs live in the single resident image. Target resource
    # APIs are explicitly located in the target's UI overlay bank by the
    # checked target corpus (overlay48 on XE2/XE2S, overlay47 on X30).
    if proof["firmware_id"] == SOURCE:
        units = {name: "main" for name in FUNCTION_UNITS}
    else:
        overlay = ui_overlay.unit(proof["firmware_id"])
        units = {name: overlay if unit == "overlay48" else unit
                 for name, unit in FUNCTION_UNITS.items()}
    return expected, units


def _expected_data(proof):
    objects = proof["objects"]
    hooks = proof["hooks"].get("target", proof["hooks"]["source"])
    return {
        "ov48b_halfwords": objects["halfwords"]["base"],
        "ov48b_object_lists": objects["object_lists"]["base"],
        "ov48b_palette": objects["palette"]["base"],
        "ov48b_updates": objects["update_queue"]["base"],
        "render_state": hooks["render_stage_frame"]["render_state_base"],
    }


def _verified_bindings(rows, read, proof):
    expected_functions, function_units = _expected_functions(proof)
    expected_data = _expected_data(proof)
    bindings = {}
    for name, unit in FUNCTION_UNITS.items():
        row = rows.get(name)
        if row is None:
            raise StockInputError("Screen-cache target map lacks required function: " + name)
        if row.get("kind") != "function":
            raise StockInputError("Screen-cache target symbol has the wrong kind: " + name)
        address = _address(row, name)
        if name in expected_functions and address != expected_functions[name]:
            raise StockInputError("Screen-cache function binding differs from stock proof: " + name)
        actual_unit = row.get("other_unit", "main")
        if actual_unit != function_units[name]:
            raise StockInputError("Screen-cache function is not bound in its checked unit: " + name)
        body = _function_body(row, read, name)
        pin = _function_pin(name, proof)
        if pin is not None:
            if address != pin.get("entry", pin.get("address")):
                raise StockInputError("Screen-cache function address differs from body proof: " + name)
            if "ranges" in pin:
                if body["ranges"] != pin["ranges"] or body["sha256"] != pin["sha256"]:
                    raise StockInputError("Screen-cache function body differs from complete locator proof: " + name)
        bindings[name] = dict(kind="function", unit=actual_unit, address=address,
                              source="selected-target-symbol-map",
                              grade=row.get("tier"), review=row.get("review", ""),
                              source_address=_address({"other_address": row["x70_address"]}, name),
                              body=body,
                              proof=pin)

    for name, unit in DATA_UNITS.items():
        row = rows.get(name)
        if row is None:
            raise StockInputError("Screen-cache target map lacks required data: " + name)
        if row.get("kind") != "data":
            raise StockInputError("Screen-cache target symbol has the wrong kind: " + name)
        address = _address(row, name)
        if address != expected_data[name]:
            raise StockInputError("Screen-cache data binding differs from stock root proof: " + name)
        actual_unit = row.get("other_unit", "main")
        if actual_unit != unit:
            raise StockInputError("Screen-cache data is not bound in its checked unit: " + name)
        bindings[name] = dict(kind="data", unit=actual_unit, address=address,
                              source="selected-target-symbol-map",
                              grade=row.get("tier"), review=row.get("review", ""),
                              source_address=_address({"other_address": row["x70_address"]}, name),
                              proof=dict(root=address, locator=("screen_cache_hooks" if name == "render_state"
                                          else "screen_cache_objects")))
    return bindings


def _check_abi(proof):
    abi = _abi(proof["firmware_id"])
    objects = proof["objects"]
    list_layout = objects["object_lists"]
    # The stock pool holds a body-specific number of banks; the X-T1 has 19.
    if list_layout["entries"] != screen_cache_objects.EXPECTED_BANKS[proof["firmware_id"]]:
        raise StockInputError("Screen-cache object-list bank count differs from the checked pool")
    _same({"stride": list_layout["stride"],
           "size": list_layout["stride"], "head": list_layout["head_offset"],
           "tail": list_layout["tail_offset"]},
          {key: value for key, value in abi["object_list"].items() if key != "count"},
          "object-list layout")
    _same({"size": objects["resource_object"]["size"],
           **objects["resource_object"]["fields"]}, abi["resource_object"],
          "resource-object layout")
    _same({"size": objects["palette"]["size"],
           "reuse_disabled": objects["palette"]["reuse_disabled_offset"]},
          abi["palette"], "palette layout")
    _same({"size": objects["halfwords"]["size"],
           "count": objects["halfwords"]["values_count"],
           "value_width": objects["halfwords"]["value_width"],
           "values": 0, "wide_text_units": objects["halfwords"]["wide_text_units_offset"],
           "alignment": objects["halfwords"]["alignment"]},
          abi["halfwords"], "halfword-state layout")
    vglib = objects["vglib"]
    _same({"operations": vglib["object_operations_offset"]},
          {"operations": abi["vglib_object"]["operations"]}, "VGL object layout")
    _same({"size": vglib["table"]["size"], "count": vglib["table"]["slot_count"],
           "set_visible": vglib["methods"]["set_visible"]["offset"],
           "draw": vglib["methods"]["draw"]["offset"]},
          abi["vglib_operations"], "VGL operation table")
    side = proof["hooks"].get("target", proof["hooks"]["source"])
    frame = side["render_stage_frame"]
    _same({"viewport_parameter": frame["viewport_parameter"],
           "egl_display": frame["egl_display"]}, abi["render_state"],
          "render-state fields")
    configure = side["configure_calls"]
    if len(configure) != 5 or any(
            row["native_object_buffer_offset"] != abi["native_object"]["pixels"]
            for row in configure):
        raise StockInputError("Screen-cache native surface pixel pointer differs from callsite proof")
    update_queue = objects["update_queue"]
    _same({"queued": update_queue["queued_offset"],
           "field_width": update_queue["field_width"]},
          abi["update_queue"], "display-update queue field")


def _hex(value):
    return f"0x{value:08x}u"


def _header(proof):
    _check_abi(proof)
    objects = proof["objects"]
    hooks = proof["hooks"].get("target", proof["hooks"]["source"])
    macros = {
        "FIRMWARE_ID": f'"{proof["firmware_id"]}"',
        "FIRMWARE_SHA256": f'"{proof["firmware_sha256"]}"',
        "OBJECT_LISTS": _hex(objects["object_lists"]["base"]),
        "PALETTE": _hex(objects["palette"]["base"]),
        "HALFWORDS": _hex(objects["halfwords"]["base"]),
        "VGLIB_OPERATIONS": _hex(objects["vglib"]["table"]["address"]),
        "RENDER_STATE": _hex(hooks["render_stage_frame"]["render_state_base"]),
    }
    for group, fields in _abi(proof["firmware_id"]).items():
        for field, value in fields.items():
            if isinstance(value, int):
                macros[f"{group.upper()}_{field.upper()}"] = _hex(value)
    reuse = objects["palette"]["reuse_disabled_offset"]
    macros["PALETTE_REUSE_SWITCH"] = "0u" if reuse is None else "1u"
    macros["OBJECT_LIST_COUNT"] = f"{objects['object_lists']['entries']}u"
    for name, binding in proof["bindings"].items():
        macros[f"BINDING_{name.upper()}"] = _hex(binding["address"])
    lines = ["/* Generated by screen-cache/generate.py; do not edit. */",
             "#ifndef SCREEN_CACHE_LAYOUT_GENERATED_H",
             "#define SCREEN_CACHE_LAYOUT_GENERATED_H"]
    lines.extend(f"#define SCREEN_CACHE_{name} {value}" for name, value in macros.items())
    lines.extend(["", "#endif", ""])
    return "\n".join(lines)


def _abi_checks(firmware_id):
    lines = ["/* Generated compile-time checks; complete static proof is in the paired JSON. */",
             "#include <stddef.h>",
             '#include "ui/render/ov48b_state.h"',
             '#include "graphics/openvg/vglib/vglib_object.h"',
             '#include "graphics/openvg/vglib/render_state.h"',
             '#include "screen_cache_layout.generated.h"',
             "#define SCREEN_CACHE_ABI_CHECK(name, condition) \\",
             "    typedef char screen_cache_abi_check_##name[(condition) ? 1 : -1]"]
    checks = [
        ("ObjectListSize", "sizeof(struct ov48b_object_list) == SCREEN_CACHE_OBJECT_LIST_SIZE"),
        ("ObjectListHead", "offsetof(struct ov48b_object_list, head) == SCREEN_CACHE_OBJECT_LIST_HEAD"),
        ("ObjectListTail", "offsetof(struct ov48b_object_list, tail) == SCREEN_CACHE_OBJECT_LIST_TAIL"),
        # X70 declares 20 lists; a body with fewer banks (X-T1 5.52: 19) uses a prefix.
        ("ObjectListsExtent", "sizeof(ov48b_object_lists) "
         + ("==" if screen_cache_objects.EXPECTED_BANKS[firmware_id] == screen_cache_objects.EXPECTED_BANKS[SOURCE] else ">=")
         + " SCREEN_CACHE_OBJECT_LIST_COUNT * SCREEN_CACHE_OBJECT_LIST_STRIDE"),
        ("ResourceObjectSize", "sizeof(struct ov48b_resource_object) == SCREEN_CACHE_RESOURCE_OBJECT_SIZE"),
        ("ResourceNext", "offsetof(struct ov48b_resource_object, next) == SCREEN_CACHE_RESOURCE_OBJECT_NEXT"),
        ("ResourceHandle", "offsetof(struct ov48b_resource_object, handle) == SCREEN_CACHE_RESOURCE_OBJECT_HANDLE"),
        ("ResourceKind", "offsetof(struct ov48b_resource_object, kind) == SCREEN_CACHE_RESOURCE_OBJECT_KIND"),
        ("ResourceBank", "offsetof(struct ov48b_resource_object, bank) == SCREEN_CACHE_RESOURCE_OBJECT_BANK"),
        ("HalfwordsSize", "sizeof(struct ov48b_halfword_state) == SCREEN_CACHE_HALFWORDS_SIZE"),
        ("HalfwordValues", "offsetof(struct ov48b_halfword_state, values) == SCREEN_CACHE_HALFWORDS_VALUES"),
        ("WideTextUnits", "offsetof(struct ov48b_halfword_state, wide_text_units) == SCREEN_CACHE_HALFWORDS_WIDE_TEXT_UNITS"),
        ("VglibOperations", "offsetof(struct VglibObject, operations) == SCREEN_CACHE_VGLIB_OBJECT_OPERATIONS"),
        ("VglibOpsSize", "sizeof(struct VglibObjectOps) == SCREEN_CACHE_VGLIB_OPERATIONS_SIZE"),
        ("VglibSetVisible", "offsetof(struct VglibObjectOps, set_visible) == SCREEN_CACHE_VGLIB_OPERATIONS_SET_VISIBLE"),
        ("VglibDraw", "offsetof(struct VglibObjectOps, draw) == SCREEN_CACHE_VGLIB_OPERATIONS_DRAW"),
        ("RenderViewportParameter", "offsetof(struct RenderState, viewport_parameter) == SCREEN_CACHE_RENDER_STATE_VIEWPORT_PARAMETER"),
        ("RenderEglDisplay", "offsetof(struct RenderState, egl_display) == SCREEN_CACHE_RENDER_STATE_EGL_DISPLAY"),
        ("NativeObjectPixelWord", "SCREEN_CACHE_NATIVE_OBJECT_PIXEL_WORD * sizeof(unsigned int) == SCREEN_CACHE_NATIVE_OBJECT_PIXELS"),
    ]
    # The X70 declarations name these fields only where the body shares X70's
    # layout; screen_cache.c reaches them through the generated offsets.
    if _x70_layout(firmware_id):
        checks += [
            ("PaletteSize", "sizeof(struct ov48b_palette_config) == SCREEN_CACHE_PALETTE_SIZE"),
            ("PaletteReuseDisabled", "offsetof(struct ov48b_palette_config, reuse_disabled) == SCREEN_CACHE_PALETTE_REUSE_DISABLED"),
            ("UpdateQueueQueued", "offsetof(struct ov48b_update_state, queued) == SCREEN_CACHE_UPDATE_QUEUE_QUEUED"),
        ]
    lines.extend(f"SCREEN_CACHE_ABI_CHECK({name}, {expression});" for name, expression in checks)
    lines.extend(["#undef SCREEN_CACHE_ABI_CHECK", ""])
    return "\n".join(lines)


def _include(inputs, path):
    path = Path(path)
    # Snapshot dependencies can be links to checked inputs in the checkout.
    # Preserve their workspace-relative names before resolving the link.
    try:
        relative = Path(os.path.abspath(path)).relative_to(ROOT)
    except ValueError:
        relative = None
    path = path.resolve()
    try:
        if relative is None:
            relative = path.relative_to(ROOT)
    except ValueError as error:
        try:
            relative = Path(".tools") / path.relative_to((ROOT / ".tools").resolve())
        except ValueError:
            raise StockInputError("Screen-cache proof input is outside the workspace") from error
    if (ROOT / relative).resolve() != path:
        raise StockInputError("Screen-cache proof input differs from its workspace path")
    inputs[str(relative)] = hashlib.sha256(path.read_bytes()).hexdigest()


def _include_firmware_inputs(inputs, entry, units):
    _include(inputs, entry["_dir"] / "firmware.json")
    for unit in sorted(units):
        try:
            manifest = registry.mapped_manifest(entry, unit=unit)
        except (ValueError, FileNotFoundError, KeyError):
            continue
        _include(inputs, registry.unit_path(entry, "mapped", unit) / "manifest.json")
        for section in manifest["sections"]:
            _include(inputs, ROOT / section["file"])
        _include(inputs, function_bounds.slice_path(entry))
        peers = function_peers.slice_path(entry)
        if peers.is_file():
            _include(inputs, peers)
    for path in stock_symbols.input_files(entry):
        _include(inputs, path)


def _target_inputs(target, entry):
    inputs = {}
    _include(inputs, ROOT / "decomp/mods/targets" / (target["name"] + ".json"))
    for key in ("mod_facts", "symbol_map", "layout_map"):
        if target.get(key):
            _include(inputs, stock_facts.target_file(target, key))
    units = set(target.get("stock_units", ["main"])) | set(registry.unit_names(entry)) | {"main"}
    if entry["id"] != SOURCE:
        units.add(ui_overlay.unit(entry["id"]))
    _include_firmware_inputs(inputs, entry, units)
    source_entry = registry.load(SOURCE)
    _include_firmware_inputs(inputs, source_entry,
                             set(registry.unit_names(source_entry)) | {"main"})
    dependencies = [
        ROOT / "decomp/mods/lib/screen-cache/assets.json",
        ROOT / "decomp/mods/lib/screen-cache/generate.py",
        ROOT / "decomp/mods/lib/screen-cache/screen_cache.c",
        ROOT / "decomp/mods/lib/screen-cache/include/x70_screen_cache.h",
        ROOT / "decomp/mods/lib/screen/include/x70_compositor.h",
        ROOT / "decomp/tools/mod_port.py",
        ROOT / "decomp/tools/mod_symbols.py", ROOT / "decomp/tools/stock_code.py",
        ROOT / "decomp/tools/build.py",
        ROOT / "decomp/mods/lib/resources/stock_choice_inputs.py",
        ROOT / "tools/firmware_registry.py",
        ROOT / "tools/corpus.py",
        ROOT / "tools/bringup/locators/screen_cache_hooks.py",
        ROOT / "tools/bringup/locators/screen_cache_objects.py",
        ROOT / "tools/bringup/locators/ui_overlay.py",
        ROOT / "tools/bringup/locators/compositor_layout.py",
        ROOT / "tools/bringup/locators/menu_completion.py",
        ROOT / "tools/bringup/locators/menu_theme.py",
        ROOT / "tools/bringup/locators/instruction_contract.py",
        ROOT / "tools/bringup/locators/corpus.py",
        ROOT / "tools/bringup/locators/firmware_image.py",
        ROOT / "uv.lock",
    ]
    for path in dependencies:
        _include(inputs, path)
    # Locator composition is transitive and explicit at runtime. Hash every
    # maintained locator so edits to any helper invalidate this proof receipt.
    for path in sorted((ROOT / "tools/bringup/locators").glob("*.py")):
        _include(inputs, path)
    return inputs


def generate_xpp_icon(out):
    from tools.gvff_from_svg import compile_svg

    source = Path(__file__).resolve().with_name("icons") / "overlay_rendering.svg"
    icon = compile_svg(source)
    width, height = (int(value) for value in icon.size)
    data = icon.serialize()
    lines = ['#include "xpp_icons.h"', '',
             'const unsigned char fm_stock_icon_overlay_rendering_gvff[]',
             '    XPP_ICON_VECTOR_WITH_TABLE(fm_stock_icon_overlay_rendering) = {']
    lines.extend("    " + ", ".join(f"0x{byte:02x}" for byte in data[offset:offset + 16]) + ","
                 for offset in range(0, len(data), 16))
    lines.extend(("};", f"XPP_ICON(fm_stock_icon_overlay_rendering, {width}, {height}, "
                        "fm_stock_icon_overlay_rendering_gvff);", ""))
    out.mkdir(parents=True, exist_ok=True)
    (out / "overlay_rendering.generated.c").write_text("\n".join(lines))
    inputs = (Path(__file__).resolve(), source, ROOT / "tools/gvff.py", ROOT / "tools/gvff_from_svg.py")
    return {str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs}


def generate(out, firmware_id):
    out = Path(out)
    if firmware_id == "xt20-211":
        return generate_xpp_icon(out)
    if firmware_id not in TARGETS | {SOURCE}:
        if registry.load(firmware_id).get("generation", {}).get("processor") == "X-Processor Pro":
            return {}
        raise StockInputError("Screen-cache generation is unsupported for selected firmware")
    target, stocks, rows, _ = mod_port.load_target(firmware_id)
    if target.get("firmware") != firmware_id or target.get("name") != firmware_id:
        raise StockInputError("Screen-cache target identity differs from selected firmware")
    entry = registry.load(firmware_id)
    if entry["source"]["sha256"] != target.get("firmware_sha256"):
        raise StockInputError("Screen-cache target firmware hash changed")
    inputs_before = _target_inputs(target, entry)
    proof = _proof(firmware_id)
    proof["firmware_sha256"] = entry["source"]["sha256"]
    read = stock_code.reader([(item["base"], item["data"]) for item in stocks])
    proof["bindings"] = _verified_bindings(rows, read, proof)
    _check_abi(proof)
    proof["c_abi"] = _abi(firmware_id)
    inputs_after = _target_inputs(target, entry)
    if inputs_before != inputs_after:
        raise StockInputError("Screen-cache evidence changed during generation")
    proof["inputs"] = inputs_after

    out.mkdir(parents=True, exist_ok=True)
    (out / "screen_cache_layout.generated.h").write_text(_header(proof))
    (out / "screen_cache_abi.generated.c").write_text(_abi_checks(firmware_id))
    (out / "screen_cache_layout.generated.json").write_text(
        json.dumps(proof, sort_keys=True, indent=2) + "\n")
    return inputs_after


if __name__ == "__main__":
    run_generator(generate)
