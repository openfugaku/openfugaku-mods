"""Bind neutral stock-setting ids to the verified XP4 firmware catalog."""

import argparse
from hashlib import sha256
import json
import re
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[5]

from tools import firmware_registry, stock_facts
from tools.bringup.catalog_files import catalog_directory


def _step_label(form, value):
    if type(value) is not int:
        raise ValueError(f"non-integer step value for {form}: {value!r}")
    if form == "FM_SETTING_NOISE_REDUCTION_STEPS":
        return f"+{value}" if value > 0 else str(value)
    if form == "FM_SETTING_STEP_TENTHS":
        if value == 0:
            return "0"
        sign = "+" if value > 0 else "-"
        whole, tenths = divmod(abs(value), 10)
        return f"{sign}{whole}" if tenths == 0 else f"{sign}{whole}.{tenths}"
    raise ValueError(f"unsupported step value form: {form}")


def _extract_choices(firmware, tree, names, setting, name, property_id):
    has_field_group = "parent_stock_name" in setting or "field_index" in setting
    has_choice_source = "choice_source" in setting
    if has_field_group:
        if has_choice_source or "film_ids" in setting:
            raise ValueError(f"{firmware}: {name} combines field-group with incompatible choice mode")
        parent_name = setting.get("parent_stock_name")
        field_index = setting.get("field_index")
        if type(parent_name) is not str or type(field_index) is not int:
            raise ValueError(f"{firmware}: {name} field-group requires string parent_stock_name and integer field_index")
        if parent_name not in names["ui_setting_names"]:
            raise ValueError(f"{firmware}: unknown parent_stock_name {parent_name} for {name}")
        parent_property_id = names["ui_setting_names"][parent_name]
        nodes = [
            node for node in tree["nodes"]
            if node["tab"] == setting["tab"] and node["path_labels"] == [setting["row"]]
        ]
        if len(nodes) != 1 or nodes[0].get("ok_action") != "field-group" or nodes[0]["property"] != parent_property_id:
            raise ValueError(f"{firmware}: menu field-group and setting-name catalog disagree for {name}")
        fields = [
            field for field in nodes[0].get("fields", [])
            if field.get("index") == field_index
        ]
        if len(fields) != 1 or fields[0].get("property") != property_id or not fields[0].get("choices"):
            raise ValueError(f"{firmware}: menu field {field_index} disagrees with {name}")
        raw_choices = fields[0]["choices"]
        if any(choice.get("parent_key") is not None or choice.get("property", property_id) != property_id
               for choice in raw_choices):
            raise ValueError(f"{firmware}: {name} field choices have unexpected property or parent_key")
        return [{**choice, "property": property_id} for choice in raw_choices]
    if has_choice_source:
        if setting["choice_source"] != "child_rows":
            raise ValueError(f"{firmware}: unsupported choice_source {setting['choice_source']!r} for {name}")
        if "film_ids" in setting:
            raise ValueError(f"{firmware}: {name} combines choice_source with film_ids")
        nodes = [
            node for node in tree["nodes"]
            if node["tab"] == setting["tab"] and node["path_labels"] == [setting["row"]]
        ]
        if len(nodes) != 1 or nodes[0]["property"] != property_id or nodes[0].get("ok_action") != "page":
            raise ValueError(f"{firmware}: menu page and setting-name catalog disagree for {name}")
        parent = nodes[0]
        child_nodes = [
            node for node in tree["nodes"]
            if node["tab"] == parent["tab"]
            and node.get("depth") == parent.get("depth", 0) + 1
            and node["path"][:-1] == parent["path"]
        ]
        if (
            not child_nodes
            or len(child_nodes) != parent.get("child_row_count")
            or any(type(node.get("row_key")) is not int or type(node.get("label")) is not str or not node["label"]
                   for node in child_nodes)
            or len({node["row_key"] for node in child_nodes}) != len(child_nodes)
        ):
            raise ValueError(f"{firmware}: menu page child rows disagree for {name}")
        return [
            {
                "key": node["row_key"],
                "property": property_id,
                "label": node["label"],
                "label_raw": node.get("label_raw", node["label"]),
            }
            for node in child_nodes
        ]
    nodes = [
        node for node in tree["nodes"]
        if node["tab"] == setting["tab"] and node["path_labels"] == [setting["row"]]
    ]
    if len(nodes) != 1 or nodes[0]["property"] != property_id or "choices" not in nodes[0]:
        raise ValueError(f"{firmware}: menu and setting-name catalog disagree for {name}")
    return nodes[0]["choices"]


