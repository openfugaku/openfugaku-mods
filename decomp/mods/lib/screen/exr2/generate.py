#!/usr/bin/env python3
"""Generate target-bound compositor ABI checks from the stock layout proof."""
import hashlib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[5]

from decomp.tools import stock_symbols
from tools import stock_facts
from decomp.tools import mod_port
from decomp.tools import stock_code
from tools import function_bounds
from tools import function_peers
from tools import firmware_registry as registry
from tools.bringup.locators import compositor_layout as layout
from tools.bringup.locators import menu_completion
from tools.bringup.locators.corpus import Corpus
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, run_generator


FUNCTIONS = (
    "display_adjust_coordinates",
    "display_apply_saved_engine0",
    "display_apply_saved_engine1",
    "display_apply_saved_state",
    "display_cancel_scheduled_request",
    "display_engine1_configuration_word",
    "display_read_output_dimensions",
    "display_schedule_request",
    "display_set_item_configuration",
    "display_set_range_enabled",
    "display_write_range_packet",
    "output_route_set_requested_level",
    "playback_post_event_41e9",
    "render_next_buffer",
    "render_stage_index",
    "vglib_lock",
    "vglib_select_surface",
    "vglib_send_parameters",
    "vglib_unlock",
    "vglib_update_display_surfaces",
)
DATA = (
    "display_context_selection",
    "display_input_bank",
    "display_runtime_bank",
    "display_saved_bank",
    "kernel0_interrupt_nesting",
    "kernel1_interrupt_nesting",
    "render_state",
    "render_surface_dimensions",
    "vglib_parameter_transitions",
)
ABI = {
    "display_runtime": {"stride": 0x58, "processing": 0x0c, "initialized": 0x54},
    "display_input": {
        "stride": 0x23c, "group_values": 0x14, "group_stride": 0x10,
        "vertical_offset": 0x34,
        "horizontal_offset": 0x38, "flags": 0x3c,
        "output_width": 0x234, "output_height": 0x238,
    },
    "display_saved": {
        "stride": 0x1a4, "group_base": 0x50, "group_stride": 0x4c,
        "enabled_mask": 0x54, "item_configuration": 0x64,
        "item_stride": 0x10, "window_enabled_mask": 0xa0,
        "window_alpha": 0xa4, "window_packet": 0xa8,
        "window_configuration": 0xb0, "window_count": 4,
        "stock_frame_geometry": 0xdc, "stock_frame_address": 0xe0,
        "stock_frame_padding": 0xe4, "stock_frame_position": 0x30,
        "stock_frame_alpha": 0xa7,
    },
    "render_state": {
        "transition_active": 0x3c, "transition_count": 0x44,
        "transitions": 0x48, "completion_status": 0x4c,
        "requested_source": 0x7c, "current_source": 0x80,
        "surfaces": 0x90, "surface_objects": 0xc0,
        "display_waiters": 0x118, "current_buffer": 0x160,
    },
    "render_surface": {
        "count": 6, "stride": 0x10, "width": 0,
        "height": 2, "buffers": [4, 8], "allocation": 0x0c,
    },
    "render_transition": {"stride": 0x0c, "action": 8},
    "display_apply": {
        "input_base": 0x14, "group_stride": 0x10,
        "saved_base": 0x50, "saved_group_stride": 0x4c,
        "row_offset": 0x0c, "window_stride": 0x10,
        "rows": 8,
    },
}


def _same(actual, expected, label):
    if actual != expected:
        raise StockInputError("Compositor " + label + " differs from the checked C ABI")


def _address(row, label):
    try:
        return int(row["other_address"], 0)
    except (KeyError, TypeError, ValueError) as error:
        raise StockInputError("Compositor binding is not located: " + label) from error


