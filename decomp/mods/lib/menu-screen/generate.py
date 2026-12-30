#!/usr/bin/env python3
"""Generate the stock row extent for the selected SCREEN SET-UP menu."""
import hashlib
import json
import os
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[4]

from decomp.tools import stock_symbols
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs, run_generator
from tools import firmware_registry as registry


SOURCE = "x70-110"
TARGETS = {SOURCE, "xe2-411", "xe2s-111", "x30-103", "x100t-111"}
STOCK_SYMBOLS = ("ui_screen_setup_node", "ui_screen_setup_children",
                 "ui_screen_setup_records")
NODE_FIELDS = {
    "menu_id": 0, "type_code": 4, "setting_id": 8, "rows_per_page": 12,
    "flags_word": 16, "parent_pointer": 20, "item_array": 24,
    "handlers_pointer": 28,
}
MAX_ROWS = 1024


def _node_layout(tree):
    """Take the descriptor from the checked menu tree, not one body's ABI."""
    descriptor = tree.get("descriptor")
    if not isinstance(descriptor, dict):
        raise StockInputError("checked menu descriptor is unavailable")
    try:
        size = descriptor["size"]
        fields = descriptor["fields"]
        children = descriptor["children_offset"]
        records = descriptor["records_offset"]
        child_bytes = descriptor["child_bytes"]
        record_bytes = descriptor["record_bytes"]
        end_key = descriptor["end_key"]
    except (KeyError, TypeError) as error:
        raise StockInputError("checked menu descriptor is incomplete") from error
    if (type(size) is not int or size % 4 or size < 20
            or child_bytes != 8 or record_bytes != 32
            or end_key != 0x7ffffffe
            or not 0 < children < size or not 0 < records < size
            or fields.get("item_array") != children
            or fields.get("handlers_pointer") != records
            or fields.get("menu_id") != 0 or fields.get("type_code") != 4
            or fields.get("setting_id") != 8 or fields.get("rows_per_page") != 12
            or fields.get("flags_word") != 16 or "parent_pointer" not in fields):
        raise StockInputError("checked menu descriptor is unsupported")
    return dict(size=size, fields=fields, children_offset=children,
                records_offset=records, child_bytes=child_bytes,
                record_bytes=record_bytes, end_key=end_key)


def _same(actual, expected, label):
    if actual != expected:
        raise StockInputError("Menu screen " + label + " differs from checked stock bytes")


def _mapped_symbol(firmware, name):
    row = firmware.rows.get(name)
    if row is None:
        raise StockInputError(f"{firmware.firmware_id}: ordinary symbol map lacks {name}")
    if row.get("kind") != "data":
        raise StockInputError(f"{firmware.firmware_id}: menu screen symbol is not data: {name}")
    if row.get("other_unit", "main") != "main":
        raise StockInputError(f"{firmware.firmware_id}: menu screen symbol is not in main: {name}")
    try:
        address = int(row["other_address"], 0)
    except (KeyError, TypeError, ValueError) as error:
        raise StockInputError(f"{firmware.firmware_id}: ordinary symbol map does not locate {name}") from error
    if not 0 < address < 1 << 32 or address & 3:
        raise StockInputError(f"{firmware.firmware_id}: ordinary symbol address is invalid: {name}")
    return row, address


def _symbol_binding(firmware, name):
    row, address = _mapped_symbol(firmware, name)
    try:
        source_address = int(row["x70_address"], 0)
    except (KeyError, TypeError, ValueError) as error:
        raise StockInputError(f"{firmware.firmware_id}: source address is missing for {name}") from error
    return dict(address=address, unit=row.get("other_unit", "main"),
                tier=row.get("tier"), source_address=source_address)


def _read_menu_roots(firmware):
    try:
        roots = firmware.fact("menu_roots")
        tree = firmware.fact("menu_tree")
    except (KeyError, TypeError) as error:
        raise StockInputError(f"{firmware.firmware_id}: checked menu roots/tree are unavailable") from error
    if (roots.get("unit") != "main" or tree.get("roots_address") != roots.get("roots_address")
            or tree.get("root_count") != roots.get("root_count")
            or not roots.get("role_names_resolved")):
        raise StockInputError(f"{firmware.firmware_id}: checked menu root identity is inconsistent")
    if type(roots.get("root_count")) is not int or not 1 <= roots["root_count"] <= 4096:
        raise StockInputError(f"{firmware.firmware_id}: checked menu root count is invalid")
    layout = _node_layout(tree)
    if (roots.get("children_offset") != layout["children_offset"]
            or roots.get("child_bytes") != layout["child_bytes"]):
        raise StockInputError(f"{firmware.firmware_id}: checked menu root layout is unsupported")
    if roots.get("roles", {}).get("setup") is None:
        raise StockInputError(f"{firmware.firmware_id}: SETUP root role is unavailable")
    return roots, tree