def bindings(target):
    firmware = target["firmware"]
    entry = firmware_registry.load(firmware)
    digest = entry["source"]["sha256"]
    catalog = catalog_directory(entry)
    if digest != target["firmware_sha256"] or catalog is None:
        raise ValueError(f"{firmware}: firmware identity or catalog is missing")
    inputs = {}

    def read(path):
        data = path.read_bytes()
        inputs[str(path.relative_to(ROOT))] = sha256(data).hexdigest()
        return json.loads(data)

    mapping = read(Path(__file__).with_name("bindings.json")).get(firmware)
    if mapping is None:
        # A body with no checked bindings answers every setting unsupported.
        return [], inputs
    names = read(catalog / "ui-setting-names.generated.json")
    if names["firmware_id"] != firmware or names["firmware_sha256"] != digest:
        raise ValueError(f"{firmware}: stock setting inputs describe another firmware")
    tree = None
    if any("conversion_form" not in setting for setting in mapping):
        tree = read(stock_facts.firmware_file(entry, firmware_registry.path(entry, "menu_tree").name))
        if tree["firmware"] != firmware:
            raise ValueError(f"{firmware}: stock setting inputs describe another firmware")
    result = []
    for setting in mapping:
        name = setting["stock_name"]
        property_id = names["ui_setting_names"][name]
        if "conversion_form" in setting:
            if setting["conversion_form"] not in {"FM_SETTING_KELVIN", "FM_SETTING_WB_RED_SHIFT", "FM_SETTING_WB_BLUE_SHIFT"}:
                raise ValueError(f"{firmware}: unsupported conversion-table domain for {name}")
            result.append((setting, property_id, []))
            continue
        choices = _extract_choices(firmware, tree, names, setting, name, property_id)
        if "film_ids" in setting:
            source = ROOT / "decomp/mods/lib/films/names.c"
            content = source.read_bytes()
            inputs[str(source.relative_to(ROOT))] = sha256(content).hexdigest()
            table = content.decode().split("static const struct film_identity aliases[]", 1)[0]
            identities = {int(key): value for key, value in re.findall(r'\{(\d+),"([^"]+)"\}', table)}
            ids = setting["film_ids"]
            if set(ids) != {str(choice["key"]) for choice in choices} or any(v not in identities for v in ids.values()):
                raise ValueError(f"{firmware}: {name} film identities differ from the captured menu")
            allowed = {property_id} | {names["ui_setting_names"][child] for child in setting["child_stock_names"]}
            if any(choice["property"] not in allowed or
                   (choice["property"] != property_id) != (choice.get("parent_key") is not None)
                   for choice in choices):
                raise ValueError(f"{firmware}: {name} grouped film properties differ")
            setting = {**setting, "saved_names": {key: identities[value] for key, value in ids.items()}}
        saved_names = setting["saved_names"]
        if (
            set(saved_names) != {str(choice["key"]) for choice in choices}
            or len(set(saved_names.values())) != len(choices)
            or ("film_ids" not in setting and any(choice.get("parent_key") is not None or
                choice["property"] != property_id for choice in choices))
        ):
            raise ValueError(f"{firmware}: {name} choices differ from the declared static list")
        if "value_form" in setting:
            form = setting["value_form"]
            values = setting.get("values", {})
            if (form not in ("FM_SETTING_STEP_TENTHS", "FM_SETTING_NOISE_REDUCTION_STEPS") or
                    set(values) != set(saved_names) or
                    any(type(value) is not int for value in values.values()) or
                    any(choice["label"] != _step_label(form, values[str(choice["key"])])
                        for choice in choices)):
                raise ValueError(f"{firmware}: {name} values disagree with the captured menu")
        if "choice_forms" in setting:
            forms, values, raw = setting["choice_forms"], setting.get("values", {}), setting.get("raw_labels", {})
            if (set(forms) != set(values) or not set(forms) <= set(saved_names) or
                    any(form != "FM_SETTING_PERCENT" for form in forms.values()) or
                    any(type(value) is not int or value <= 0 for value in values.values()) or
                    set(raw) != set(saved_names) or
                    any(choice.get("label_raw") != raw[str(choice["key"])] for choice in choices)):
                raise ValueError(f"{firmware}: {name} choice values or captured labels differ")
        result.append((setting, property_id, choices))
    if not result:
        raise ValueError(f"{firmware}: no checked stock-settings bindings")
    if len({item[1] for item in result}) != len(result) or len({item[0]["id"] for item in result}) != len(result):
        raise ValueError(f"{firmware}: duplicate neutral or native setting identity")
    return result, inputs