def _source_contract():
    """Prove the X70 generator input without requiring an EXR II target."""
    source = Corpus(layout.SOURCE)

    def source_pin(name):
        row = layout._source_member(source, name)
        entry = row["key"]["address"]
        return entry, layout._pin(source, entry, "Source " + name)

    display_pairs = {}
    for name in layout.DISPLAY_FUNCTIONS:
        entry, pinned = source_pin(name)
        display_pairs[name] = (entry, entry, pinned, pinned)
    render_pairs = {}
    for name in layout.RENDER_FUNCTIONS:
        if name == "render_stage_index":
            continue
        entry, pinned = source_pin(name)
        render_pairs[name] = (entry, entry, pinned, pinned)

    apply_entry, apply_pin = source_pin("display_apply_saved_state")
    display = layout._display_contexts(source, apply_entry)
    apply_fields = layout._apply_graphics_fields(source, apply_entry)
    parameter = layout._parameter_table(source, render_pairs["vglib_task"][0])
    action = parameter["action"]
    action_pin = layout._pin(source, action, "Source VGLIB update action")
    render_check = menu_completion.locate(layout.SOURCE)
    render_base = render_check["render"]["base"]
    stage_switch = menu_completion.stage_switch(source)
    dispatch = layout._dispatch_contract(
        source, render_pairs["render_dispatch_transition"][0], render_base)
    native_access = layout._render_consumer_contract(
        source, render_pairs["vglib_task"][0], action,
        render_pairs["render_manage_surface"][0],
        render_pairs["render_next_buffer"][0], render_base,
        render_check["render"]["surface_objects"])
    calls = set(layout._direct_calls(source, action))
    for name in ("render_manage_surface", "render_stage_index", "render_next_buffer"):
        entry = (render_pairs[name][0] if name in render_pairs
                 else layout._source_member(source, name)["key"]["address"])
        if entry not in calls:
            raise StockInputError("Source VGLIB action omits checked consumer: " + name)

    fields = layout._display_fields(
        source, {name: pair[0] for name, pair in display_pairs.items()})
    snapshot = layout._snapshot_fields(
        source, {name: pair[0] for name, pair in display_pairs.items()})
    dimensions_entry = layout._source_member(
        source, "vglib_get_display_dimensions")["key"]["address"]
    dimensions_pin = layout._pin(source, dimensions_entry,
                                 "Source native output-dimensions dispatcher")
    geometry = layout._native_output_geometry(source, dimensions_entry)
    surfaces = layout._surface_table(source, render_pairs["render_manage_surface"][0])
    mode_dimensions = {tuple(row) for rows in geometry["mode_dimensions"].values()
                       for row in rows}
    surface_dimensions = {(row["width"], row["height"]) for row in surfaces["records"]}
    if mode_dimensions != surface_dimensions:
        raise StockInputError("Source output modes and VGLIB surface rows differ")
    geometry["surface_dimension_set_matches"] = True
    if render_base != dispatch["render_state"]:
        raise StockInputError("Source compositor and menu-completion render bases differ")

    publication = layout._publication_proof(
        source, source, apply_entry, apply_entry, apply_pin, apply_pin)
    return dict(
        firmware_id=layout.SOURCE,
        firmware_sha256=source.entry["source"]["sha256"],
        proof_kind="checked-source-contract",
        display=dict(source=display["banks"], target=display["banks"],
                     used_fields=fields, source_sites=display["sites"],
                     target_sites=display["sites"]),
        render=dict(source_base=render_base, target_base=render_base,
                    observer_fields=render_check["render"],
                    native_contract=dict(source=native_access, target=native_access),
                    current_source=render_check["proofs"]["current_source"],
                    current_buffer=render_check["proofs"]["buffer_flip"],
                    surface_objects=render_check["proofs"]["surface_object"],
                    source_stage_switch=stage_switch, stage_switch=stage_switch,
                    source_surfaces=surfaces, target_surfaces=surfaces,
                    parameter_transition=dict(source=parameter, target=parameter,
                        source_action=action_pin, target_action=action_pin,
                        source_dispatch=dispatch, target_dispatch=dispatch)),
        publication=publication,
        snapshot_fields=snapshot,
        apply_snapshot_fields=apply_fields,
        native_output_geometry=dict(source=geometry, target=geometry,
                                    source_matches_target_maxima=True),
        proofs=dict(
            display_functions={name: dict(source=pair[2], target=pair[3])
                               for name, pair in display_pairs.items()},
            render_functions={name: dict(source=pair[2], target=pair[3])
                              for name, pair in render_pairs.items()},
            display_apply=dict(source=apply_pin, target=apply_pin),
            native_output_dimensions=dict(source=dimensions_pin, target=dimensions_pin),
            menu_completion=render_check["proofs"]),
        limits=("Static X70 source contract from complete bodies and table bytes. "
                "Logical viewport dimensions do not independently bind physical "
                "panel maxima or panel latch timing."))


