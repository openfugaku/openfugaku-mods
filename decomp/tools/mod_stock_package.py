"""Generate the stock package manifests for firmware with a mod target.

The manifests collect the declarations offered by each target. External
members retain their native format and location so headers keep their include
paths and stock maps keep their evidence and verification rules. A firmware
with published facts names those instead of its ledger.

    python -m decomp.tools.mod_stock_package          # regenerate
    python -m decomp.tools.mod_stock_package --check  # check without writing
"""

import argparse
import json
import re
from pathlib import Path

from decomp.tools.ninja_graph import write_if_changed
from tools import firmware_registry, stock_facts

DIRECTORY = "stock"
SUFFIX = ".generated.json"
REFERENCE = "stock_package"
SELECTED = "target"
ADDRESSES = "stock_addresses"


def targets(mods):
    directory = mods / "targets"
    paths = (*directory.glob("*.json"), *directory.glob("*/device-*/*.json"))
    return {path: json.loads(path.read_text()) for path in sorted(paths)}


def target_key(path, target):
    selector = target.get("device_selector")
    return path.stem if selector is None else f"{path.stem}/device-{selector}"


def package_path(mods, firmware):
    return mods / DIRECTORY / f"{firmware}{SUFFIX}"


def _member(root, path):
    path = root / path
    if not path.exists():
        raise ValueError(f"missing stock package member {path.relative_to(root)}")
    return path.relative_to(root).as_posix()


def address_path(root, target):
    """The optional source of absolute stock addresses."""
    if ADDRESSES not in target:
        return None
    name = target[ADDRESSES]
    if not isinstance(name, str):
        raise ValueError(f"{target['firmware']}: stock addresses need a repository-relative firmware path")
    relative = Path(name)
    if (relative.as_posix() != name or ".." in relative.parts or not relative.is_relative_to("firmware")
            or not (root / relative).resolve().is_relative_to((root / "firmware").resolve())):
        raise ValueError(f"{target['firmware']}: stock addresses need a repository-relative firmware path")
    return root / relative if stock_facts.selected() is None else stock_facts.target_file(target, ADDRESSES)


def address_declarations(root, target, *, read_json=None):
    """Read pinned absolute address declarations in source order."""
    path = address_path(root, target)
    if path is None:
        return target.get("symbols", {})
    document = read_json(path) if read_json else json.loads(path.read_text())
    if (not isinstance(document, dict) or set(document) != {"firmware", "firmware_sha256", "addresses"}
            or document["firmware"] != target["firmware"]
            or document["firmware_sha256"] != target["firmware_sha256"]):
        raise ValueError(f"{path.name}: stock addresses identify different firmware")
    addresses = document["addresses"]
    if (not isinstance(addresses, dict) or not addresses or
            any(not re.fullmatch(r"[A-Za-z_]\w*(?::[A-Za-z_]\w*)?", name)
                or not isinstance(value, str) or not re.fullmatch(r"0x[0-9a-fA-F]{1,8}", value)
                for name, value in addresses.items())):
        raise ValueError(f"{path.name}: malformed stock address declarations")
    return addresses


def _published(root, firmware_id):
    """The firmware's published facts, which its package names before any ledger."""
    directory = root / stock_facts.DIRECTORY.relative_to(stock_facts.ROOT) / firmware_id
    return directory if directory.is_dir() else None


def address_member(root, target):
    """The address table a package names: the published copy where the firmware has one."""
    if ADDRESSES not in target:
        return None
    published = _published(root, target["firmware"])
    return _member(root, published / stock_facts.published_name(Path(target[ADDRESSES]).name)
                   if published else address_path(root, target))