def render(records):
    lines = ["/* Generated by stock-settings/xp4/generate.py. */", ""]
    for setting, _, choices in records:
        if "conversion_form" in setting:
            continue
        lines.append(f'static const struct Xp4Choice choices_{setting["id"]}[] = {{')
        for choice in choices:
            key = choice["key"]
            name = json.dumps(setting["saved_names"][str(key)])
            caption = json.dumps(choice["label"])
            description = choice.get("description_message_id", 0)
            artwork = int(choice.get("value_icon_id", "0"), 0)
            number = setting.get("values", {}).get(str(key), 0)
            form = "FM_SETTING_FILM_NAME" if "film_ids" in setting else setting.get("choice_forms", {}).get(
                str(key), setting.get("value_form", "FM_SETTING_NAME"))
            parent = choice.get("parent_key")
            lines.append(f"    {{{key}u, {name}, {caption}, {description}u, {artwork:#x}u, {form}, {number}, "
                         f"{choice['property']}u, {parent if parent is not None else 0}u, "
                         f"{str(parent is not None).lower()}}},")
        lines.extend(("};", ""))
    lines.append("static const struct Xp4Binding bindings[] = {")
    for setting, property_id, choices in records:
        identifier = setting["id"]
        if "conversion_form" in setting:
            form = setting["conversion_form"]
            lines.append(f"    {{&FM_StockSetting_{identifier}, {property_id}u, NULL, 0u, "
                         f"{str(setting['apply']).lower()}, FM_SETTING_VALUE_FORM({form}), "
                         f"FM_SETTING_VALUE_FORM({form}), {form}}},")
            continue
        forms = ({"FM_SETTING_FILM_NAME"} if "film_ids" in setting else
                 {setting.get("choice_forms", {}).get(str(choice["key"]),
                  setting.get("value_form", "FM_SETTING_NAME")) for choice in choices})
        form_bits = " | ".join(f"FM_SETTING_VALUE_FORM({form})" for form in sorted(forms))
        ordered = " | ".join(f"FM_SETTING_VALUE_FORM({form})" for form in sorted(forms - {"FM_SETTING_NAME", "FM_SETTING_FILM_NAME"})) or "0"
        lines.append(f"    {{&FM_StockSetting_{identifier}, {property_id}u, choices_{identifier}, {len(choices)}u, "
                     f"{str(setting['apply']).lower()}, {form_bits}, {ordered}, FM_SETTING_NAME}},")
    lines.extend(("};", ""))
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--target", type=Path, required=True)
    parser.add_argument("--inputs", type=Path, required=True)
    args = parser.parse_args()
    try:
        records, inputs = bindings(json.loads(args.target.read_text()))
    except (OSError, ValueError, KeyError) as error:
        sys.stderr.write(json.dumps(dict(kind="target-input", message=str(error))))
        return 78
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "fm_stock_settings_bindings.generated.h").write_text(render(records))
    args.inputs.write_text(json.dumps(inputs, sort_keys=True, indent=2) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