def _proof(firmware_id):
    if firmware_id == layout.SOURCE:
        return _source_contract()
    if firmware_id in layout.EARLY_TARGETS:
        # The layout is located (compositor_layout_early.py), but compositor.c is
        # written for the later contexts, render state and surface table.
        raise StockInputError("Compositor library has no implementation of the early VGLIB layout")
    if firmware_id not in layout.TARGETS:
        raise StockInputError("Compositor layout is unsupported for selected firmware")
    try:
        proof = layout.locate(firmware_id)
        proof["proof_kind"] = "checked-target-layout"
        return proof
    except (ValueError, KeyError, IndexError) as error:
        raise StockInputError("Compositor stock layout proof is unavailable: " + str(error)) from error


def _function_body(row, read, name):
    try:
        ranges = json.loads(row.get("other_ranges", ""))
    except (TypeError, json.JSONDecodeError) as error:
        raise StockInputError("Compositor function has no complete mapped body: " + name) from error
    address = _address(row, name)
    if (row.get("kind") != "function" or not ranges
            or any(type(span) is not list or len(span) != 2
                   or type(span[0]) is not int or type(span[1]) is not int
                   or span[0] % 4 or span[1] <= span[0] or (span[1] - span[0]) % 4
                   for span in ranges)
            or ranges[0][0] != address):
        raise StockInputError("Compositor function mapping lacks a complete body: " + name)
    digest = stock_code.range_hash(read, ranges)
    pinned = row.get("other_sha256")
    if pinned and digest != pinned:
        raise StockInputError("Compositor mapped function bytes changed: " + name)
    return dict(ranges=ranges, sha256=digest)


def _verified_bindings(firmware_id, rows, read, proof):
    target_display = proof["display"]["target"]
    render = proof["render"]
    expected_functions = {
        "display_adjust_coordinates": proof["proofs"]["display_functions"]["display_adjust_coordinates"]["target"]["entry"],
        "display_apply_saved_state": proof["proofs"]["display_apply"]["target"]["entry"],
        "display_read_output_dimensions": proof["proofs"]["display_functions"]["display_read_output_dimensions"]["target"]["entry"],
        "display_set_item_configuration": proof["proofs"]["display_functions"]["display_set_item_configuration"]["target"]["entry"],
        "display_set_range_enabled": proof["proofs"]["display_functions"]["display_set_range_enabled"]["target"]["entry"],
        "display_write_range_packet": proof["proofs"]["display_functions"]["display_write_range_packet"]["target"]["entry"],
        "render_next_buffer": proof["proofs"]["render_functions"]["render_next_buffer"]["target"]["entry"],
        "render_stage_index": render["stage_switch"]["address"],
        "vglib_update_display_surfaces": render["parameter_transition"]["target_action"]["entry"],
    }
    expected_data = {
        "display_input_bank": target_display["input"]["base"],
        "display_runtime_bank": target_display["runtime"]["base"],
        "display_saved_bank": target_display["saved"]["base"],
        "render_state": render["target_base"],
        "render_surface_dimensions": render["target_surfaces"]["address"],
        "vglib_parameter_transitions": render["parameter_transition"]["target"]["address"],
    }
    bindings = {}
    for name in FUNCTIONS + DATA:
        row = rows.get(name)
        expected_kind = "function" if name in FUNCTIONS else "data"
        if row is None:
            raise StockInputError("Compositor target map lacks required symbol: " + name)
        if row.get("kind") != expected_kind:
            raise StockInputError("Compositor target symbol has the wrong kind: " + name)
        address = _address(row, name)
        if name in expected_functions and address != expected_functions[name]:
            raise StockInputError("Compositor function binding differs from stock proof: " + name)
        if name in expected_data and address != expected_data[name]:
            raise StockInputError("Compositor data binding differs from stock proof: " + name)
        unit = row.get("other_unit", "main")
        if name in expected_functions or name in expected_data:
            if unit != "main":
                raise StockInputError("Compositor ABI symbol is not in the main stock unit: " + name)
        binding = dict(kind=expected_kind, unit=unit, address=address,
                       source="target-symbol-map")
        if expected_kind == "function":
            body = _function_body(row, read, name)
            pin = _function_proof(name, proof)
            if pin is not None:
                if address != pin.get("entry", pin.get("address")):
                    raise StockInputError("Compositor function address differs from body proof: " + name)
                if pin.get("ranges") is not None:
                    if body["ranges"] != pin["ranges"] or body["sha256"] != pin["sha256"]:
                        raise StockInputError("Compositor function body differs from proof: " + name)
                else:
                    proof_start, proof_end = pin["address"], pin["address"] + pin["size"]
                    if stock_code.range_hash(read, [[proof_start, proof_end]]) != pin["sha256"]:
                        raise StockInputError("Compositor function proof bytes changed: " + name)
                binding["proof"] = pin
            binding["body"] = body
        bindings[name] = binding
    if bindings["display_read_output_dimensions"]["address"] != expected_functions["display_read_output_dimensions"]:
        raise StockInputError("Compositor output-dimensions helper binding differs from proof")
    if firmware_id == layout.SOURCE:
        for name, expected in expected_functions.items():
            if bindings[name]["address"] != expected:
                raise StockInputError("X70 compositor source binding differs from proof: " + name)
        for name, expected in expected_data.items():
            if bindings[name]["address"] != expected:
                raise StockInputError("X70 compositor source data binding differs from proof: " + name)
    return bindings


