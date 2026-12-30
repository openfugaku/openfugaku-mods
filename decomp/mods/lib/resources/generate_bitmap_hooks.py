#!/usr/bin/env python3
"""Generate target-local bitmap admission and variant hooks from firmware evidence."""
import argparse
import fcntl
import hashlib
import json
from pathlib import Path
import re
import sys

from tools import stock_facts

ROOT = Path(__file__).resolve().parents[4]
SOURCE_FIRMWARE = "x70-110"


class TargetAssetInputError(ValueError):
    """The selected target or its checked bitmap-variant evidence is unavailable."""


def sha256_file(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _json(path, value):
    Path(path).write_text(json.dumps(value, sort_keys=True, indent=2) + "\n")


def _relative(path):
    from tools.workspace.repository_paths import repository_input_name

    try:
        return repository_input_name(ROOT, Path(path))
    except ValueError as error:
        raise ValueError(f"target receipt input escapes the repository: {path}") from error


def _add_input(inputs, path, digest=None):
    name = _relative(path)
    value = digest or sha256_file(path)
    previous = inputs.setdefault(name, value)
    if previous != value:
        raise ValueError(f"target input changed while building receipt: {name}")


def _policy_path(entry):
    return stock_facts.registered_ledger_file(entry, "bitmap-variant-admission.policy.json")


def _admission_policy_path(entry):
    return stock_facts.ledger_file(entry["id"], "bitmap-admission-sites.policy.json")


def _check_target(target, registry):
    if not isinstance(target, dict):
        raise ValueError("explicit target JSON is missing")
    firmware_id = target.get("firmware")
    firmware_sha256 = target.get("firmware_sha256")
    if not isinstance(firmware_id, str) or not firmware_id:
        raise ValueError("target firmware identity is missing")
    entry = registry.load(firmware_id)
    if (not isinstance(firmware_sha256, str)
            or firmware_sha256 != entry["source"]["sha256"]
            or target.get("name", firmware_id) != firmware_id):
        raise ValueError("target identity does not match the registered firmware bytes")
    return entry


def _registry_inputs(registry):
    inputs = {}
    for entry in registry.entries().values():
        _add_input(inputs, Path(entry["_dir"]) / "firmware.json")
    return inputs


def _receipt_inputs(registry, source, target, target_units, *, policy_paths=(), index_path=None,
                    symbol_map_path=None):
    """Pin stock bytes, corpus maps, policies, and indexes used to select hooks."""
    inputs = _registry_inputs(registry)
    entries = registry.entries()

    units = {(source["id"], "main")}
    for unit in target_units:
        units.add((target["id"], unit))
        if unit not in {row["name"] for row in target.get("unpack", {}).get("raw_units", [])}:
            units.add((target["id"], "main"))
    for firmware_id, unit in sorted(units):
        entry = entries[firmware_id]
        manifest_path = registry.unit_path(entry, "mapped", unit) / "manifest.json"
        manifest = registry.mapped_manifest(entry, unit=unit)
        _add_input(inputs, manifest_path)
        for section in manifest["sections"]:
            _add_input(inputs, ROOT / section["file"])

        corpus_dir = registry.unit_path(entry, "corpus", unit)
        for name in ("functions.tsv", "export.json"):
            path = corpus_dir / name
            if not path.is_file():
                raise ValueError(f"{firmware_id}:{unit} is missing {name}")
            _add_input(inputs, path)

    for policy_path in policy_paths:
        _add_input(inputs, policy_path)
    if symbol_map_path is not None:
        _add_input(inputs, symbol_map_path)
    if index_path is not None:
        _add_input(inputs, index_path)
        provenance = index_path.with_suffix(index_path.suffix + ".provenance.json")
        _add_input(inputs, provenance)

    tool_paths = (
        ROOT / "decomp" / "tools" / "mod_bitmap_admission.py",
        ROOT / "decomp" / "tools" / "mod_bitmap_admission_hooks.py",
        ROOT / "decomp" / "tools" / "mod_symbols.py", ROOT / "decomp" / "tools" / "stock_code.py",
        ROOT / "decomp" / "tools" / "mod_bitmap_variant_hooks.py",
        ROOT / "decomp" / "tools" / "mod_bitmap_variant_policy.py",
        ROOT / "decomp" / "tools" / "build.py",
        ROOT / "decomp" / "tools" / "build_symbols.py",
        ROOT / "tools" / "corpus.py",
        ROOT / "tools" / "firmware_registry.py",
        ROOT / "tools" / "bringup" / "locators" / "bitmap_variant_admission.py",
        ROOT / "tools" / "bringup" / "locators" / "corpus.py",
        ROOT / "tools" / "bringup" / "locators" / "firmware_image.py",
        ROOT / "fujimod" / "bindings" / "python" / "python" / "fujimod" / "corpus.py",
        ROOT / "fujimod" / "bindings" / "python" / "catalog" / "src" / "corpus.rs",
        ROOT / "uv.lock",
    )
    for path in tool_paths:
        _add_input(inputs, path)
    if symbol_map_path is not None:
        from decomp.tools import stock_symbols
        for path in stock_symbols.input_files(registry.load(SOURCE_FIRMWARE)):
            _add_input(inputs, path)
    return inputs


def _merge_inputs(target, additions):
    for name, digest in additions.items():
        previous = target.setdefault(name, digest)
        if previous != digest:
            raise ValueError(f"target input changed while building receipt: {name}")


def _generate_admission_hooks(target, entry, policy_path, registry):
    """Generate nine CMP admission hooks when this firmware has a site graph."""
    if not policy_path.is_file():
        return None

    from decomp.tools import mod_symbols
    from decomp.tools import stock_code
    from decomp.tools.mod_bitmap_admission_hooks import generate as generate_hooks
    from decomp.tools.mod_bitmap_admission_hooks import load_graph

    graph = load_graph(policy_path)
    unit = graph.get("unit") if isinstance(graph, dict) else None
    if not isinstance(unit, str):
        raise TargetAssetInputError("bitmap admission graph has no selected stock unit")
    manifest = registry.mapped_manifest(entry, unit=unit)
    sections = [section for section in manifest["sections"]
                if section.get("executable") and section["name"] == unit]
    if len(sections) != 1:
        raise TargetAssetInputError(f"{entry['id']}:{unit} executable stock section is not unique")
    section = sections[0]
    image_path = ROOT / section["file"]
    image_data = image_path.read_bytes()

    source = registry.load(SOURCE_FIRMWARE)
    source_read = stock_code.reader(registry.regions(source))
    source_symbols = mod_symbols.build.read_symbols("app")
    source_functions = mod_symbols.corpus_functions(source, "main")
    target_functions = mod_symbols.corpus_functions(entry, unit)
    rows, _ = mod_symbols.load_map(ROOT / target["symbol_map"], entry,
                                   units=target["stock_units"])
    generated = generate_hooks(
        target, rows, source_read,
        dict(unit=unit, base=section["address"], data=image_data),
        source_symbols=source_symbols,
        source_functions=source_functions,
        target_functions=target_functions,
        graph=graph,
    )
    from decomp.tools.mod_bitmap_admission_hooks import NON_VARIANT_HOOKS

    if (generated.get("firmware") != entry["id"]
            or {hook.get("name") for hook in generated.get("hooks", [])}
            != set(NON_VARIANT_HOOKS)
            or len(generated.get("hooks", [])) != len(NON_VARIANT_HOOKS)):
        raise TargetAssetInputError("bitmap admission generator did not produce the exact nine-hook set")
    return generated


def _write_assembly(out_dir, name, assembly):
    """Write the hook stubs, and their absolute resume addresses as a second unit.

    LLVM's assembler resolves `b sym` against an absolute `.set` in the same
    unit without subtracting the branch's own address, and leaves no
    relocation. From another object the linker resolves it for every toolchain.
    """
    lines = assembly.split("\n")
    resumes = [line for line in lines if re.match(r"\.(?:global|set) __x70_bitmap_\w+_resume\b", line)]
    if not resumes:
        raise ValueError("generated bitmap hooks define no resume addresses")
    (out_dir / f"{name}_hooks.S").write_text(
        "\n".join(line for line in lines if line not in resumes) + "\n")
    (out_dir / f"{name}_resumes.S").write_text("\n".join(resumes) + "\n")


def _write_target_outputs(out_dir, *, entry, discovery=None, selected=None,
                          generated=None, admission=None, catalog_owns_admission=False):
    """Write target-selected hook assembly, guards, proofs, and plans."""
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    enabled = generated is not None
    header = "\n".join((
        "/* Generated by generate_bitmap_hooks.py; do not edit. */",
        "#ifndef X70_BITMAP_VARIANT_TARGET_H",
        "#define X70_BITMAP_VARIANT_TARGET_H",
        f"#define X70_BITMAP_VARIANT_TARGET_HOOKS {1 if (enabled or catalog_owns_admission) else 0}",
        "#endif",
        "",
    ))
    (out_dir / "bitmap_variant_target.h").write_text(header)

    admission_header = "\n".join((
        "/* Generated by generate_bitmap_hooks.py; do not edit. */",
        "#ifndef X70_BITMAP_ADMISSION_TARGET_H",
        "#define X70_BITMAP_ADMISSION_TARGET_H",
        f"#define X70_BITMAP_ADMISSION_TARGET_HOOKS {1 if (admission is not None or catalog_owns_admission) else 0}",
        "#endif",
        "",
    ))
    (out_dir / "bitmap_admission_target.h").write_text(admission_header)

    if enabled:
        candidates = {item["candidate"]["site"]["compare"] for item in selected["variants"]}
        hook_addresses = {hook["address"] for hook in generated["hooks"]}
        if not candidates or hook_addresses != candidates:
            raise ValueError("generated hook addresses do not match the policy-selected variants")
        if generated["firmware"] != entry["id"]:
            raise ValueError("generated hooks differ from the selected target firmware")
        _write_assembly(out_dir, "bitmap_variant", generated["assembly"])
        _json(out_dir / "bitmap_variant_discovery.json", discovery)
        # mod_port reruns selection and hook generation, then compares this
        # exact plan with the linked records. Keep metadata in the receipt.
        _json(out_dir / "bitmap_variant_plan.json", generated)
    else:
        for name in ("bitmap_variant_hooks.S", "bitmap_variant_resumes.S", "bitmap_variant_discovery.json",
                     "bitmap_variant_plan.json"):
            (out_dir / name).unlink(missing_ok=True)

    if admission is not None:
        if len(admission["hooks"]) != 9 or admission["firmware"] != entry["id"]:
            raise ValueError("generated admission plan differs from the selected target")
        _write_assembly(out_dir, "bitmap_admission", admission["assembly"])
        _json(out_dir / "bitmap_admission_proof.json", admission["proof"])
        _json(out_dir / "bitmap_admission_plan.json", admission)
    else:
        for name in ("bitmap_admission_hooks.S", "bitmap_admission_resumes.S", "bitmap_admission_proof.json",
                     "bitmap_admission_plan.json"):
            (out_dir / name).unlink(missing_ok=True)


def _validate_generated(entry, policy, discovery, selected, generated):
    if not isinstance(policy, dict):
        raise TargetAssetInputError("bitmap-variant policy is not a JSON object")
    if policy.get("firmware_sha256") != entry["source"]["sha256"]:
        raise TargetAssetInputError("bitmap-variant policy does not match registered target firmware bytes")
    if (not isinstance(discovery, dict) or discovery.get("firmware") != entry["id"]
            or not isinstance(selected, dict) or selected.get("firmware") != entry["id"]
            or not isinstance(generated, dict) or generated.get("firmware") != entry["id"]):
        raise TargetAssetInputError("bitmap-variant discovery, selection, or hooks differ from target")


def generate(target, out_dir, receipt_path):
    """Generate stock C fallbacks or policy-verified target hook sets."""
    from tools import corpus as corpus_tools
    from tools import firmware_registry as registry
    from tools.bringup.locators.bitmap_variant_admission import discover
    from tools.bringup.locators.corpus import Corpus
    from decomp.tools.mod_bitmap_variant_hooks import generate as generate_hooks
    from decomp.tools.mod_bitmap_variant_policy import load_policy, select

    entry = _check_target(target, registry)
    source = registry.load(SOURCE_FIRMWARE)
    policy_path = _policy_path(entry)
    admission_policy_path = _admission_policy_path(entry)
    discovery = selected = generated = None
    admission = None
    inputs = _registry_inputs(registry)

    if policy_path.is_file():
        if stock_facts.selected() is not None:
            raise TargetAssetInputError("bitmap variants are proved against the function corpus, "
                                        "which published stock facts do not include")
        policy = load_policy(policy_path)
        if not isinstance(policy, dict):
            raise TargetAssetInputError("bitmap-variant policy is not a JSON object")
        if policy.get("firmware_sha256") != entry["source"]["sha256"]:
            raise TargetAssetInputError("bitmap-variant policy does not match registered target firmware bytes")
        index_path = ROOT / ".tools" / "corpus" / "bitmap-variant-admission" / (
            f"{SOURCE_FIRMWARE}--{entry['id']}.sqlite")
        index_path.parent.mkdir(parents=True, exist_ok=True)
        try:
            corpus_tools.ensure_index(output=index_path, firmwares=[SOURCE_FIRMWARE, entry["id"]])
        except RuntimeError as error:
            raise TargetAssetInputError(str(error)) from error

        # Hold the same lock used by ensure_index while reopening and querying
        # the published generation, so another builder cannot replace it mid-proof.
        with index_path.with_suffix(".build.lock").open("a") as lock:
            fcntl.flock(lock.fileno(), fcntl.LOCK_EX)
            families = corpus_tools.open_index(index_path)
            corpus = Corpus(entry["id"], families=families, index_path=index_path)
            discovery = discover(corpus)
            selected = select(discovery, policy, firmware_id=entry["id"])
            generated = generate_hooks(discovery)
            _validate_generated(entry, policy, discovery, selected, generated)
            if len(generated["hooks"]) != len(selected["variants"]):
                raise ValueError("hook generator did not emit every selected bitmap variant")
            _merge_inputs(inputs, _receipt_inputs(
                registry, source, entry, registry.unit_names(entry),
                policy_paths=(policy_path,), index_path=index_path))
            fcntl.flock(lock.fileno(), fcntl.LOCK_UN)

    admission = _generate_admission_hooks(target, entry, admission_policy_path, registry)
    if admission is not None:
        _merge_inputs(inputs, _receipt_inputs(
            registry, source, entry, registry.unit_names(entry),
            policy_paths=(admission_policy_path,),
            symbol_map_path=stock_facts.target_file(target, "symbol_map")))

    from decomp.tools import mod_catalog as _mc
    _cat_owns = (generated is None and admission is None and _mc.is_single_cmp_bitmap_target(target))
    _write_target_outputs(out_dir, entry=entry, discovery=discovery,
                          selected=selected, generated=generated,
                          admission=admission, catalog_owns_admission=_cat_owns)
    Path(receipt_path).write_text(json.dumps(inputs, sort_keys=True, indent=2) + "\n")
    return dict(inputs=inputs, policy=policy_path if discovery else None,
                admission_policy=admission_policy_path if admission is not None else None,
                discovery=discovery, selected=selected, generated=generated,
                admission=admission)


def main():
    from tools.firmware_registry import RegistryError
    from decomp.tools.mod_bitmap_variant_hooks import BitmapVariantHookError
    from decomp.tools.mod_bitmap_variant_policy import BitmapVariantPolicyError

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--target", type=Path, required=True)
    parser.add_argument("--inputs", type=Path, required=True)
    args = parser.parse_args()
    try:
        target = json.loads(args.target.read_text())
        generate(target, args.out, args.inputs)
    except (OSError, ValueError, KeyError, IndexError, RegistryError,
            BitmapVariantHookError, BitmapVariantPolicyError) as error:
        sys.stderr.write(json.dumps(dict(kind="target-input", message=str(error))) + "\n")
        return 78
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