def _decode_node(firmware, address, descriptor, *, expected=None):
    try:
        raw = firmware.read(address, descriptor["size"])
    except (ValueError, KeyError) as error:
        raise StockInputError(f"{firmware.firmware_id}: menu node is not mapped at {address:#x}") from error
    words = struct.unpack(f"<{descriptor['size']//4}I", raw)
    fields = {name: words[offset // 4] for name, offset in descriptor["fields"].items()}
    if expected is not None:
        checks = {
            "menu_id": expected.get("node_index"),
            "type_code": expected.get("kind"),
            "setting_id": expected.get("setting"),
            "rows_per_page": expected.get("rows_per_page"),
            "parent_pointer": expected.get("parent"),
            "item_array": expected.get("children"),
            "handlers_pointer": expected.get("records"),
        }
        for name, value in checks.items():
            _same(fields[name], value, f"{name} for menu node {address:#x}")
    return fields, hashlib.sha256(raw).hexdigest()


def _children(firmware, address, descriptor, expected_count=None):
    rows = []
    keys = set()
    for index in range(MAX_ROWS + 1):
        try:
            key, child = struct.unpack("<II", firmware.read(
                address + index * descriptor["child_bytes"], descriptor["child_bytes"]))
        except (ValueError, KeyError) as error:
            raise StockInputError(f"{firmware.firmware_id}: menu child table is truncated") from error
        if (key, child) == (descriptor["end_key"], 0):
            if expected_count is not None:
                _same(index, expected_count, "menu row count")
            return rows, index + 1
        # A stock row may be a placeholder with no child node; only the
        # terminator pair ends the table.
        if index == MAX_ROWS or key in keys or (child and child & 3):
            raise StockInputError(f"{firmware.firmware_id}: menu child table is unbounded or ambiguous")
        keys.add(key)
        rows.append(dict(index=index, key=key, child=child))
    raise StockInputError(f"{firmware.firmware_id}: menu child table lacks a terminator")


def _table_hash(firmware, address, size, label):
    try:
        return hashlib.sha256(firmware.read(address, size)).hexdigest()
    except (ValueError, KeyError) as error:
        raise StockInputError(f"{firmware.firmware_id}: {label} table is not mapped") from error


def _stock_node(firmware, root_index, root_facts, descriptor, symbols):
    node_symbol, children_symbol, records_symbol = symbols
    _, mapped_node = _mapped_symbol(firmware, node_symbol)
    _, mapped_children = _mapped_symbol(firmware, children_symbol)
    _, mapped_records = _mapped_symbol(firmware, records_symbol)

    root_table = firmware.fact("menu_roots")
    root_address = root_table["roots_address"]
    root_count = root_table["root_count"]
    if type(root_index) is not int or not 0 <= root_index < root_count:
        raise StockInputError(f"{firmware.firmware_id}: SETUP root index is out of bounds")
    root_pointer = firmware.word(root_address + root_index * 4)
    _same(root_pointer, root_facts["address"], "SETUP root pointer")
    root_fields, root_node_hash = _decode_node(
        firmware, root_pointer, descriptor, expected=root_facts)
    if root_fields["menu_id"] != root_index:
        raise StockInputError(f"{firmware.firmware_id}: SETUP root table index and node ID differ")
    root_rows, root_extent = _children(firmware, root_fields["item_array"], descriptor,
                                       root_facts["row_count"])
    _same(root_node_hash, root_facts["node_sha256"], "SETUP root node hash")
    _same(_table_hash(firmware, root_fields["item_array"], root_extent * descriptor["child_bytes"],
                      "SETUP root children"), root_facts["children_sha256"],
          "SETUP root children hash")
    _same(_table_hash(firmware, root_fields["handlers_pointer"],
                      root_facts["row_count"] * descriptor["record_bytes"],
                      "SETUP root records"), root_facts["records_sha256"],
          "SETUP root records hash")

    matching = [row for row in root_rows if row["child"] == mapped_node]
    if len(matching) != 1:
        raise StockInputError(f"{firmware.firmware_id}: mapped {node_symbol} is not one unique SETUP child")
    selected = matching[0]
    record_address = root_fields["handlers_pointer"] + selected["index"] * descriptor["record_bytes"]
    record_id, = struct.unpack("<I", firmware.read(record_address, 4))

    node_fields, node_hash = _decode_node(firmware, mapped_node, descriptor)
    if node_fields["parent_pointer"] != root_pointer:
        raise StockInputError(f"{firmware.firmware_id}: mapped SCREEN SET-UP node has another parent")
    _same(node_fields["item_array"], mapped_children, "mapped SCREEN SET-UP children")
    _same(node_fields["handlers_pointer"], mapped_records, "mapped SCREEN SET-UP records")
    child_rows, child_extent = _children(firmware, mapped_children, descriptor)
    record_size = len(child_rows) * descriptor["record_bytes"]
    if not child_rows:
        raise StockInputError(f"{firmware.firmware_id}: SCREEN SET-UP has no stock rows")
    children_hash = _table_hash(firmware, mapped_children, child_extent * descriptor["child_bytes"],
                                "SCREEN SET-UP children")
    records_hash = _table_hash(firmware, mapped_records, record_size, "SCREEN SET-UP records")
    for row in child_rows:
        row["record_address"] = mapped_records + row["index"] * descriptor["record_bytes"]

    return dict(
        root=dict(index=root_index, address=root_pointer, fields=root_fields,
                  node_sha256=root_node_hash,
                  children=dict(address=root_fields["item_array"],
                                size=root_extent * descriptor["child_bytes"],
                                sha256=_table_hash(firmware, root_fields["item_array"],
                                                   root_extent * descriptor["child_bytes"],
                                                   "SETUP root children")),
                  records=dict(address=root_fields["handlers_pointer"],
                               size=root_facts["row_count"] * descriptor["record_bytes"],
                               sha256=root_facts["records_sha256"]),
                  row_count=root_facts["row_count"]),
        path=dict(parent_role="setup", parent_root_index=root_index,
                  child_key=selected["key"], child_index=selected["index"],
                  record_address=record_address, record_word0=record_id),
        node=dict(address=mapped_node, fields=node_fields, sha256=node_hash,
                  children_address=mapped_children, children_size=child_extent * descriptor["child_bytes"],
                  children_sha256=children_hash,
                  records_address=mapped_records, records_size=record_size,
                  records_sha256=records_hash, row_count=len(child_rows), rows=child_rows),
        bindings={name: _symbol_binding(firmware, name) for name in symbols},
    )


def _checked_contract(source, selected):
    source_roots, source_tree = _read_menu_roots(source)
    target_roots, target_tree = _read_menu_roots(selected)
    source_index = source_roots["roles"]["setup"]
    target_index = target_roots["roles"]["setup"]
    source_root_facts = source_tree["nodes"].get(str(source_index))
    target_root_facts = target_tree["nodes"].get(str(target_index))
    if source_root_facts is None or target_root_facts is None:
        raise StockInputError("Menu screen SETUP root descriptor is missing")
    source_contract = _stock_node(source, source_index, source_root_facts,
                                  source_tree["descriptor"], STOCK_SYMBOLS)
    if selected is source:
        target_contract = source_contract
    else:
        target_contract = _stock_node(selected, target_index, target_root_facts,
                                      target_tree["descriptor"], STOCK_SYMBOLS)

    # The row key and parent record word are menu arrangements, not the page
    # identity; each body's values stay in the proof for review.
    # Enum ordinals, setting IDs and page flags are body-specific; both
    # contracts keep them in the proof. The ordinary symbol map already ties
    # the two ui_screen_setup_node objects together.
    for name in STOCK_SYMBOLS:
        source_row = source.rows.get(name)
        selected_row = selected.rows.get(name)
        if source_row is None or selected_row is None:
            raise StockInputError(f"{selected.firmware_id}: ordinary symbol map lacks {name}")
        try:
            source_address = int(source_row["other_address"], 0)
            selected_source_address = int(selected_row["x70_address"], 0)
        except (KeyError, TypeError, ValueError) as error:
            raise StockInputError(f"{selected.firmware_id}: source binding is missing for {name}") from error
        _same(selected_source_address, source_address, "X70 source symbol mapping for " + name)
        _same(selected_row.get("kind"), "data", "ordinary symbol-map kind for " + name)
        _same(selected_row.get("other_unit", "main"), "main", "ordinary symbol-map unit for " + name)

    return dict(
        firmware_id=selected.firmware_id,
        firmware_sha256=selected.entry["source"]["sha256"],
        proof_kind="checked-stock-menu-tree",
        semantic_role="ui_screen_setup_node",
        source_firmware_id=source.firmware_id,
        source_firmware_sha256=source.entry["source"]["sha256"],
        descriptor=target_tree["descriptor"],
        source=source_contract,
        target=target_contract,
        stock_rows=target_contract["node"]["row_count"],
        limits=("Static checked menu-tree bytes and ordinary symbol-map agreement. "
                "No execution or presentation claim."),
    )


def _workspace_input(path):
    """Identify the workspace path without resolving captured dependency links."""
    root = Path(os.path.abspath(ROOT))
    path = Path(os.path.abspath(root / path))
    try:
        relative = path.relative_to(root)
    except ValueError as error:
        raise StockInputError("Menu screen mapped firmware input is outside the workspace") from error
    return path, str(relative)


def _mapped_section_input(firmware, section):
    """Verify that a mapped file is exactly the section proved from memory."""
    relative = section.get("file")
    if not isinstance(relative, str):
        raise StockInputError(f"{firmware.firmware_id}: mapped main section has no file")
    path, relative = _workspace_input(relative)
    try:
        raw = path.read_bytes()
    except OSError as error:
        raise StockInputError(f"{firmware.firmware_id}: mapped main section is unavailable") from error

    size = section.get("size")
    expected = section.get("sha256")
    if type(size) is not int or size < 0 or len(raw) != size:
        raise StockInputError(f"{firmware.firmware_id}: mapped main section size differs from its manifest")
    digest = hashlib.sha256(raw).hexdigest()
    if not isinstance(expected, str) or digest != expected:
        raise StockInputError(f"{firmware.firmware_id}: mapped main section hash differs from its manifest")

    address = section.get("address")
    matches = [data for base, data in firmware.spans if base == address]
    if len(matches) != 1 or matches[0] != raw:
        raise StockInputError(f"{firmware.firmware_id}: mapped main section differs from proof bytes")
    return relative, digest


def _input_hashes(source, selected):
    inputs = {}
    for firmware in dict.fromkeys((source, selected)):
        for relative, expected in firmware.inputs.items():
            path, workspace_relative = _workspace_input(relative)
            try:
                digest = hashlib.sha256(path.read_bytes()).hexdigest()
            except OSError as error:
                raise StockInputError(f"{firmware.firmware_id}: declared generator input is unavailable: {relative}") from error
            if digest != expected:
                raise StockInputError(f"{firmware.firmware_id}: declared generator input changed before proof: {relative}")
            previous = inputs.setdefault(workspace_relative, digest)
            if previous != digest:
                raise StockInputError("Menu screen declared generator inputs disagree")
    dependencies = [
        ROOT / "decomp/mods/lib/menu-screen/assets.json",
        ROOT / "decomp/mods/lib/menu-screen/generate.py",
        ROOT / "decomp/mods/lib/menu-screen/lib.json",
        ROOT / "decomp/mods/lib/menu-screen/screen.c",
        ROOT / "decomp/mods/lib/menu/include/x70_menu.h",
        ROOT / "decomp/mods/lib/resources/stock_choice_inputs.py",
        ROOT / "decomp/tools/mod.py",
        ROOT / "decomp/tools/mod_port.py",
        ROOT / "decomp/tools/mod_symbols.py", ROOT / "decomp/tools/stock_code.py",
        ROOT / "decomp/tools/build.py",
        ROOT / "decomp/mods/targets/x70-110.json",
        ROOT / "decomp/mods/targets" / f"{selected.firmware_id}.json",
        ROOT / "tools/firmware_registry.py",
        ROOT / "tools/corpus.py",
        ROOT / "uv.lock",
    ]
    for path in dependencies:
        if not path.is_file():
            raise StockInputError("Menu screen generator input is missing: " + str(path.relative_to(ROOT)))
        inputs[str(path.relative_to(ROOT))] = hashlib.sha256(path.read_bytes()).hexdigest()
    for path in sorted((ROOT / "tools/bringup/locators").glob("*.py")):
        inputs[str(path.relative_to(ROOT))] = hashlib.sha256(path.read_bytes()).hexdigest()
    for path in stock_symbols.input_files(source.entry):
        inputs[str(path.relative_to(ROOT))] = hashlib.sha256(path.read_bytes()).hexdigest()
    for firmware in dict.fromkeys((source, selected)):
        entry = firmware.entry
        manifest = registry.mapped_manifest(entry, unit="main")
        paths = [entry["_dir"] / "firmware.json",
                 registry.unit_path(entry, "mapped", "main") / "manifest.json"]
        for path in paths:
            path, relative = _workspace_input(path)
            if not path.is_file():
                raise StockInputError("Menu screen mapped firmware input is outside the workspace")
            inputs[relative] = hashlib.sha256(path.read_bytes()).hexdigest()
        for section in manifest["sections"]:
            relative, digest = _mapped_section_input(firmware, section)
            inputs[relative] = digest
    return inputs


# Bodies whose stock nodes use another compiled node ABI (lib/menu/node-*).
# Their SCREEN SET-UP is checked against the selected body's own located
# menu tree: the mapped node is one SET-UP root child and owns the mapped
# child/record tables.
NATIVE_NODE_TARGETS = {"x30-103"}


def _native_node_contract(firmware):
    from decomp.mods.lib.menu import located_list
    node, children, records = (firmware.symbol(name) for name in STOCK_SYMBOLS)
    words = firmware.native_node(node)
    if words[6:8] != (children, records):
        raise StockInputError("SCREEN SET-UP node does not own the mapped child/record tables")
    tree = firmware.fact("menu_tree")
    descriptor = tree["descriptor"]
    setup = tree["nodes"][str(tree["roles"]["setup"])]
    if words[5] != setup["address"]:
        raise StockInputError("SCREEN SET-UP node has another parent than the SET-UP root")
    parents = [key for key, child in located_list._stock_rows(
        firmware, setup["children"], descriptor) if child == node]
    if len(parents) != 1:
        raise StockInputError("SCREEN SET-UP node is not one unique SET-UP child")
    rows = located_list._stock_rows(firmware, children, descriptor)
    if not rows or any(not child for _, child in rows):
        raise StockInputError("SCREEN SET-UP has no complete stock rows")
    return dict(firmware_id=firmware.firmware_id,
                firmware_sha256=firmware.entry["source"]["sha256"],
                proof_kind="checked-native-node", semantic_role="ui_screen_setup_node",
                node=node, children=children, records=records, setup_key=parents[0],
                stock_rows=len(rows),
                limits="Static located menu-tree bytes of the selected body. "
                       "No execution or presentation claim.")


def generate(out, firmware_id):
    if firmware_id in NATIVE_NODE_TARGETS:
        selected = StockInputs(firmware_id)
        proof = _native_node_contract(selected)
        inputs_before = dict(selected.inputs)
    elif firmware_id not in TARGETS:
        raise StockInputError("Menu screen generation is unsupported for selected firmware")
    else:
        inputs_before = _x70_layout_proof(firmware_id)
        proof = inputs_before.pop("_proof")
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    (out / "menu_screen_layout.generated.h").write_text(
        "/* Generated by menu-screen/generate.py; do not edit. */\n"
        "#ifndef MENU_SCREEN_LAYOUT_GENERATED_H\n"
        "#define MENU_SCREEN_LAYOUT_GENERATED_H\n"
        f"#define MENU_SCREEN_STOCK_ROWS {proof['stock_rows']}u\n"
        "#endif\n")
    (out / "menu_screen_layout.generated.json").write_text(
        json.dumps(proof, sort_keys=True, indent=2) + "\n")
    return inputs_before


def _x70_layout_proof(firmware_id):
    source = StockInputs(SOURCE)
    selected = source if firmware_id == SOURCE else StockInputs(firmware_id)
    if source.entry["source"]["sha256"] != source.target.get("firmware_sha256"):
        raise StockInputError("Menu screen X70 source target firmware hash changed")
    if selected.entry["source"]["sha256"] != selected.target.get("firmware_sha256"):
        raise StockInputError("Menu screen selected target firmware hash changed")
    inputs_before = _input_hashes(source, selected)
    proof = _checked_contract(source, selected)
    inputs_after = _input_hashes(source, selected)
    if inputs_after != inputs_before:
        raise StockInputError("Menu screen generator inputs changed during checked proof")
    proof["inputs"] = inputs_before
    return dict(inputs_before, _proof=proof)


if __name__ == "__main__":
    run_generator(generate)