def _function_proof(name, proof):
    if name in proof["proofs"]["display_functions"]:
        return proof["proofs"]["display_functions"][name]["target"]
    if name == "display_apply_saved_state":
        return proof["proofs"]["display_apply"]["target"]
    if name == "render_next_buffer":
        return proof["proofs"]["render_functions"][name]["target"]
    if name == "render_stage_index":
        return proof["render"]["stage_switch"]
    if name == "vglib_update_display_surfaces":
        return proof["render"]["parameter_transition"]["target_action"]
    return None


def _check_abi(proof):
    display = proof["display"]["target"]
    _same({key: value for key, value in
           {"stride": display["runtime"]["stride"], **display["runtime"]["fields"]}.items()
           if key in ("stride", "processing", "initialized")},
          {key: ABI["display_runtime"][key]
           for key in ("stride", "processing", "initialized")}, "display runtime")
    _same({key: value for key, value in
           {"stride": display["input"]["stride"], **display["input"]["fields"]}.items()
           if key in ("stride", "group_values", "vertical_offset", "horizontal_offset", "flags")},
          {key: ABI["display_input"][key]
           for key in ("stride", "group_values", "vertical_offset", "horizontal_offset", "flags")},
          "display input")
    _same({key: value for key, value in
           {"stride": display["saved"]["stride"], **display["saved"]["fields"]}.items()
           if key in ("stride", "group_base", "group_stride", "enabled_mask",
                      "item_configuration", "item_stride")},
          {key: ABI["display_saved"][key]
           for key in ("stride", "group_base", "group_stride", "enabled_mask",
                       "item_configuration", "item_stride")}, "display saved")
    _same(proof["display"]["used_fields"], {
        "saved_group_base": ABI["display_saved"]["group_base"],
        "saved_group_stride": ABI["display_saved"]["group_stride"],
        "saved_item_configuration": ABI["display_saved"]["item_configuration"],
        "item_stride": ABI["display_saved"]["item_stride"],
        "saved_enabled_mask": ABI["display_saved"]["enabled_mask"],
        "input_group_values": ABI["display_input"]["group_values"],
        "input_group_stride": ABI["display_input"]["group_stride"],
        "input_enabled_mask": 4,
        "input_flags": ABI["display_input"]["flags"],
        "vertical_offset": ABI["display_input"]["vertical_offset"],
        "horizontal_offset": ABI["display_input"]["horizontal_offset"],
        "runtime_processing": ABI["display_runtime"]["processing"],
        "runtime_initialized": ABI["display_runtime"]["initialized"],
    }, "display used fields")

    snapshot = proof["snapshot_fields"]
    _same(snapshot["saved_graphics_group"], dict(base=0x50, group_stride=0x4c, size=0x98),
          "saved graphics group")
    _same(snapshot["saved_graphics_header_bytes"], [2, 3, 8, 9], "graphics header")
    _same(snapshot["saved_window"], {
        "enabled_mask": 0xa0, "alpha_base": 0xa4, "packet_base": 0xa8,
        "configuration_base": 0xb0, "item_count": 4, "item_stride": 0x10,
        "stock_frame_geometry": 0xdc, "stock_frame_address": 0xe0,
        "stock_frame_padding": 0xe4, "stock_frame_position": 0x30,
        "stock_frame_alpha": 0xa7,
    }, "saved window fields")
    _same(snapshot["input"], dict(group_values=0x14, group_stride=0x10, flags=0x3c),
          "snapshot input fields")
    geometry = snapshot["output_geometry"]
    _same({key: geometry[key] for key in ("width", "height", "preset_width_store_count",
                                          "preset_height_store_count")},
          {"width": 0x234, "height": 0x238,
           "preset_width_store_count": layout.EXPECTED_PRESET_DIMENSION_STORES[proof["firmware_id"]],
           "preset_height_store_count": layout.EXPECTED_PRESET_DIMENSION_STORES[proof["firmware_id"]]},
          "output geometry fields")
    _same(proof["apply_snapshot_fields"]["position_copy"], {
        "input_base": 0x14, "group_stride": 0x10, "saved_base": 0x50,
        "saved_group_stride": 0x4c, "row_offset": 0x0c,
        "window_stride": 0x10, "rows": 8,
    }, "display apply position fields")

    render = proof["render"]
    proven_render_fields = {
        "base": render["target_base"],
        "transition_active": ABI["render_state"]["transition_active"],
        "current_source": ABI["render_state"]["current_source"],
        "current_buffer": ABI["render_state"]["current_buffer"],
        "surface_objects": ABI["render_state"]["surface_objects"],
        "object_buffer": 0x1c,
    }
    _same(render["observer_fields"], proven_render_fields, "render state fields")
    native = render["native_contract"]
    expected_native = {
        "requested_source": 0x7c, "current_source": 0x80,
        "surfaces": 0x90, "surface_stage_stride": 8,
        "surface_buffer_stride": 4, "surface_objects": 0xc0,
        "display_waiters": 0x118, "completion_status": 0x4c,
        "waiter_count": 6,
        "offscreen_excluded_sources": [8, 10],
    }
    for side in ("source", "target"):
        contract = native[side]
        _same({key: contract[key] for key in expected_native},
              expected_native, side + " native render-state consumer fields")
    _same({key: native["source"][key] for key in expected_native},
          {key: native["target"][key] for key in expected_native},
          "source and target render-state consumer fields")
    _same(render["offscreen_source_policy"]["excluded_sources"], [8, 10],
          "offscreen source-mode exclusion")
    surface_table = render["target_surfaces"]
    _same({"count": surface_table["count"], "stride": surface_table["stride"],
           **surface_table["fields"]}, ABI["render_surface"], "surface record fields")
    _same({key: render["parameter_transition"]["target"][key]
           for key in ("action_slot", "record_stride")},
          {"action_slot": ABI["render_transition"]["action"],
           "record_stride": ABI["render_transition"]["stride"]}, "transition record")
    dispatch = render["parameter_transition"]["target_dispatch"]
    _same({"transition_count": dispatch["transition_count_offset"],
           "transitions": dispatch["transition_table_offset"],
           "render_state": dispatch["render_state"]},
          {"transition_count": ABI["render_state"]["transition_count"],
           "transitions": ABI["render_state"]["transitions"],
           "render_state": render["target_base"]}, "native transition dispatch")
    _same(proof["apply_snapshot_fields"]["position_copy"], ABI["display_apply"],
          "display position-copy ABI")