def _exports(root, mods, path, target, firmware, registry):
    published = _published(root, target["firmware"])
    ledger = None if published else registry.path(firmware, "ledger")
    symbols, layouts = {}, {}
    if name := target.get("symbol_map"):
        symbols["located_map"] = _member(root, published / stock_facts.published_name(Path(name).name)
                                         if published else name)
    if name := target.get("layout_map"):
        separate = published and published / "mod-layout.generated.json"
        layouts["map"] = _member(root, name if not published else separate if separate.is_file()
                                 else published / stock_facts.published_name(Path(name).name))
    headers = ([_member(root, name)] if (name := target.get("header")) else [])

    if ADDRESSES in target:
        if "symbols" in target:
            raise ValueError(f"{path.name}: stock addresses have both inline and external declarations")
        symbols["address_map"] = address_member(root, target)
        symbols["addresses"] = address_declarations(root, target)
    elif "symbols" in target:
        symbols["addresses"] = target["symbols"]
    if "bindings" in target:
        symbols["bindings"] = _member(root, target["bindings"]["file"])
    for key in ("layout_fields", "menu_layout", "defines"):
        if key in target:
            layouts[key] = {"file": path.relative_to(root).as_posix(), "key": key}

    if target.get("arch") == "aarch64":
        directory = published or ledger
        symbols["ledger"] = _member(root, directory / (stock_facts.published_name("symbols.tsv") if published
                                                       else "symbols.tsv"))
        headers.append(_member(root, mods / "include/aarch64"))
        if (api := directory / "api.generated.h").is_file():
            headers.append(_member(root, api))
    elif target.get("backend") in ("xpp", "xp4") or target.get("cpu") == "cortex-r4":
        # These backends share the reference decomp's declarations.
        shared = _published(root, stock_facts.REFERENCE) / "declarations" if published else mods.parent
        headers[0:0] = [_member(root, shared / name) for name in ("include", "app")]
    if "located_map" not in symbols and target.get("unit") and firmware["decomp"]["matching"]:
        unit = target["unit"]
        units = firmware["decomp"].get("build", {}).get("units", {})
        source = (published / "stock-symbols.generated.json" if published
                  else ledger / units.get(unit, {}).get("symbols", f"{unit}/symbols"))
        symbols["matching_table"] = _member(root, source)

    return {"symbols": symbols, "layout_fields": layouts, "headers": headers}


def generated_packages(mods, documents, *, registry=firmware_registry):
    packages = {}
    for path, target in documents.items():
        # Target sidecars have a firmware ID but no build target identity.
        if "firmware_sha256" not in target:
            continue
        firmware_id = target["firmware"]
        firmware = registry.load(firmware_id)
        digest = firmware["source"]["sha256"]
        if target["firmware_sha256"] != digest:
            raise ValueError(f"{path.name}: target stock hash differs from the firmware registry")
        output = package_path(mods, firmware_id)
        package = packages.setdefault(output, {
            "generated_by": "python -m decomp.tools.mod_stock_package",
            "firmware": firmware_id,
            "firmware_sha256": digest,
            "targets": {},
        })
        package["targets"][target_key(path, target)] = _exports(
            registry.ROOT, mods, path, target, firmware, registry)
    return {path: (json.dumps(package, indent=2, sort_keys=True) + "\n").encode()
            for path, package in packages.items()}


def differences(mods, generated):
    for path, expected in sorted(generated.items()):
        if not path.is_file() or path.read_bytes() != expected:
            yield path, "missing or stale stock package"
    for path in sorted((mods / DIRECTORY).glob(f"*{SUFFIX}")):
        if path not in generated:
            yield path, "stock package has no target"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--check", action="store_true", help="check generated packages without writing")
    args = parser.parse_args(argv)
    mods = firmware_registry.ROOT / "decomp/mods"
    try:
        generated = generated_packages(mods, targets(mods))
        if args.check:
            errors = list(differences(mods, generated))
            for path, reason in errors:
                print(f"{path.relative_to(firmware_registry.ROOT)}: {reason}")
            if errors:
                return 1
        else:
            for path in (mods / DIRECTORY).glob(f"*{SUFFIX}"):
                if path not in generated:
                    path.unlink()
            for path, data in generated.items():
                write_if_changed(path, data)
    except (OSError, ValueError, firmware_registry.RegistryError) as error:
        parser.exit(1, f"{error}\n")
    print(f"{len(generated)} stock packages")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