def _hex(value):
    return f"0x{value:08x}"


def _header(firmware_id, proof):
    _check_abi(proof)
    display = proof["display"]["target"]
    render = proof["render"]
    geometry = proof["native_output_geometry"]["target"]["maximum_viewport"]
    macros = {
        "FIRMWARE_ID": f'"{firmware_id}"',
        "FIRMWARE_SHA256": f'"{proof["firmware_sha256"]}"',
        "DISPLAY_RUNTIME_BANK": _hex(display["runtime"]["base"]),
        "DISPLAY_INPUT_BANK": _hex(display["input"]["base"]),
        "DISPLAY_SAVED_BANK": _hex(display["saved"]["base"]),
        "RENDER_STATE": _hex(render["target_base"]),
        "RENDER_SURFACE_DIMENSIONS": _hex(render["target_surfaces"]["address"]),
        "VGLIB_PARAMETER_TRANSITIONS": _hex(render["parameter_transition"]["target"]["address"]),
        "OUTPUT_VIEWPORT_WIDTH": str(geometry["width"]),
        "OUTPUT_VIEWPORT_HEIGHT": str(geometry["height"]),
    }
    for group, fields in ABI.items():
        for field, value in fields.items():
            if isinstance(value, int):
                macros[f"{group.upper()}_{field.upper()}"] = _hex(value)
    lines = ["/* Generated by compositor/generate.py; do not edit. */",
             "#ifndef COMPOSITOR_LAYOUT_GENERATED_H",
             "#define COMPOSITOR_LAYOUT_GENERATED_H"]
    lines.extend(f"#define X70_COMPOSITOR_{name} {value}" for name, value in macros.items())
    lines.extend(["", "#endif", ""])
    return "\n".join(lines)


def _abi_checks():
    checks = [
        ("InputSize", "sizeof(struct DisplayInputContext)", "DISPLAY_INPUT_STRIDE"),
        ("RuntimeSize", "sizeof(struct DisplayRuntimeContext)", "DISPLAY_RUNTIME_STRIDE"),
        ("SavedSize", "sizeof(struct DisplaySavedContext)", "DISPLAY_SAVED_STRIDE"),
    ]
    field_checks = [
        ("InputGroupValues", "struct DisplayInputContext", "group_values", "DISPLAY_INPUT_GROUP_VALUES"),
        ("InputVerticalOffset", "struct DisplayInputContext", "vertical_offset", "DISPLAY_INPUT_VERTICAL_OFFSET"),
        ("InputHorizontalOffset", "struct DisplayInputContext", "horizontal_offset", "DISPLAY_INPUT_HORIZONTAL_OFFSET"),
        ("InputFlags", "struct DisplayInputContext", "flags", "DISPLAY_INPUT_FLAGS"),
        ("InputOutputWidth", "struct DisplayInputContext", "output_width", "DISPLAY_INPUT_OUTPUT_WIDTH"),
        ("InputOutputHeight", "struct DisplayInputContext", "output_height", "DISPLAY_INPUT_OUTPUT_HEIGHT"),
        ("RuntimeProcessing", "struct DisplayRuntimeContext", "processing", "DISPLAY_RUNTIME_PROCESSING"),
        ("RuntimeInitialized", "struct DisplayRuntimeContext", "initialized", "DISPLAY_RUNTIME_INITIALIZED"),
        ("SavedGroups", "struct DisplaySavedContext", "groups", "DISPLAY_SAVED_GROUP_BASE"),
        ("RenderTransitionActive", "struct RenderState", "transition_active", "RENDER_STATE_TRANSITION_ACTIVE"),
        ("RenderTransitionCount", "struct RenderState", "transition_count", "RENDER_STATE_TRANSITION_COUNT"),
        ("RenderTransitions", "struct RenderState", "transitions", "RENDER_STATE_TRANSITIONS"),
        ("RenderCompletionStatus", "struct RenderState", "completion_status", "RENDER_STATE_COMPLETION_STATUS"),
        ("RenderRequestedSource", "struct RenderState", "requested_source", "RENDER_STATE_REQUESTED_SOURCE"),
        ("RenderCurrentSource", "struct RenderState", "current_source", "RENDER_STATE_CURRENT_SOURCE"),
        ("RenderSurfaces", "struct RenderState", "surfaces", "RENDER_STATE_SURFACES"),
        ("RenderSurfaceObjects", "struct RenderState", "surface_objects", "RENDER_STATE_SURFACE_OBJECTS"),
        ("RenderDisplayWaiters", "struct RenderState", "display_waiters", "RENDER_STATE_DISPLAY_WAITERS"),
        ("RenderCurrentBuffer", "struct RenderState", "current_buffer", "RENDER_STATE_CURRENT_BUFFER"),
        ("TransitionAction", "struct RenderTransition", "action", "RENDER_TRANSITION_ACTION"),
    ]
    lines = ["/* Generated target ABI checks; proof data is in the paired JSON. */",
             '#include <stddef.h>',
             '#include "drivers/display/display_input_state.h"',
             '#include "drivers/display/display_state.h"',
             '#include "graphics/openvg/vglib/render_state.h"',
             '#include "compositor_layout.generated.h"',
             "#define COMPOSITOR_ABI_CHECK(name, condition) \\",
             "    typedef char compositor_abi_check_##name[(condition) ? 1 : -1]"]
    for name, expression, macro in checks:
        lines.append(f"COMPOSITOR_ABI_CHECK({name}, {expression} == X70_COMPOSITOR_{macro});")
    for label, struct_name, field, macro in field_checks:
        lines.append(f"COMPOSITOR_ABI_CHECK({label}, offsetof({struct_name}, {field}) == "
                     f"X70_COMPOSITOR_{macro});")
    lines.extend([
        "struct CompositorGeneratedSurface { unsigned short width, height; "
        "unsigned int buffers[2]; void *allocation; };",
        "COMPOSITOR_ABI_CHECK(SurfaceSize, sizeof(struct CompositorGeneratedSurface) == 0x10);",
        "COMPOSITOR_ABI_CHECK(SurfaceWidth, offsetof(struct CompositorGeneratedSurface, width) == X70_COMPOSITOR_RENDER_SURFACE_WIDTH);",
        "COMPOSITOR_ABI_CHECK(SurfaceHeight, offsetof(struct CompositorGeneratedSurface, height) == X70_COMPOSITOR_RENDER_SURFACE_HEIGHT);",
        "COMPOSITOR_ABI_CHECK(SurfaceBuffers, offsetof(struct CompositorGeneratedSurface, buffers) == 4);",
        "COMPOSITOR_ABI_CHECK(SurfaceAllocation, offsetof(struct CompositorGeneratedSurface, allocation) == 0x0c);",
        "COMPOSITOR_ABI_CHECK(SavedSnapshotExtent, offsetof(struct DisplaySavedContext, active) >= X70_COMPOSITOR_DISPLAY_SAVED_STOCK_FRAME_PADDING + 4);",
        "COMPOSITOR_ABI_CHECK(TransitionSize, sizeof(struct RenderTransition) == 0x0c);",
        "#undef COMPOSITOR_ABI_CHECK",
        "",
    ])
    return "\n".join(lines)


def _logical_input(path):
    path = Path(path).absolute()
    if path.is_relative_to(ROOT):
        relative = path.relative_to(ROOT)
    else:
        resolved = path.resolve()
        try:
            relative = Path(".tools") / resolved.relative_to((ROOT / ".tools").resolve())
        except ValueError as error:
            raise StockInputError("Compositor proof input is outside the workspace") from error
    logical = ROOT / relative
    if logical.resolve() != path.resolve():
        raise StockInputError("Compositor proof input differs from its workspace path")
    return relative, logical


def _include(inputs, path):
    relative, logical = _logical_input(path)
    inputs[str(relative)] = hashlib.sha256(logical.read_bytes()).hexdigest()


def _offscreen_source_policy(source=None):
    if source is None:
        source = (ROOT / "decomp/mods/lib/screen/exr2/compositor.c").read_text()
    signature = "static int render_offscreen(void)"
    start = source.find(signature)
    if start < 0:
        raise StockInputError("Compositor offscreen source policy function is missing")
    opening = source.find("{", start + len(signature))
    if opening < 0:
        raise StockInputError("Compositor offscreen source policy body is missing")
    depth = 0
    closing = None
    for index in range(opening, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                closing = index + 1
                break
    if closing is None:
        raise StockInputError("Compositor offscreen source policy body is incomplete")
    body = source[opening:closing]
    guard = re.compile(
        r"if\s*\(\s*source\s*==\s*render_state\.requested_source\s*"
        r"&&\s*source\s*!=\s*8\s*&&\s*source\s*!=\s*10\s*\)")
    if len(guard.findall(body)) != 1:
        raise StockInputError("Compositor offscreen path no longer excludes live-view sources")
    return dict(excluded_sources=[8, 10],
                guard_sha256=hashlib.sha256(body.encode()).hexdigest())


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
    _include_firmware_inputs(inputs, entry, units)
    source_entry = registry.load(layout.SOURCE)
    _include_firmware_inputs(inputs, source_entry,
                             set(registry.unit_names(source_entry)) | {"main"})
    dependency_paths = [
        ROOT / "decomp/mods/lib/screen/exr2/assets.json",
        ROOT / "decomp/mods/lib/screen/exr2/generate.py",
        ROOT / "decomp/mods/lib/screen/exr2/compositor.c",
        ROOT / "decomp/mods/lib/screen/exr2/graphics_publication.c",
        ROOT / "decomp/mods/lib/screen/include/x70_compositor.h",
        ROOT / "decomp/tools/mod.py",
        ROOT / "decomp/tools/mod_port.py",
        ROOT / "decomp/tools/mod_symbols.py", ROOT / "decomp/tools/stock_code.py",
        ROOT / "decomp/tools/build.py",
        ROOT / "decomp/mods/lib/resources/stock_choice_inputs.py",
        ROOT / "tools/firmware_registry.py",
        ROOT / "tools/corpus.py",
        ROOT / "tools/bringup/locators/compositor_layout.py",
        ROOT / "tools/bringup/locators/menu_completion.py",
        ROOT / "tools/bringup/locators/corpus.py",
        ROOT / "tools/bringup/locators/firmware_image.py",
        ROOT / "tools/bringup/locators/instruction_contract.py",
        ROOT / "tools/bringup/locators/kernel_data.py",
    ]
    for path in dependency_paths:
        _include(inputs, path)
    return inputs


def generate(out, firmware_id):
    out = Path(out)
    target, stocks, rows, _ = mod_port.load_target(firmware_id)
    if target.get("firmware") != firmware_id:
        raise StockInputError("Compositor target identity differs from selected firmware")
    entry = registry.load(firmware_id)
    if entry["source"]["sha256"] != target.get("firmware_sha256"):
        raise StockInputError("Compositor target firmware hash changed")
    proof = _proof(firmware_id)
    proof["render"]["offscreen_source_policy"] = _offscreen_source_policy()
    read = stock_code.reader([(item["base"], item["data"]) for item in stocks])
    bindings = _verified_bindings(firmware_id, rows, read, proof)
    _check_abi(proof)
    proof["bindings"] = bindings
    proof["c_abi"] = ABI
    proof["output_dimensions"] = {
        "kind": "native-logical-viewport",
        **proof["native_output_geometry"]["target"]["maximum_viewport"],
        "physical_panel_maximum": None,
    }

    out.mkdir(parents=True, exist_ok=True)
    (out / "compositor_layout.generated.h").write_text(_header(firmware_id, proof))
    (out / "compositor_abi.generated.c").write_text(_abi_checks())
    (out / "compositor_layout.generated.json").write_text(
        json.dumps(proof, sort_keys=True, indent=2) + "\n")
    inputs = _target_inputs(target, entry)
    return inputs


if __name__ == "__main__":
    run_generator(generate)
