"""Request a qualified mod build and return its immutable Ninja output.

The bare image profile is for isolated linker and emulator fixtures. It
uses checked stock and layout inputs, with image-required mods omitted as
in the matching legacy tests. Normal image requests apply the target policy.
Python configures the target graphs; Ninja owns the build outputs.
"""
from __future__ import annotations

import argparse
import copy
import csv
from dataclasses import dataclass, field, replace
from functools import lru_cache
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import time

from decomp.tools import binding_grades, host_tool, mod, mod_compile, mod_library_dependencies, mod_ninja_assets, mod_ninja_catalog
from decomp.tools import mod_core1_sites, mod_memory_plan, mod_ninja_inspection, modassets
from decomp.tools import mod_ninja_extension, mod_ninja_replay
from decomp.tools import mod_ninja_target_headers, mod_package, mod_package_layout
from decomp.tools import mod_stack_budget, mod_stock_package, ninja_action, ninja_audit, stock_symbols, verified_ram
from decomp.tools.build_scratch import OBJECT_CACHE
from decomp.tools.ninja_action import STACK_USAGE
from decomp.tools.ninja_artifacts import read_result
from decomp.tools.ninja_graph import (Graph, NinjaWorkspace, PYTHON, action_invocation, relocated_text,
                                      rooted_value, write_if_changed)
from decomp.tools.mod_ninja_link import (LinkEdge, ScriptSpelling, placement_refusal, register_link,
                                         register_empty_object)
from tools import stock_facts

TARGET = "x70-110"
TARGET_FILE = mod.MODS / "targets" / f"{TARGET}.json"
XPP_TARGET = "xt20-211"
XE3_TARGET = "xe3-132"
AARCH64_TARGET = "x100vi-131"
STEPS = Path(__file__).with_name("mod_ninja_steps.py")
COMPILE_STEP = Path(__file__).with_name("mod_ninja_compile.py")
DRIVER = Path(__file__)
HELPERS = mod.DECOMP / "tools"
RULE = "arm32_mod_step"
COMPILE = "arm32_mod_compile"
COMPILE_FACTS = "arm32_mod_facts"
LINK_SHAPE = "arm32_mod_link_shape"


@dataclass(frozen=True)
class Request:
    specs: tuple[str, ...]
    mode: str = "image"
    bare_image: bool = False
    region: tuple[int, int] | str | None = None
    in_place: bool = True
    nonce: int | None = None
    # A build that would leave out a requested mod fails, naming the mod and why.
    # Builds that choose what each body can ship pass require_all=False.
    require_all: bool = True
    # A standalone payload at its own address, such as a flash reader, leaves
    # out the target's required mods, which protect a full mod set's region.
    target_required_mods: bool = True
    build_mode: str = "release"
    target: str = TARGET
    replace_stock_region_sha256: str | None = None
    region_candidates: tuple[tuple[int, int], ...] | None = None
    default_flags: tuple[str, ...] | None = None
    candidate_region: str | None = None
    xpp_defines: tuple[str, ...] = ()
    xpp_thumb: bool = False
    xpp_arm_size_policy: bool = False
    xpp_hook_profile: str | None = None
    # Selection option values: ((mod or lib-NAME, ((FM_NAME, value), ...)), ...).
    options: tuple[tuple[str, tuple[tuple[str, int], ...]], ...] = ()
    device_selector: int | None = None
    stock_card: Path | None = None


@dataclass(frozen=True)
class CompileCommand:
    """A real ARM32 compile command with its staged include view prepared."""

    source: Path
    cwd: Path
    argv: tuple[str, ...]


def describe(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":")) + "\n"


def toolchain_path(path):
    """A toolchain path in the checkout's spelling, without resolving its link."""
    from decomp.tools.build_toolchain import visible_path
    return visible_path(path, mod.build.NATIVE_ROOT)


def identity(value, root=None):
    """A stable token: paths relative to the checkout name the same value in every slot."""
    return hashlib.sha256(relocated_text(describe(value), root).encode()).hexdigest()[:24]


@lru_cache(maxsize=None)
def _resolved(path):
    return os.fspath(Path(path).resolve())


def compile_arguments(argv, directory):
    """Spell each path argument from the directory the compile runs in.

    GCC writes an include directory into debug information exactly as the
    command spells it, and its cwd becomes the compilation directory. Both
    are the same number of levels from the build root in every checkout, so a
    relative spelling keeps the object's bytes identical between checkouts.
    A path outside the checkout, such as the shared toolchain, keeps its
    absolute form: a relative one would climb out of the checkout and encode
    where that checkout sits."""
    root = _resolved(mod.ROOT)
    directory = os.fspath(Path(directory))
    relocatable = directory == root or directory.startswith(root + os.sep)

    def spelled(path):
        path = os.fspath(Path(path))
        if relocatable and os.path.isabs(path):
            normalized = os.path.normpath(path)
            if normalized == root or normalized.startswith(root + os.sep):
                return os.path.relpath(normalized, directory)
        return path

    arguments, index = [], 0
    while index < len(argv):
        argument = str(argv[index])
        if argument in ("-I", "-iquote", "-idirafter", "-include", "-imacros") and index + 1 < len(argv):
            arguments.extend((argument, spelled(argv[index + 1])))
            index += 2
        elif argument.startswith("-I") and len(argument) > 2:
            arguments.append("-I" + spelled(argument[len("-I"):]))
            index += 1
        else:
            arguments.append(argument)
            index += 1
    return tuple(arguments)


def verification_context_inputs(firmware):
    """Inputs for package ownership and the linked menu and startup reports."""
    from importlib.util import find_spec

    from decomp.tools import mod_menu_manifest
    from tools import firmware_registry

    paths = [mod.INIT_SOURCE, mod_menu_manifest.SCHEMA_PATH, *mod_package_layout.manifests(mod.MODS)]
    reference = mod.build.TARGET
    for unit in reference.units:
        symbols = mod.DECOMP / unit.symbols
        if symbols.is_file():
            paths.append(symbols)
    for identifier in sorted({firmware, reference.firmware_id}):
        ranges = stock_facts.ledger_file(identifier, "function-ranges.json")
        if ranges.is_file():
            paths.append(ranges)
    entry = firmware_registry.load(firmware)
    if walkthrough := entry.get("walkthrough"):
        catalog_path = firmware_registry.relative_registry_path(walkthrough["path"], root=mod.ROOT)
        paths.append(catalog_path)
        catalog = read(catalog_path)
    else:
        facts = stock_facts.firmware_file(entry, "facts.json")
        catalog = None
        if facts.is_file():
            paths.append(facts)
            catalog = read(facts)["facts"].get("walkthrough", {}).get("value")
    if catalog and "menus" in catalog:
        for role in ("stock", "menus"):
            module = catalog["implementations"][role].split(":", 1)[0]
            paths.append(Path(find_spec(module).origin))
        if catalog["resources"]["raw_sections"]:
            paths.append(firmware_registry.source_path(entry))
    return paths


def read(path):
    return rooted_value(json.loads(Path(path).read_text()))


def arm32_target_policy(name):
    """Return a checked Cortex-R4 target policy, or None for another backend.

    Stock bytes, the located symbol map, and layout/body proofs are admitted
    by register_target before any compilation uses this policy.
    """
    path = TARGET_FILE.with_name(f'{name}.json')
    if not path.is_file():
        return None
    target = read(path)
    if (target.get('cpu') != 'cortex-r4' or target.get('unit') != 'app'
            or target.get('backend') is not None or target.get('arch') not in (None, 'arm32')):
        return None
    if (target.get('name') != name or target.get('firmware') != name
            or bool(target.get('symbol_map')) != (name != TARGET)):
        raise mod.ModError(f'{path}: inconsistent checked Cortex-R4 target policy')
    return target


def write(path, value):
    write_if_changed(path, describe(value))


def action_graph():
    graph = Graph(mod.ROOT)
    graph.rule(RULE, "$action", audit=True, runner=True)
    return graph


def edge(graph, step, output, *args, inputs=(), implicit=(), order=(), extra_outputs=()):
    argv = [str(PYTHON), "-m", "decomp.tools.mod_ninja_steps", step, str(output), *map(str, args)]
    graph.edge([output], RULE, inputs,
               implicit=[STEPS, DRIVER, *implicit], order=order, implicit_outputs=extra_outputs,
               variables={"action": shlex.join(argv)})


def target_policy_inputs(target_file, target, *, port):
    """The policy files every step reads for this target, whatever mods a request names."""
    policy = [target_file, *target_catalog_inputs(target["firmware"]), *planning_manifests()]
    for filename in ("mod.py", "mod_layout.py", "mod_package_layout.py", "mod_library_dependencies.py",
                     "mod_pinned_firmware.py",
                     "mod_availability.py", "mod_entry.py", "mod_port.py", "mod_symbols.py", "stock_code.py",
                     "stock_symbols.py", "build.py", "build_cpu.py", "build_symbols.py", "mod_core1_code.py",
                     "mod_core1_sites.py",
                     "mod_stock_values.py", "mod_thumb.py"):
        policy.append(HELPERS / filename)
    policy.append(mod_core1_sites.SITES)
    # The shared mod catalog, its ratchets and the target policies are read by
    # every step before it looks at an individual spec.
    policy.extend(sorted(mod.MODS.glob("*.json")))
    policy.extend(path for path in (mod.MODS / "ratchets", mod.MODS / "targets", mod.MODS / "include")
                  if path.exists())
    # A directory input changes only when entries come and go; the wiring
    # profile that selects the target's libraries is an input by content.
    wiring = mod_library_dependencies.wiring_path(mod.MODS, target)
    if wiring is not None and wiring.is_file():
        policy.append(wiring)
    policy.extend(binding_grades.inputs(target))
    if port:
        policy.extend(HELPERS / filename for filename in (
            "mod_facts.py", "mod_catalog.py", "mod_card_selection.py", "mod_film.py", "mod_hdmi.py",
            "mod_image_size.py", "mod_menu_read_return.py", "mod_bitmap_admission.py",
        ))
        policy.extend([mod.ROOT / "tools/function_bounds/__init__.py",
                       *(mod.ROOT / filename for filename in ("tools/corpus.py", "tools/prepared_inputs.py"))])
    return policy


def register_target(run, shared, target_name, *, inputs, symbols, tools, configuration_inputs=None,
                    qualification=None):
    """Register the common checked layout/header producer for this ARM target.

    Every request for the target shares this step and its outputs, so the
    step chooses its own policy inputs. A request's package files here would
    make each request change the command and run the step again.
    """
    target_file = TARGET_FILE.with_name(f"{target_name}.json")
    target_document = read(target_file)
    # A qualified target loads its stock through the port reader, the X70 included.
    policy = target_policy_inputs(target_file, target_document,
                                  port=bool(target_document.get("symbol_map")) or qualification is not None)
    if configuration_inputs is not None:
        configuration_inputs.update(policy)
    inputs = [*inputs, *target_catalog_inputs(target_document["firmware"])]
    catalog_input = boot_patch_catalog_input(target_document["firmware"])
    if catalog_input is not None:
        inputs = [*inputs, catalog_input]
    flash_input = flash_catalog_input(target_document["firmware"])
    if flash_input is not None:
        inputs = [*inputs, flash_input]
    # Committed symbol files settle names two of them place differently; a
    # published list has already settled them.
    repository = mod.build.repository_root(required=False) if stock_symbols.facts() is None else None
    if repository:
        symbol_path = Path(mod.build.UNITS[target_document['unit']]['symbols'])
        baseline, references = mod_ninja_replay.register_symbol_baseline(
            run, shared / "committed-symbols.tree", repository, Path("decomp") / symbol_path)
        if baseline is not None and baseline not in symbols:
            symbols.append(baseline)
        if configuration_inputs is not None:
            configuration_inputs.update(references)
            if baseline is not None:
                configuration_inputs.add(baseline)
    checked = shared / "target.json"
    header = shared / "target-include/x70mod_target.h"
    graph = action_graph()
    args = ((target_name, qualification) if qualification is not None
            else (target_name,) if target_name != TARGET else ())
    if qualification is not None:
        inputs = [*inputs, qualification]
    # The header defines the stock words any maintained mod source asks for,
    # so the step reads every mod source it scans.
    from decomp.tools import mod_source_files
    scanned = [path for pattern in ("*.c", "*.S") for path in mod_source_files.source_files(mod.MODS, pattern)]
    edge(graph, "target", checked, header, *args, inputs=[*inputs, *symbols],
         implicit=[*policy, *tools, mod.ROOT / "tools/firmware_registry.py", *scanned],
         extra_outputs=[header])
    run.register("arm-target", graph)
    return checked, header


def target_catalog_inputs(firmware):
    """Inputs read when the target resolves its published body and SoC."""
    from tools import catalog_records

    files = [mod.ROOT / "firmware/body-identities.json",
             *sorted(catalog_records.firmware_tree().glob("*/*/firmware.json"))]
    published = catalog_records.firmware_records().get(firmware)
    if published is not None:
        body = catalog_records.body_directory(published[1]["body_id"]) / "body.json"
        if body.is_file():
            files.append(body)
    return files


def boot_patch_catalog_input(firmware):
    """The checked boot-patch facts that provide generated target fields."""
    from tools import firmware_registry
    from tools.bringup import catalog_files
    entry = firmware_registry.load(firmware)
    path = catalog_files.catalog_path(entry) / "boot-patch.generated.json"
    return path if path.is_file() else None


def boot_patch_resident_base(firmware):
    """The catalog's boot-patch resident base for a firmware, or None."""
    path = boot_patch_catalog_input(firmware)
    if path is None:
        return None
    document = read(path)
    if document.get("firmware_id") != firmware:
        raise mod.ModError(f"{path}: boot-patch facts name another firmware")
    space = document.get("resident_space")
    if not isinstance(space, dict) or type(space.get("address")) is not int:
        raise mod.ModError(f"{path}: boot-patch facts lack a resident address")
    return space["address"]


def boot_patch_target_fields(target):
    """Generated target fields from the firmware's checked boot-patch facts."""
    firmware = target.get("firmware")
    if not isinstance(firmware, str):
        return {}
    resident_base = boot_patch_resident_base(firmware)
    return {} if resident_base is None else {"boot_patch_resident_base": resident_base}


def flash_catalog_input(firmware):
    """The checked flash facts that provide generated target fields."""
    from tools import firmware_registry
    from tools.bringup import catalog_files
    entry = firmware_registry.load(firmware)
    path = catalog_files.catalog_path(entry) / "flash.generated.json"
    return path if path.is_file() else None


def flash_target_fields(target):
    """Generated target fields from the firmware's checked flash facts."""
    firmware = target.get("firmware")
    if not isinstance(firmware, str):
        return {}
    path = flash_catalog_input(firmware)
    if path is None:
        return {}
    document = read(path)
    if document.get("firmware_id") != firmware:
        raise mod.ModError(f"{path}: flash facts name another firmware")
    fields = {}
    window = document.get("window")
    if isinstance(window, dict):
        if type(window.get("address")) is int:
            fields["nor_flash_window"] = window["address"]
        if type(window.get("size")) is int:
            fields["nor_flash_size"] = window["size"]
    for check in document.get("state_checks", ()):
        if isinstance(check, dict) and check.get("name") == "flash driver initialized":
            if type(check.get("value")) is int:
                fields["nor_flash_ready_value"] = check["value"]
            break
    return fields


def inspection_compile_graph(obj, facts, recipe, depfile_tool, *, source, implicit, order):
    """Inspect GCC's warnings before publishing an inspection object."""
    graph = Graph(mod.ROOT)
    graph.rule(COMPILE, "$action", depfile="$compile_depfile", audit=True, runner=True)
    helpers = ("build.py", "build_graph.py", "build_toolchain.py", "mod.py", "mod_elf.py", "mod_picture_metadata.py", "mod_port.py",
               "mod_availability.py", "ninja_graph.py")
    argv = [str(PYTHON), "-m", "decomp.tools.mod_ninja_compile", "inspect",
            *map(str, (obj, facts, recipe, depfile_tool))]
    graph.edge([obj], COMPILE, [source, recipe],
               implicit=[COMPILE_STEP, PYTHON, depfile_tool, *(HELPERS / helper for helper in helpers), *implicit],
               order=order, implicit_outputs=[facts],
               variables={"action": shlex.join(argv), "compile_depfile": str(obj) + ".d"})
    return graph


def object_cache_debug(argv):
    """Debug information names source paths, so those objects hash the line markers too."""
    return any(argument.startswith("-g") and argument != "-g0" for argument in map(str, argv[1:]))


def compile_backend_object(argv, output, dep_target, cache, *, cwd, run, assembly=False):
    """Use the shared object recipe from a backend's own Ninja compile edge."""
    code, depfile = ninja_action.compile_object(
        [os.fspath(argument) for argument in argv], cache, Path(output).parent, Path(output),
        dep_target=dep_target, assembly_output=Path(output).name if assembly else None)
    if code:
        raise subprocess.CalledProcessError(code, [os.fspath(argument) for argument in argv])
    return Path(depfile)


def object_cache_directory(run):
    """One object cache per build root, shared by all its Ninja workspaces."""
    return run.build_root / OBJECT_CACHE


def native_compile_graph(obj, facts, cwd, argv, depfile_tool, *, source, implicit, order,
                         shape=None, shape_tools=None, status=None, diagnostics=None, source_inputs=None,
                         cache=None, stack_usage=None):
    """Build the object directly; only selection and placement need the ELF facts.

    With stack_usage, the compile also publishes GCC's -fstack-usage report
    there; argv must carry the flag."""
    if (status is None) != (diagnostics is None):
        raise ValueError('Captured native compilation needs status and diagnostics outputs')
    if status is not None and (shape is not None or len({obj, status, diagnostics}) != 3
                              or any(path.parent != obj.parent for path in (status, diagnostics))):
        raise ValueError('Captured native compilation needs distinct sibling outputs without a shape')
    graph = Graph(cwd)
    graph.rule(COMPILE, "$action", depfile=True, audit=True, runner=True)
    graph.rule(COMPILE_FACTS, "$action", audit=True, runner=True)
    depfile = f"{obj}.d"
    companions = (diagnostics, status) if status is not None else ()
    # Keep GCC's cwd and relative source spelling. The depfile tool resolves
    # aliases before Ninja can collapse symlink/.. segments lexically.
    options = ["--output", obj, "--temporary-parent", obj.parent, "--depfile", depfile,
               "--source", source, "--depfile-tool", depfile_tool]
    if cache is not None:
        options += ["--cache", cache]
    if source_inputs is not None:
        options += ["--source-inputs", source_inputs]
    if status is not None:
        options += ["--status", status, "--diagnostics", diagnostics]
    if stack_usage is not None:
        if status is not None or STACK_USAGE not in map(str, argv):
            raise ValueError("A stack report needs a native compile with -fstack-usage")
        options += ["--stack-usage", stack_usage]
    action = action_invocation("compile", *options, "--", *argv)
    graph.edge([obj], COMPILE, [source], implicit=[depfile_tool, *implicit],
               order=order,
               implicit_outputs=(*companions, *((source_inputs,) if source_inputs else ()),
                                 *((stack_usage,) if stack_usage else ())),
               variables={"action": action})
    if shape is not None:
        normalizer, openssl = shape_tools
        action = action_invocation("shape", "--object", obj, "--output", shape,
                                   "--normalizer", normalizer, "--openssl", openssl)
        graph.rule(LINK_SHAPE, "$action", audit=True, runner=True)
        tools = tuple(dict.fromkeys((normalizer, openssl)))
        graph.edge([shape], LINK_SHAPE, [obj], implicit=tools,
                   variables={"action": action})
    if facts is None:
        return graph
    facts_argv = [str(PYTHON), "-m", "decomp.tools.mod_ninja_compile", "facts", str(obj), str(facts)]
    facts_options = ["--directory", mod.ROOT, "--object", obj, "--output", facts]
    facts_action = action_invocation("facts", *facts_options, "--", *facts_argv)
    helpers = ("mod.py", "mod_elf.py", "mod_thumb.py", "mod_picture_metadata.py", "mod_port.py", "mod_availability.py", "ninja_graph.py")
    facts_inputs = [COMPILE_STEP, PYTHON, *(HELPERS / helper for helper in helpers)]
    if cache is not None and status is None:
        # Facts depend only on the object's bytes and the code that reads them.
        readers = hashlib.sha256(b"".join(path.read_bytes() for path in
                                          (COMPILE_STEP, *(HELPERS / helper for helper in helpers)))).hexdigest()
        facts_action = action_invocation("facts", *facts_options, "--cache", cache,
                                         "--reader-hash", readers[:16], "--", *facts_argv)
    graph.edge([facts], COMPILE_FACTS, [obj if shape is None else shape],
               implicit=facts_inputs,
               order=[obj] if shape is not None else [],
               variables={"action": facts_action})
    return graph


OUTPUT_DIRECTORIES = frozenset(("out", "gen", "tests", "__pycache__", ".git"))
DECLARATION_SUFFIXES = frozenset((".c", ".S", ".h", ".inc", ".def", ".json"))


def source_inventory(directory, suffixes=None, *, configuration_inputs=None):
    """Track source names without depending on directory mtimes or test output.

    Git decides which paths are sources: ignored build output stays out of the
    graph, while tracked and untracked files Git would add remain. A directory
    outside a checkout is walked as before, for fixture trees."""
    from decomp.tools.mod_source_files import record_directory, repository_files

    directory = Path(directory).resolve()
    walked = repository_files(directory)
    if walked is None:
        walked = []
        for root, dirs, names in os.walk(directory):
            dirs[:] = sorted(d for d in dirs if d not in OUTPUT_DIRECTORIES)
            walked.extend(Path(root, name) for name in names)
    files, groups = [], {}
    for path in walked:
        parts = path.relative_to(directory).parts
        if (OUTPUT_DIRECTORIES.intersection(parts) or not path.is_file()
                or (suffixes is not None and path.suffix not in suffixes)):
            continue
        groups.setdefault(path.parent, []).append(path)
        # Walkthrough scripts are test inputs, not sources. Their directory
        # stays recorded, so a new header there can still shadow an include.
        if "walkthroughs" in parts and path.suffix == ".py":
            continue
        files.append(path)
    record_directory(configuration_inputs, directory, [], root=directory)
    for parent in sorted(groups):
        record_directory(configuration_inputs, parent, groups[parent], root=directory)
    return files


def mapped_inputs(registry, entry, unit):
    manifest = registry.mapped_manifest(entry, unit)
    return [registry.unit_path(entry, "mapped", unit) / "manifest.json",
            *(mod.ROOT / section["file"] for section in manifest["sections"])]


def function_input(entry):
    """The firmware's committed function-bound slice."""
    return function_inputs(entry)[0]


def function_inputs(entry):
    """The firmware's committed function-bound slice, or its selected published list."""
    if stock_symbols.facts() is not None:
        return [stock_symbols.path(entry["id"])]
    from decomp.tools import mod_symbols
    from tools import function_bounds

    corrections = mod_symbols._boundary_corrections_path(entry)
    return [function_bounds.slice_path(entry),
            *([corrections] if corrections is not None and corrections.is_file() else [])]


def port_inputs(target, registry):
    """Declare located or reviewed maps and every stock proof they read."""
    entry = registry.load(target["firmware"])
    reference = registry.load(TARGET)
    if stock_symbols.facts() is not None:
        units = {"main", *target["stock_units"], *stock_symbols.units(entry)}
        return [stock_facts.firmware_file(reference, "facts.json"), mod.LIBS / "resources/catalog/hooks.json",
                *(path for firmware, selected in ((entry, sorted(units)), (reference, ["main"]))
                  for path in (stock_symbols.path(firmware["id"]), firmware["_dir"] / "firmware.json",
                               *(item for unit in selected for item in mapped_inputs(registry, firmware, unit))))]
    symbol_map = mod.ROOT / target["symbol_map"]
    files = [symbol_map, stock_facts.firmware_file(reference, "facts.json"), mod.LIBS / "resources/catalog/hooks.json"]
    located_map = symbol_map.suffix == '.json'
    if located_map:
        document = read(symbol_map)
        if document.get('format') == 'native-mod-symbols-v1':
            units = {export.get('proof', export)['unit'] for export in document['exports']}
        elif document.get('format_version') == 2:
            located = document['facts']['mod_symbols']['value']['symbols']
            units = {value['unit'] for value in located.values()}
        else:
            raise mod.ModError('The ARM32 Ninja port needs a checked symbol map')
    else:
        files.append(symbol_map.with_suffix('.json'))
        metadata = read(symbol_map.with_suffix('.json'))
        rows = list(csv.DictReader(symbol_map.read_text().splitlines(), delimiter='\t'))
        units = {row.get('other_unit', 'main') for row in rows}
        if metadata.get('schema') not in (1, 2) or not units <= set(registry.unit_names(entry)):
            raise mod.ModError('symbol map unit identities mismatch')
        for row in rows:
            if row['tier'] == 'reviewed-data':
                evidence = json.loads(row['evidence'])
                files.extend(layout_inputs(mod.ROOT / evidence['layout_map'], registry))
            elif row['tier'] == 'reviewed-native-data':
                files.append(stock_facts.registered_ledger_file(entry, 'mod-native-reviewed.json'))
    ledger = registry.path(entry, "ledger")
    catalog_sites = stock_facts.registered_ledger_file(entry, "catalog-bound-sites.policy.json")
    if catalog_sites.is_file():
        files.append(catalog_sites)
    for filename in ("mod-native-functions.json", "mod-native-hook-sites.json"):
        native = stock_facts.registered_ledger_file(entry, filename)
        if located_map and native.is_file():
            files.append(native)
            units.update(export.get("proof", export)["unit"] for export in read(native).get("exports", ()))
    pairs = ledger / "mod-pairs-reviewed.tsv"
    if located_map and pairs.is_file():
        files.append(pairs)
        units.update(row.get("other_unit") or "main"
                     for row in csv.DictReader(pairs.read_text().splitlines(), delimiter="\t"))
    for firmware, stock_units, corpus_units in (
        (entry, set(target["stock_units"]) | units | {"main"}, units if located_map else ()),
        (reference, {"main"}, {"main"} if located_map else ()),
    ):
        files.append(firmware["_dir"] / "firmware.json")
        symbols = stock_facts.registered_ledger_file(firmware, "symbols.tsv")
        if symbols.is_file():
            files.append(symbols)
        for unit in sorted(stock_units):
            files.extend(mapped_inputs(registry, firmware, unit))
        if corpus_units:
            files.extend(function_inputs(firmware))
    return files


def layout_inputs(path, registry):
    """List the files read by one reviewed layout contract's stock proofs."""
    layout = read(path)
    files = [path]
    for firmware in layout.get('firmware_hashes', {}):
        entry = registry.load(firmware)
        files.extend((entry['_dir'] / 'firmware.json', *mapped_inputs(registry, entry, 'main')))
    for proof in layout.get('proofs', {}).values():
        entry = registry.load(proof['firmware'])
        files.append(entry['_dir'] / 'firmware.json')
        if proof.get('space', 'mapped') == 'dat-xor-ff':
            files.append(registry.source_path(entry))
        else:
            files.extend(mapped_inputs(registry, entry, 'main'))
            if proof.get('unit', 'main') != 'main':
                files.extend(mapped_inputs(registry, entry, proof['unit']))
    return list(dict.fromkeys(files))


def target_inputs(target_file, target):
    from decomp.tools import mod_layout

    registry = mod_layout.registry
    layout = read(stock_facts.target_file(target, "layout_map"))
    files = [target_file, stock_facts.target_file(target, "layout_map")]
    if target.get("mod_facts"):
        files.append(stock_facts.target_file(target, "mod_facts"))
    if target.get("symbol_map"):
        files.extend(port_inputs(target, registry))
    else:
        for firmware in sorted({target["firmware"], *layout.get("firmware_hashes", {})}):
            entry = registry.load(firmware)
            files.append(entry["_dir"] / "firmware.json")
            files.extend(mapped_inputs(registry, entry, "main"))
        files.extend(function_inputs(registry.load(target["firmware"])))
    for proof in layout.get("proofs", {}).values():
        entry = registry.load(proof["firmware"])
        if proof.get("space", "mapped") == "dat-xor-ff":
            files.append(registry.source_path(entry))
        elif proof.get("unit", "main") != "main":
            files.extend(mapped_inputs(registry, entry, proof["unit"]))
    # The target's library wiring profile selects its libraries, as on the AArch64 path.
    wiring = mod_library_dependencies.wiring_path(mod.MODS, target)
    if wiring is not None:
        files.append(wiring)
    return list(dict.fromkeys(files))


def check_supported(request):
    target = arm32_target_policy(request.target)
    if target is None:
        raise mod.ModError(f'ARM32 Ninja needs a checked Cortex-R4 target: {request.target}')
    if request.mode not in ('image', 'runtime'):
        raise mod.ModError('ARM32 Ninja supports image and runtime modes')
    mod.refuse_emulator_only(request.specs, request.mode)
    if isinstance(request.region, str):
        raise mod.ModError('This ARM32 request needs an address:size region')
    if request.candidate_region is not None and (
            request.mode != 'image' or request.region is not None or request.nonce is not None
            or request.region_candidates is not None or request.bare_image):
        raise mod.ModError('candidate region is separate from check/runtime/explicit-region builds')
    if request.default_flags is not None and (
            not isinstance(request.default_flags, (tuple, list))
            or any(not isinstance(flag, str) or any(char in flag for char in '\0\r\n')
                   for flag in request.default_flags)):
        raise mod.ModError('Default compiler flags must be an ordered sequence of argument strings')
    if request.region_candidates is not None:
        if request.region is not None or not request.region_candidates:
            raise mod.ModError('Region candidates must be nonempty and separate from an explicit region')
        target = read(TARGET_FILE.with_name(f'{request.target}.json'))
        checked = {(address, size) for address, size, _ in mod.target_regions(target)}
        candidates = tuple(tuple(pair) for pair in request.region_candidates)
        if len(set(candidates)) != len(candidates) or not set(candidates) <= checked:
            raise mod.ModError('Region candidates must be unique checked target regions')
    mod.check_build_mode(request.build_mode)
    if request.mode == "runtime" and request.bare_image:
        raise mod.ModError("A bare fixture is an image build option")
    if request.nonce is not None and (
        request.mode != "runtime" or type(request.nonce) is not int or not 0 < request.nonce <= 0xffffffff
    ):
        raise mod.ModError("Runtime nonce must be a nonzero 32-bit integer")
    return target


@dataclass(frozen=True)
class RequestProjection:
    """Keep the user's dependency closure distinct from target-owned mods."""

    requested: tuple[dict, ...]
    target_mods: tuple[dict, ...]
    required_names: tuple[str, ...]
    options: tuple = ()

    @property
    def items(self) -> tuple[dict, ...]:
        return self.requested + self.target_mods

    @property
    def requested_names(self) -> frozenset[str]:
        return frozenset(item["name"] for item in self.requested)

    def active(self, names) -> list[dict]:
        # Library resolution and runtime flags modify these working copies.
        selected = set(names)
        return [copy.deepcopy(item) for item in self.items if item["name"] in selected]

    def configure(self, items) -> list[dict]:
        """Apply the selection's option values to these working copies."""
        return mod.configure(items, self.options)

    def require_available(self, disabled) -> None:
        required = set(self.required_names)
        unavailable = [(name, disabled[name]) for item in self.items
                       if (name := item["name"]) in required and name in disabled]
        if unavailable:
            raise mod.ModError("Required target mod unavailable: " + "; ".join(
                f"{name}: {reason['message']}" for name, reasons in unavailable for reason in reasons))

    def manifest_fields(self, entries, report) -> dict:
        requested = self.requested_names
        fields = dict(mods=[entry for entry in entries if entry["name"] in requested],
                      availability=[row for row in report if row["name"] in requested])
        if self.options:
            fields["options"] = {
                owner: dict(values) for owner, values in sorted(self.options)
            }
        if self.required_names:
            fields["required_mods"] = list(self.required_names)
            fields["target_mods"] = [entry for entry in entries if entry["name"] not in requested]
        return fields


def project_request(request: Request, target) -> RequestProjection:
    """Resolve selection and target policy without scheduling any build work."""
    check_supported(request)
    requested = tuple(mod.resolve_mods(request.specs, target_name=target.get("name")))
    if not requested:
        raise mod.ModError("ARM32 Ninja needs at least one requested mod")
    added: tuple[dict, ...] = ()
    required: tuple[str, ...] = ()
    if not request.bare_image and request.target_required_mods:
        added = tuple(mod.required_target_mods(target, requested, request.mode))
        required = tuple(target.get("required_mods", {}).get(request.mode, ()))
    options = tuple((owner, tuple((name, value) for name, value in values)) for owner, values in request.options)
    projection = RequestProjection(requested, added, required, options)
    mod.refuse_other_firmware(projection.items, request.target)
    names = {item["name"] for item in projection.items}
    for owner, _ in options:
        library = owner.removeprefix(mod.LIB_PREFIX)
        if owner not in names and not (owner != library and (mod.LIBS / library / "lib.json").is_file()):
            raise mod.ModError(f"option owner {owner} is neither a selected mod nor a library")
    for item in projection.items:
        name = item["name"]
        if (Path(name).name != name or name in ("", ".", "..", mod.INIT_MOD, mod.RUNTIME_MOD)
                or name.startswith(mod.LIB_PREFIX)):
            raise mod.ModError(f"Invalid or reserved mod name: {name}")
        if item["meta"].get("candidate_regions", {}).get(request.target) and request.candidate_region is None:
            raise mod.ModError("Candidate mods require an explicit candidate-region build")
    if request.candidate_region is not None:
        mod.candidate_policy([str(item['directory']) for item in requested], request.target,
                             request.candidate_region, target)
    return projection


def library_inventory(items, target, *, layout_inputs=None):
    """Track every possible library input, including partial closures."""
    return resolve_library_inventory(copy.deepcopy(items), target, layout_inputs=layout_inputs)


def planning_manifests():
    """Every manifest the planning steps read besides the request's own
    libraries: shared-part classification (mod.catalog_manifests) and the
    stock-owner table read every lib.json and mod.json, other processors'
    variants included, so each step that runs them declares all of them."""
    from decomp.tools.mod_source_files import source_files
    return list(dict.fromkeys((*(path for path, _ in mod.catalog_manifests()),
                               *source_files(mod.LIBS, "lib.json"))))


def resolve_library_inventory(items, target, *, layout_inputs=None):
    """Resolve library include closures on the supplied working copies."""
    try:
        kwargs = {} if layout_inputs is None else {"layout_inputs": layout_inputs}
        return mod.resolve_libs(items, target=target, **kwargs)
    except mod.TargetLibraryError as error:
        # Resolution visits the complete request before reporting missing
        # target implementations. The partial closures still feed declaration.
        return error.libraries


def _include_argument(argument, *, owner, directory, roots, api):
    """A compile command's include path in the generator's own process: the
    compiler's staged view (src/<owner>, modinc, include, app, generated,
    target-include) becomes the directory each name stands for."""
    for flag in ("-I", "-iquote"):
        if argument.startswith(flag):
            path = argument[len(flag):]
            break
    else:
        return argument
    staged = {"modinc": roots.mod_include, "include": roots.include, "app": roots.app,
              "generated": api.directory, "target-include": roots.target_header.parent}
    root = f"src/{owner}"
    if path == root:
        return flag + str(directory)
    if path.startswith(root + "/"):
        return flag + str(directory / path[len(root) + 1:])
    name, _, rest = path.partition("/")
    if name in staged:
        return flag + os.path.normpath(staged[name] / rest)
    return argument


def asset_compile_context(items, bundles, materialized, compile_inputs):
    """The preprocessor command for each source a declaration generator reads,
    from the same ARM32 compile the build runs. Returns the context and the
    files its generation must be ordered after."""
    generated, ordering = {}, []
    for name in sorted(bundles):
        bundle = bundles[name]
        if name not in materialized:
            # Declaration-reader bundles may contain stale outputs from a
            # previous generation. Exposing their directories here lets
            # readers preprocess each other's generated declarations and
            # records a dependency cycle. Only ready, materialized bundles
            # belong in the declaration scan's generated include context.
            continue
        # The owner and the file name order these inputs. A bundle's directory
        # is the hash of its own recipe, and that recipe names these files, so
        # ordering by the path would make two recipes' hashes depend on each
        # other and let one build spell an identical input set either way.
        headers = tuple(sorted(path for path in bundle.members
                               if path.suffix in (".h", ".inc", ".def")))
        ordering.extend(headers)
        generated[name] = mod_compile.GeneratedInputs(bundle.directory, (), headers)
    _, _, roots, jobs = compile_jobs(items, generated=generated, **compile_inputs)
    api = compile_inputs["api"]
    ordering.extend(api.headers)
    ordering.append(roots.target_header)
    sources = {}
    for job in jobs:
        # Only the component's own sources declare things; a generated source
        # is one more bundle's output and is not read here.
        if job.source.suffix != ".c" or not job.source.resolve().is_relative_to(job.item.directory):
            continue
        bundle = generated.get(job.item.name)
        directory = bundle.directory if bundle else job.item.directory
        arguments = [_include_argument(argument, owner=job.item.name, directory=directory,
                                       roots=roots, api=api)
                     for argument in job.argv[:-2]]
        sources[str(job.source.resolve())] = [
            *arguments, "-DFM_DECLARATIONS_READ", "-E", str(job.source.resolve())]
    return {"sources": sources}, list(dict.fromkeys(ordering))


def prepare_assets(run, root, items, target, *, selection=None, mod_selection=None,
                   jobs=None, diagnostic=False, compile_inputs=None, stop_after=None,
                   return_refusals=False):
    """Register one asset bundle per owner in this availability attempt.

    A declaration generator whose sources read FM_ declarations gets the
    build's compile context. Discover its bundle directory first, then register
    its producer after the other bundles' generated headers are materialized.
    Those headers become Ninja inputs, so a clean build orders it after them."""
    bundles = {}
    selection = [item["name"] for item in items] if selection is None else list(selection)
    mod_selection = [] if mod_selection is None else list(mod_selection)
    directories = {item["name"]: Path(item["directory"]).resolve().relative_to(mod.ROOT).as_posix()
                   for item in items
                   if item.get("directory") and Path(item["directory"]).resolve().is_relative_to(mod.ROOT)}

    def register(item, **options):
        try:
            return mod_ninja_assets.register_assets(run, root, item["directory"],
                                                    target=target, selection=selection,
                                                    mod_selection=mod_selection,
                                                    directories=directories, **options)
        except modassets.AssetError as error:
            if diagnostic and isinstance(error, modassets.TargetAssetError):
                raise mod.TargetInputError(item["name"], str(error)) from error
            raise mod.ModError(f"{item['name']}: {error}") from error

    # Asset dependencies order generators without changing library link order.
    items = list(items)
    known = {item["name"] for item in items}
    for item in items:
        if (bundle := register(item, context_required=False)) is None:
            continue
        bundles[item["name"]] = bundle
        for owner, member, flag in bundle.dependencies:
            if owner in known:
                continue
            if not owner.startswith(mod.LIB_PREFIX):
                raise mod.ModError(f"Unknown asset producer: {owner}")
            producer = mod.load_lib(owner.removeprefix(mod.LIB_PREFIX))
            closure = mod.resolve_libs([producer], target=target)
            for dependency in [*closure, producer]:
                if dependency["name"] not in known:
                    known.add(dependency["name"])
                    items.append(dependency)
                    directories[dependency["name"]] = dependency["directory"].relative_to(mod.ROOT).as_posix()
    readers = [item for item in items
               if item["name"] in bundles and bundles[item["name"]].compile_context]
    deferred = {name for name, bundle in bundles.items() if bundle.dependencies}
    ready = {name: bundle for name, bundle in bundles.items()
             if name not in deferred and name not in {item["name"] for item in readers}}
    if ready:
        run.build(*(bundle.report for bundle in ready.values()), jobs=jobs)
        refused = {name: bundle.refusal for name, bundle in ready.items()
                   if bundle.refusal is not None}
        if refused and stop_after is not None and not return_refusals:
            # A request for one bundle does not need a mod the target refuses
            # (an XP4 installer on another body): leave that mod out.
            ready = {name: bundle for name, bundle in ready.items()
                     if name not in refused or name in stop_after}
            refused = {name: message for name, message in refused.items() if name in stop_after}
        if refused:
            if return_refusals:
                return {name: ready[name] for name in refused}
            name, message = sorted(refused.items())[0]
            if diagnostic:
                raise mod.TargetInputError(name, message)
            raise mod.ModError(f"{name}: {message}")
        run.build(*(mod_ninja_assets.register_materialization(run, bundle)
                    for bundle in ready.values()), jobs=jobs)
    if readers and stop_after is None:
        if compile_inputs is None:
            raise mod.ModError("Declaration generation needs the build's compile context")
        context_bundles = {name: bundle for name, bundle in bundles.items() if name not in deferred}
        context, ordering = asset_compile_context(items, context_bundles, set(ready), compile_inputs)
        for item in readers:
            bundles[item["name"]] = register(item, compile_context=context, ordering_inputs=ordering)
        run.build(*(bundles[item["name"]].report for item in readers), jobs=jobs)
        if return_refusals:
            refused = {item["name"]: bundles[item["name"]] for item in readers
                       if bundles[item["name"]].refusal is not None}
            if refused:
                return refused
    if stop_after is not None:
        materialized = dict(ready)
        active = set()

        def build_asset(name):
            if name in materialized:
                return materialized[name]
            if name not in bundles:
                raise mod.ModError(f"Missing requested asset producer: {name}")
            if name in active:
                raise mod.ModError(f"Asset dependency cycle: {name}")
            active.add(name)
            discovered = bundles[name]
            generated_inputs = {}
            ordering_inputs = []
            for owner, member, flag in discovered.dependencies:
                dependency = build_asset(owner)
                path = dependency.directory / member
                if path not in dependency.members:
                    raise mod.ModError(f"{name}: {owner} does not produce {member}")
                generated_inputs[flag] = path
                ordering_inputs.append(path)

            item = next(item for item in items if item["name"] == name)
            compile_context = None
            if discovered.compile_context:
                if compile_inputs is None:
                    raise mod.ModError("Declaration generation needs the build's compile context")
                context_bundles = {**bundles, **materialized}
                compile_context, context_ordering = asset_compile_context(
                    items, context_bundles, set(materialized), compile_inputs)
                ordering_inputs.extend(context_ordering)
            bundle = register(item, generated_inputs=generated_inputs,
                              compile_context=compile_context, ordering_inputs=ordering_inputs,
                              context_required=bool(discovered.compile_context))
            if bundle is None:
                raise mod.ModError(f"Missing requested asset producer: {name}")
            run.build(bundle.report, jobs=jobs)
            run.build(mod_ninja_assets.register_materialization(run, bundle), jobs=jobs)
            bundles[name] = materialized[name] = bundle
            active.remove(name)
            return bundle

        result = {name: build_asset(name) for name in sorted(stop_after)}
        return result
    pending = set(deferred)
    materialized = set(ready)
    by_name = {item["name"]: item for item in items}
    while pending:
        frontier = sorted(name for name in pending
                          if all(owner not in pending for owner, _, _ in bundles[name].dependencies))
        if not frontier:
            raise mod.ModError("Asset dependency cycle: " + ", ".join(sorted(pending)))

        # Reports for the predecessors have already run. Materialize each
        # predecessor once, together with any others needed by this frontier.
        producers = {}
        for name in frontier:
            for owner, _, _ in bundles[name].dependencies:
                if owner not in bundles:
                    raise mod.ModError(f"{name}: missing asset producer {owner}")
                if owner in materialized or owner in producers:
                    continue
                dependency = bundles[owner]
                if return_refusals and dependency.refusal is not None:
                    return {owner: dependency}
                producers[owner] = mod_ninja_assets.register_materialization(run, dependency)
        if producers:
            run.build(*producers.values(), jobs=jobs)
            materialized.update(producers)

        for name in frontier:
            arguments = {}
            inputs = []
            for owner, member, flag in bundles[name].dependencies:
                dependency = bundles[owner]
                path = dependency.directory / member
                if path not in dependency.members:
                    raise mod.ModError(f"{name}: {owner} does not produce {member}")
                arguments[flag] = path
                inputs.append(path)
            bundles[name] = register(by_name[name], generated_inputs=arguments, ordering_inputs=inputs)
        run.build(*(bundles[name].report for name in frontier), jobs=jobs)
        if return_refusals:
            for name in frontier:
                if bundles[name].refusal is not None:
                    return {name: bundles[name]}
        pending.difference_update(frontier)
    return bundles


def track_asset_bundles(bundles, configuration_inputs, environment_plans):
    for bundle in bundles.values():
        environment_plans[bundle.report] = bundle.environment_plans
        configuration_inputs.update([bundle.report, *bundle.configuration_inputs])


def asset_compile_inputs(run, bundles):
    materialized = [mod_ninja_assets.register_materialization(run, bundle) for bundle in bundles.values()]
    members = {owner: bundle.members for owner, bundle in bundles.items()}
    generated = {
        owner: mod_compile.GeneratedInputs(
            bundle.directory, bundle.sources,
            tuple(path for path in members[owner] if path.suffix in (".h", ".inc", ".def")),
        )
        for owner, bundle in bundles.items()
    }
    return materialized, members, generated


def compile_extension_items(run, work, items, *, target, generated, jobs, configuration_inputs,
                            environment_plans, compile, compile_inputs=None):
    """Compile an extension's items with the generated inputs of the ones the
    resident image does not link, next to the resident generated inputs."""
    # The mod's asset sources already link into the resident image. Its
    # extension can include their generated headers without relinking them.
    resident_headers = {}
    for item in items:
        owner = item.get("resident_owner")
        if owner is not None and (bundle := generated.get(owner)) is not None:
            resident_headers[item["name"]] = mod_compile.GeneratedInputs(
                bundle.directory, headers=bundle.headers)
    pending = [item for item in items
               if item["name"] not in generated and "resident_owner" not in item]
    bundles = prepare_assets(run, work / "extension-generated", pending, target, jobs=jobs,
                             compile_inputs=compile_inputs)
    track_asset_bundles(bundles, configuration_inputs, environment_plans)
    for owner, bundle in bundles.items():
        if bundle.refusal is not None:
            raise mod.ModError(f"extension library {owner}: {bundle.refusal}")
    materialized, _, extension_generated = asset_compile_inputs(run, bundles)
    if materialized:
        run.build(*materialized, jobs=jobs)
    return compile(items, {**generated, **resident_headers, **extension_generated})


def selected_catalog(run, root, items, members, *, target_file, symbol_root, **options):
    library = next((item["name"] for item in items if item.get("library") == "resources/catalog"), None)
    if library is None:
        return None, None
    catalog = mod_ninja_catalog.register_catalog(
        run, root, target_file=target_file, symbols=symbol_root,
        owners=[item["name"] for item in items],
        contributions=[(owner, path) for owner, paths in members.items()
                       for path in paths if path.name == "native-catalog.json"],
        **options,
    )
    return library, catalog


def catalog_compile_inputs(generated, library, catalog):
    if library in generated:
        raise mod.ModError("The catalog library cannot have two generated include roots")
    generated[library] = mod_compile.GeneratedInputs(catalog.directory, headers=catalog.includes.headers)


def inspect_incomplete_libraries(run, work, declared, checked, *, items, target, library_target=None, target_file,
                                 target_proof, symbol_root, build_mode, shared, api, header,
                                 registration, environment_plans, jobs):
    """Compile available pieces of refused closures solely to report unmet stock inputs."""
    from decomp.tools import mod_layout

    library_target = target if library_target is None else library_target
    incomplete = read(declared).get("incomplete")
    if not incomplete:
        return declared
    fields = read(checked)["fields"]
    by_name = {item["name"]: item for item in items}
    plans, inputs = [], [declared, checked]
    configuration_inputs = registration.configuration_inputs
    root = shared.parent
    compile_inputs = dict(shared=shared, mode="image", build_mode=build_mode, api=api,
                          registration=registration)
    for index, (consumer, expected) in enumerate(incomplete):
        pending = library_inventory([by_name[consumer]], library_target)
        if [lib["name"] for lib in pending] != expected:
            raise mod.ModError(f"{consumer}: incomplete library selection changed")
        refusals = []
        while True:
            try:
                for library in pending:
                    if reasons := mod.target_incompatibilities(library, target):
                        raise mod.TargetInputError(library["name"], reasons[0]["message"])
                # A library whose layout facts are unreviewed cannot compile;
                # report it like any other unavailable stock input so the
                # remaining closure still decides which consumer mods are
                # available. Required mods still fail in require_available.
                unmet = [(library["name"], [name for name in library["meta"].get("layout_fields", [])
                                            if fields.get(name, {}).get("status") != "reviewed"])
                         for library in pending]
                unmet = [(owner, names) for owner, names in unmet if names]
                if unmet:
                    refused = {owner for owner, _ in unmet}
                    refusals.extend(dict(kind="layout", owner=owner,
                                         message=f"{owner}: layout evidence unavailable: {', '.join(names)}")
                                    for owner, names in unmet)
                    pending = [library for library in pending if library["name"] not in refused]
                    if not pending:
                        members, generated, materialized = {}, {}, []
                        break
                    continue
                _, errors = mod_layout.requirements(pending, fields)
                if errors:
                    raise mod.ModError("\n".join(errors))
                bundles = prepare_assets(run, root / "generated", pending, target, jobs=jobs, diagnostic=True,
                                         compile_inputs=compile_inputs)
                track_asset_bundles(bundles, configuration_inputs, environment_plans)
                inputs.extend(bundle.report for bundle in bundles.values())
                for owner, bundle in bundles.items():
                    if (refusal := bundle.refusal) is not None:
                        raise mod.TargetInputError(owner, refusal)
                materialized, members, generated = asset_compile_inputs(run, bundles)
                library, catalog = selected_catalog(run, root / "catalog", pending, members,
                                                    target_file=target_file, symbol_root=symbol_root,
                                                    target_proof=target_proof, allow_refusal=True)
                if catalog is not None:
                    run.build(catalog.status, jobs=jobs)
                    configuration_inputs.add(catalog.status)
                    inputs.append(catalog.status)
                    if (refusal := catalog.refusal) is not None:
                        raise mod.TargetInputError(library, refusal)
                    mod_ninja_catalog.register_catalog_members(run, catalog)
                    catalog_compile_inputs(generated, library, catalog)
                    materialized.append(catalog.report)
                mod_ninja_target_headers.register_headers(
                    run, shared / "library-target-headers", pending, target, checked,
                    generated, members, configuration_inputs)
                break
            except mod.TargetInputError as error:
                # A refused library makes its consumer unavailable. Record the
                # reason and stop compiling this closure; later refusals would
                # only repeat the same availability decision.
                refusals.append(dict(kind="resource", owner=error.owner, message=str(error)))
                members, generated, materialized = {}, {}, []
                pending = []
                break
        inspection = None
        if build_mode == "inspection":
            asset_members = (path for paths in members.values() for path in paths)
            inspection = mod_ninja_inspection.register_inspection(
                run, root / "inspection", api, inspection_sources(pending, asset_members, header))
        objects = compile_items(run, shared, pending, mode="image", build_mode=build_mode,
                                generated=generated, api=api, inspection=inspection, registration=registration)
        object_plan = work / "incomplete" / str(index) / "objects.json"
        record_objects(object_plan, objects)
        inputs.extend([object_plan, *(Path(obj["facts"]) for obj in objects), *materialized])
        aliases = {name: stock for library in pending for name, stock in library["aliases"].items()}
        plans.append(dict(consumer=consumer, objects=str(object_plan), refusals=refusals, aliases=aliases,
                          events=[library["meta"] for library in pending]))
    diagnostic_plan = work / "incomplete" / "diagnostics.json"
    write(diagnostic_plan, plans)
    state = work / "diagnosed.json"
    graph = action_graph()
    edge(graph, "inspect-incomplete", state, declared, checked, diagnostic_plan,
         inputs=[diagnostic_plan, *dict.fromkeys(inputs)],
         implicit=[HELPERS / "mod_availability.py", HELPERS / "mod.py"])
    run.register(f"arm-{work.name}-inspect-incomplete", graph)
    run.build(state, jobs=jobs)
    return state


def inspection_sources(items, asset_members, target_header):
    """Collect the legacy identifier scope, including noncompiled asset sources."""
    from decomp.tools.mod_source_files import source_files

    suffixes = {".c", ".S", ".h"}
    paths = {target_header}
    for root in (*stock_facts.include_roots(), mod.HEADER.parent):
        paths.update(source_files(root, "*.h"))
    for item in items:
        paths.update(path for path in source_files(item["directory"], "*") if path.suffix in suffixes)
    paths.update(path for path in asset_members if path.suffix in suffixes)
    return tuple(sorted(paths))


def generated_source_overlay(shared, item, bundle):
    """Expose an owner's generated directory without writing into its sources."""
    from decomp.tools.build_io import symlink

    root = shared / "source-overlays" / identity([str(item.directory), str(bundle.directory)])
    root.mkdir(parents=True, exist_ok=True)
    entries = {source.name: source for source in item.directory.iterdir() if source.name != "gen"}
    entries["gen"] = bundle.directory
    for name, source in entries.items():
        symlink(source, root / name)
    for stale in root.iterdir():
        if stale.name not in entries:
            stale.unlink()
    return root


@dataclass
class CompileRegistration:
    """Keep one producer registration per compilation during graph assembly."""

    objects: set[str] = field(default_factory=set)
    overlays: dict[tuple[Path, Path], Path] = field(default_factory=dict)
    inventories: dict[Path, list[Path]] = field(default_factory=dict)
    include_inputs: dict[tuple[Path, ...], Path] = field(default_factory=dict)
    generated_inputs: set[Path] = field(default_factory=set)
    depfile_tool: Path | None = None
    shape_tools: tuple[Path, Path] | None = None
    shape_identity: str | None = None
    configuration_inputs: set[Path] = field(default_factory=set)
    default_flags: tuple[str, ...] | None = None
    capture_diagnostics: bool = False

    def include_inventory(self, run, shared, paths):
        # The GCC depfile tracks contents of used headers. An added or removed
        # name can also change which include root wins, even if the new file
        # is older than the object. Give Ninja a file listing the names.
        if paths not in self.include_inputs:
            names = {}
            for path in paths:
                if path not in self.inventories:
                    self.inventories[path] = source_inventory(path, configuration_inputs=self.configuration_inputs)
                names.update(dict.fromkeys(self.inventories[path]))
            inventory = shared / "compile-inputs" / (identity(list(map(str, paths))) + ".json")
            try:
                previous = read(inventory)
            except (OSError, ValueError):
                previous = []
            # Retained lint subninjas may still mention a removed header.
            # Give it Ninja's ordinary phony input semantics, like GCC -MP,
            # so a compiler depfile can trigger a rebuild after a header move.
            # Ninja canonicalizes `..`, so two spellings of one removed header
            # are one node. The workspace's missing-inputs subninja owns every
            # such edge, so one path never gets two.
            current = {os.path.normpath(name) for name in map(str, names)}
            run.register_missing_inputs([removed for removed in sorted({os.path.normpath(name) for name in previous}
                                                                        - current)
                                         if not Path(removed).is_relative_to(run.directory)])
            write(inventory, list(map(str, names)))
            self.include_inputs[paths] = inventory
        return self.include_inputs[paths]


def lint_physical_path(path, configuration_inputs):
    path = path.absolute()
    source = path.resolve(strict=True)
    if source == path:
        return source
    # A link can be retargeted to an older file. Watch the parent of each
    # symlink hop so a saved graph cannot keep linting the old destination.
    current = Path(path.anchor)
    pending = list(reversed(path.parts[1:]))
    hops = 0
    while pending:
        part = pending.pop()
        if part == "..":
            current = current.parent
            continue
        child = current / part
        if not child.is_symlink():
            current = child
            continue
        configuration_inputs.add(current)
        target = child.readlink()
        hops += 1
        if hops > 40:
            raise mod.ModError(f"{path}: too many source symlinks")
        if target.is_absolute():
            current = Path(target.anchor)
            pending.extend(reversed(target.parts[1:]))
        else:
            pending.extend(reversed(target.parts))
    if current != source:
        raise mod.ModError(f"{path}: lint input changed while configuring")
    return source


def register_lint(run, shared, items, configuration_inputs):
    """Give each physical file and effective lint policy one shared producer."""
    from decomp.tools.build_io import symlink
    from tools.ctest.ninja import HostTool, register_tool

    trusted = mod.trusted_stock_choice_sources()
    stamps = {}
    tool = None
    for item in items:
        for path, display, stock in mod.lint_source_scopes(item, directories=configuration_inputs):
            source = lint_physical_path(path, configuration_inputs)
            raw = display is not None
            trust = stock and source in trusted
            flags = [flag for enabled, flag in ((raw, "--raw"), (stock, "--stock-choice"),
                                                (trust, "--trusted-stock-choice")) if enabled]
            raw_asm = raw and str(display).endswith(".S")
            stock_asm = stock and path.suffix == ".S"
            if tool is None:
                tool = register_tool(run, mod.ROOT, HostTool(
                    "arm32-lint", HELPERS / "mod_ninja_lint.c", ("-std=c11", "-O2", "-Wall", "-Wextra", "-Werror")))
            key = identity([str(source), flags, raw_asm, stock_asm, str(tool)])
            if key in stamps:
                continue
            view = source
            if (raw_asm != (raw and str(source).endswith(".S"))
                    or stock_asm != (stock and source.suffix == ".S")):
                # Preserve the lexical suffix policy if an alias names the
                # physical file with a different extension.
                name = "source.S" if stock_asm else ".S" if raw_asm else "source"
                view = shared / "lint-input" / key / name
                symlink(source, view)
            stamp = shared / "lint" / f"{key}.ok"
            graph = Graph()
            graph.rule("arm32_lint", "$action", audit=True, runner=True)
            command = action_invocation("run", "--touch", stamp, "--", tool, *flags, view)
            graph.edge([stamp], "arm32_lint", [source], implicit=[tool, *([view] if view != source else [])],
                       variables={"action": command})
            run.register(f"arm32-lint-{key}", graph)
            stamps[key] = stamp
    for item in items:
        if mod.shared_code(item):
            directory = item["directory"]
            files = mod.shared_library_files(item, directories=configuration_inputs)
            # Loading the package validates its selected sources and private
            # include directories before linting the files it owns.
            sources = mod_package_layout.selected_sources(directory, "arm32", item["meta"])
            includes = mod_package_layout.private_include_dirs(directory, item["meta"])
            kind, name, manifest = ("lib", item["library"], "lib.json") if "library" in item else \
                ("mod", item["directory"], "mod.json")
            key = identity(["shared-lint", kind, str(name), *map(str, files)])
            stamp = shared / "shared-lint" / f"{key}.ok"
            graph = action_graph()
            edge(graph, "shared-lint", stamp, kind, name, inputs=[*files, *sources, *includes, directory / manifest],
                 implicit=[Path(mod.__file__), mod.MODS / "fujimod.json",
                           mod_package.ratchet_file(mod.MODS, mod_package_layout.RATCHET)])
            run.register(f"shared-lint-{key}", graph)
            stamps[key] = stamp
    return tuple(stamps.values())


def compile_jobs(items, *, shared, mode, build_mode="release", menu_item_count=28,
                 generated=None, api=None, registration=None, library_includes=None, profile=None):
    """The effective ARM32 compile of these items: what compile_items builds,
    and what an asset generator's compile context is derived from."""
    generated = generated or {}
    registration = CompileRegistration() if registration is None else registration
    defaults = (shlex.split(mod.mod_default_flags()) if registration.default_flags is None
                else registration.default_flags)
    profile = profile or mod_compile.Arm32Profile(
        mod.build.CC, (*shlex.split(mod.matching_flags()), *defaults),
        tuple(shlex.split(mod.compiler_mode_flags(build_mode, "arm32"))), mode, menu_item_count,
    )
    exceptions = (mod_package.read_exceptions(mod.MODS, mod_package.HEADERS)
                  if any(item["meta"].get("layer") for item in items) else ())
    layout_flags = mod.settings_layout_flags({item["name"] for item in items})
    selected = []
    for item in items:
        headers = mod_package.header_access(item, exceptions)
        registration.configuration_inputs.update(mod.architecture_flag_inputs(item, "arm32"))
        generated_dir = item["meta"].get("generated_source_directory")
        selected.append(mod_compile.CompileItem(
            item["name"], item["directory"], tuple(mod.mode_sources(item, build_mode)),
            (*shlex.split(mod.architecture_flags(item, "arm32")), *layout_flags),
            tuple(mod_package.header_libraries(item, headers)),
            item["directory"] / generated_dir if generated_dir else None, headers,
            public_headers=item.get("layout", False) and "library" not in item,
            private_includes=mod_package_layout.private_include_dirs(item["directory"], item["meta"]),
            thumb=mod.thumb_owner(item)))
    if library_includes is None:
        library_includes = {name: mod.LIBS / name.removeprefix(mod.LIB_PREFIX) / "include"
                            for item in selected for name in item.libraries}
    metadata = {item["name"]: item for item in items}
    library_generated_source_dirs = {}
    public_generated = set()
    for name in library_includes:
        item = metadata.get(name)
        if item is None and name.startswith(mod.LIB_PREFIX):
            item = mod.load_lib(name.removeprefix(mod.LIB_PREFIX))
        if item is not None and item["meta"].get("public_generated") is True:
            public_generated.add(name)
        if item is not None and (relative := item["meta"].get("generated_source_directory")):
            path = (item["directory"] / relative).resolve()
            if not path.is_relative_to(item["directory"].resolve()):
                raise mod.ModError(f"{name}: generated source directory escapes its component")
            library_generated_source_dirs[name] = path
    roots = mod_compile.CompileRoots(
        *stock_facts.include_roots(), mod.HEADER.parent,
        shared / "target-include/x70mod_target.h",
    )
    try:
        jobs = mod_compile.arm32_jobs(selected, profile, roots, library_includes,
                                      generated=generated, api=api,
                                      library_generated_source_dirs=library_generated_source_dirs,
                                      public_generated=frozenset(public_generated))
    except ValueError as error:
        raise mod.ModError(str(error)) from error
    return selected, profile, roots, jobs


def compile_items(run, shared, items, *, mode, build_mode="release", menu_item_count=28,
                  generated=None, api=None, inspection: mod_ninja_inspection.InspectionInputs | None = None,
                  registration=None, library_includes=None, profile=None, commands=None):
    """Register one Ninja producer per effective ARM32 compilation."""
    from decomp.tools.build_io import symlink
    from decomp.tools.mod_ninja_compile import stage_source_view
    from tools.ctest.ninja import HostTool, register_tool

    generated = generated or {}
    registration = CompileRegistration() if registration is None else registration
    registration.generated_inputs.update(path for bundle in generated.values()
                                         for path in (*bundle.sources, *bundle.headers))
    registration = CompileRegistration() if registration is None else registration
    if (build_mode == "inspection") != (inspection is not None):
        raise ValueError("Inspection compilation needs a filtered API and an omitted declarations guard")
    guard = {}
    guard_inputs = ()
    if inspection is not None:
        api = inspection.includes
        guard = {"inspection_removed": str(inspection.removed)}
        guard_inputs = (inspection.removed, Path(mod_ninja_inspection.__file__))
    _, profile, roots, jobs = compile_jobs(
        items, shared=shared, mode=mode, build_mode=build_mode, menu_item_count=menu_item_count,
        generated=generated, api=api, registration=registration,
        library_includes=library_includes, profile=profile)
    # Name the checkout relatively in debug information, so an object and the
    # linked image are the same bytes whichever path the checkout has.
    debug_path = f"-fdebug-prefix-map={mod.ROOT}=."
    # A native compile also reports each function's frame for the stack
    # budget check; the report does not change the object.
    stack_usage = not registration.capture_diagnostics and inspection is None
    flags = (debug_path, STACK_USAGE) if stack_usage else (debug_path,)
    jobs = [replace(job, argv=(job.argv[0], *flags, *job.argv[1:])) for job in jobs]
    compiler = Path(profile.compiler)
    compiler_inputs = tuple(dict.fromkeys((compiler, toolchain_path(compiler.resolve()))))
    staged = {"include": str(roots.include), "app": str(roots.app),
              "modinc": str(roots.mod_include), "target-include": str(roots.target_header.parent)}
    if api is not None:
        staged["generated"] = str(api.directory)

    def physical_include(argument):
        """The checked header directory an `-I` flag names through a staged root.

        A library may spell an include as `modinc/../lib/name/private`. The
        compiler follows the staged link out of its root, so the flag names the
        checked directory, not a path below the compile view; declaring that
        directory keeps the headers an input of the edge."""
        for flag in ("-I", "-iquote"):
            if argument.startswith(flag) and len(argument) > len(flag):
                value = argument[len(flag):]
                name, separator, rest = value.partition("/")
                if separator and name in staged:
                    return Path(os.path.normpath(Path(staged[name]) / rest))
        return None

    jobs = [replace(job, input_directories=tuple(dict.fromkeys(
        (*job.input_directories, *(path for path in map(physical_include, job.argv) if path is not None)))))
        for job in jobs]

    objects = []
    for job in jobs:
        item = job.item
        source_root = item.directory
        if bundle := generated.get(item.name):
            overlay_key = (item.directory, bundle.directory)
            if overlay_key not in registration.overlays:
                registration.overlays[overlay_key] = generated_source_overlay(shared, item, bundle)
            source_root = registration.overlays[overlay_key]
        shape_required = (not registration.capture_diagnostics and build_mode == "release"
                          and job.source.suffix == ".c")
        if registration.depfile_tool is None:
            registration.depfile_tool = register_tool(run, mod.ROOT, HostTool(
                "arm32-depfile", HELPERS / "mod_ninja_depfile.c", ("-std=c99", "-O2")))
        helpers = {"depfile": str(registration.depfile_tool)}
        if shape_required:
            if registration.shape_tools is None:
                try:
                    openssl = host_tool.identify("openssl")
                except (FileNotFoundError, OSError):
                    raise mod.ModError("OpenSSL is required for ARM32 linker input checks")
                normalizer = register_tool(run, mod.ROOT, HostTool(
                    "arm32-shape", HELPERS / "mod_ninja_shape.c", ("-std=c11", "-O2", "-Wall", "-Wextra", "-Werror")))
                registration.shape_tools = (normalizer, openssl.alias(run.build_root))
                registration.shape_identity = openssl.identity
            helpers["shape"] = [str(registration.shape_tools[0]), registration.shape_identity]
        context = {}
        if registration.capture_diagnostics:
            environment = {**mod_ninja_replay.compiler_environment()}
            context = dict(capture_diagnostics=True, environment=environment)
        key = identity(dict(owner=item.name, root=str(source_root),
                            source=str(job.source), argv=job.argv, helpers=helpers, **guard, **context))
        directory = shared / "compile" / key
        job = replace(job, argv=compile_arguments(job.argv, directory))
        compiler_argv = job.argv
        if context:
            compiler_argv = ('env', *(arg for name in mod_ninja_replay._COMPILER_ENV for arg in ('-u', name)),
                             *(name + '=' + value for name, value in environment.items()), *compiler_argv)
        if commands is not None:
            commands.append(CompileCommand(job.source.resolve(), directory, job.argv))
        obj = directory / job.object_path
        facts = obj.with_suffix(".facts.json")
        shape = obj.with_suffix(".shape") if shape_required else None
        registration.configuration_inputs.add(shape or obj)
        captured = (dict(status=str(obj.with_suffix('.status')), diagnostics=str(obj.with_suffix('.stderr')),
                         **({'inspection_removed': str(inspection.removed)} if inspection else {}))
                    if registration.capture_diagnostics else {})
        source_inputs = obj.with_suffix(".source-inputs") if inspection is None else None
        report = ninja_action.stack_report(obj) if stack_usage else None
        objects.append(dict(owner=item.name, object=str(obj), facts=str(facts),
                            **({"source_inputs": str(source_inputs)} if source_inputs else {}),
                            **({"stack_usage": str(report)} if report else {}),
                            source=str(job.aliases[0][1]),
                            aliases=[(owner, str(relative)) for owner, relative in job.aliases],
                            **({"shape": str(shape)} if shape is not None else {}), **captured))
        if key in registration.objects:
            continue
        if not job.canonical.is_relative_to(Path("src") / item.name):
            symlink(job.source.resolve(), directory / job.canonical)
        target_headers = (roots.target_header,) if item.headers.stock else ()
        dependencies = dict(source=job.source,
                            implicit=[*target_headers, *compiler_inputs,
                                      registration.include_inventory(run, shared, job.input_directories), *guard_inputs],
                            order=job.generated_headers)
        if registration.capture_diagnostics:
            # A preprocessor failure may leave no GCC depfile. These declared
            # header inputs keep that failed receipt sensitive to a repair.
            # Generated API and asset headers already have declared producers.
            # Scanning those directories before their first build would give
            # replay a different input inventory after they are populated.
            roots_with_headers = tuple(dict.fromkeys((*job.input_directories, roots.include, roots.app,
                roots.mod_include)))
            dependencies['implicit'].append(registration.include_inventory(run, shared, roots_with_headers))
            headers = (path for root in roots_with_headers for path in registration.inventories[root]
                       if path.suffix in ('.h', '.inc', '.def'))
            dependencies['implicit'].extend(dict.fromkeys(headers))
            dependencies['implicit'].extend(job.generated_headers)
        if inspection is not None and not registration.capture_diagnostics:
            data = obj.with_suffix(".command.json")
            write(data, dict(source=str(job.source), cwd=str(directory), root=str(source_root),
                             owner=item.name, staged=staged, argv=job.argv, **guard))
            graph = inspection_compile_graph(obj, facts, data, registration.depfile_tool, **dependencies)
        else:
            stage_source_view(directory, staged, item.name, source_root)
            # The compiler reads its source and generated headers through the
            # staged view, so the view's symlinks must exist first. They are
            # order-only: Ninja would follow a link to its directory and
            # rebuild on any entry added there, while the depfile already
            # names every file read through it. A library item and its
            # directory can be named differently, so the source root is read
            # from the canonical path the compiler uses.
            canonical = Path(job.canonical)
            source_roots = (canonical.parts[1],) if len(canonical.parts) > 2 else ()
            views = (directory / "src" / item.name, *(directory / "src" / root for root in source_roots),
                     *(directory / name for name in staged))
            dependencies["order"] = [*dict.fromkeys((*dependencies["order"],
                                                    *(view for view in views if view.exists())))]
            obj.parent.mkdir(parents=True, exist_ok=True)
            graph = native_compile_graph(obj, facts, directory, compiler_argv, registration.depfile_tool,
                shape=shape, shape_tools=registration.shape_tools, source_inputs=source_inputs,
                cache=None if registration.capture_diagnostics else object_cache_directory(run),
                stack_usage=report,
                **({field: Path(captured[field]) for field in ('status', 'diagnostics')}
                   if registration.capture_diagnostics else {}), **dependencies)
        run.register(f"arm-object-{key}", graph)
        registration.objects.add(key)
    return objects


def record_objects(path, objects):
    write(path, objects)
    return list(dict.fromkeys(Path(item[key]) for item in objects for key in ("object", "facts")))


def planning_link_inputs(objects):
    return tuple(Path(obj.get("shape", obj["object"])) for obj in objects) or None


def prior_overflow(diagnostics):
    try:
        return placement_refusal(diagnostics) is not None
    except FileNotFoundError:
        return False


def native_link_objects(run, shared, objects, *, registration):
    if objects:
        return tuple(Path(obj["object"]) for obj in objects)
    # GNU ld requires an input even for a selected mod with no sources.
    obj = register_empty_object(run, Path(mod.build.CC), directory=shared / 'empty-link')
    registration.configuration_inputs.add(obj)
    return (obj,)


def placement_candidates(request, target):
    """Try the primary region's spill gaps before later regions, then all gaps.

    An audited firmware refuses any region outside its stock-RAM audit
    (decomp/tools/verified_ram.py); a candidate region is how a new range is
    qualified, so it is not checked."""
    for address, size, entry, spills in _placements(request, target):
        if request.candidate_region is None:
            try:
                verified_ram.check(target['firmware'], address, size, 'mod region')
                for spill in spills or ():
                    verified_ram.check(target['firmware'], spill['address'], spill['size'], 'spill region')
            except ValueError as error:
                raise mod.ModError(str(error)) from error
        yield address, size, entry, spills


def _placements(request, target):
    if request.candidate_region is not None:
        candidate = target['candidate_region']
        yield mod.number(candidate['address']), mod.number(candidate['size']), candidate, None
        return
    if request.region is not None:
        address, size = request.region
        entry = None
        if target.get('symbol_map'):
            entry = next((item for start, capacity, item in mod.target_regions(target)
                          if (start, capacity) == (address, size)), None)
        yield address, size, entry, None
        # An explicit region still admits the target's spill regions, as the
        # declared first region does below: BSS that does not fit may move there.
        if request.mode == "image":
            spills = mod.target_spill_regions(target)
            for spill in spills:
                yield address, size, entry, (spill,)
            if len(spills) > 1:
                yield address, size, entry, tuple(spills)
        return
    candidates = mod.target_regions(target)
    if request.region_candidates is not None:
        entries = {(address, size): entry for address, size, entry in candidates}
        candidates = [(address, size, entries[address, size]) for address, size in request.region_candidates]
    for index, (address, size, entry) in enumerate(candidates):
        yield address, size, entry, None
        if index == 0 and request.mode == "image":
            spills = mod.target_spill_regions(target)
            for spill in spills:
                yield address, size, entry, (spill,)
            if len(spills) > 1:
                yield address, size, entry, tuple(spills)


@dataclass(frozen=True)
class LinkedPlacement:
    outcome: dict
    plan: Path
    elf: Path
    link_map: Path
    script: Path
    discovery: Path
    estimate: Path


def link_placement(run, placement, configuration, *, objects, planning_inputs, facts, sources, stock_inputs,
                   policy, archive, spills, runtime, runtime_resources, resource_proofs, jobs,
                   extension_imports=None):
    """Register placement planning, native links and checks for one candidate."""
    configured, checked, region, active, object_plan, menu = configuration
    token = identity(str(placement))
    plan = placement / "link-plan.json"
    fit_script = placement / "fit.ld"
    discovery_script = placement / "discovery.ld"
    sizing_script = placement / "sizing.ld"
    sizing_outputs = (sizing_script,) if spills else ()
    symbols = placement / "stock-symbols.rsp"
    graph = action_graph()
    edge(graph, "plan-link", plan, *configuration, fit_script, discovery_script, symbols, *sizing_outputs,
         inputs=[*configuration, *facts, *sources, *stock_inputs], implicit=policy,
         extra_outputs=[fit_script, discovery_script, symbols, *sizing_outputs])
    run.register(f"arm-link-plan-{token}", graph)

    def native_link(directory, script, *, overflow=False, planning=False):
        elf = directory / "raw.elf"
        link_map = directory / "mods.map"
        diagnostics = directory / "ld.txt"
        # Extension imports stay in the resident image: ld reads them as --undefined.
        retained = () if extension_imports is None else (extension_imports,)
        link_edge = LinkEdge(Path(mod.build.LD), script, objects, archive=archive,
                        inputs=(checked, archive, *retained), symbols_file=symbols,
                        flags=(*LinkEdge.flags, *(f"@{path}" for path in retained)),
                        planning_inputs=planning_inputs, planning=planning,
                        spelling=ScriptSpelling(placement, 2))
        register_link(run, link_edge, elf=elf, map_file=link_map, diagnostics=diagnostics,
                      allow_overflow=overflow)
        return elf, link_map, diagnostics

    variants = [("fit", fit_script, region)]
    if spills:
        provisional, sizing_map, _ = native_link(placement / "sizing", sizing_script, planning=True)
        estimate = placement / "estimate.json"
        estimate_script = placement / "estimate.ld"
        graph = action_graph()
        edge(graph, "size-spill", estimate, plan, region, object_plan, menu, provisional, sizing_map,
             estimate_script,
             inputs=[plan, region, object_plan, menu, provisional, sizing_map, *facts], implicit=policy,
             extra_outputs=[estimate_script])
        run.register(f"arm-link-estimate-{token}", graph)
        variants.insert(0, ("fit-estimate", estimate_script, estimate))

    for label, script, estimate in variants:
        candidate = placement / label
        rejected = prior_overflow(candidate / "ld.txt")
        raw, link_map, diagnostics = native_link(candidate, script, overflow=True, planning=rejected)
        if runtime:
            linked = candidate / "linked.json"
            elf = candidate / "mods.elf"
            graph = action_graph()
            edge(graph, "check-runtime-link", linked, configured, checked, region, active, object_plan, plan,
                 raw, diagnostics, elf, *runtime_resources,
                 inputs=[configured, checked, region, active, object_plan, plan, raw, diagnostics,
                         *facts, *stock_inputs, *resource_proofs], implicit=policy, extra_outputs=[elf])
            run.register(f"arm-link-check-{token}-{label}", graph)
            run.build(linked, jobs=jobs)
            result = read(linked)
        else:
            linked, elf = plan, raw
            run.build(raw, jobs=jobs)
            refusal = placement_refusal(diagnostics)
            result = {"overflow": refusal} if refusal is not None else {}
        if "overflow" not in result and rejected:
            # This candidate now fits. The saved producer of the published
            # ELF must depend on the actual objects from now on.
            native_link(candidate, script, overflow=True)
        if label == "fit-estimate" and mod.OVERFLOW in result.get("overflow", ""):
            # Alignment and GC can make the estimated spill too small.
            continue
        return LinkedPlacement(result, linked, elf, link_map, script, discovery_script, estimate)
    raise AssertionError("missing placement variant")


def build(request: Request, *, root: Path | None = None, jobs: int | None = None, replay: bool = False) -> Path:
    """Run Ninja and return the immutable generation of a qualified request."""
    ninja_audit.record_request(request)
    if replay and arm32_target_policy(request.target) is None:
        raise mod.ModError("Saved Ninja replay is available for the ARM32 graph")
    device_selected = (request.target == XE3_TARGET
                       or request.device_selector is not None or request.stock_card is not None)
    if device_selected:
        from decomp.tools import mod_sd_card_a7
        from tools.sd_boot.xpp_mods import check_stock_selection

        try:
            check_stock_selection(request.target, request.device_selector, request.stock_card)
        except ValueError as error:
            raise mod.ModError(str(error)) from error
        if request.mode != "image":
            raise mod.ModError("Device-selected XPP stock cards require an image build")
        target_path = mod_sd_card_a7.target_path(request.target, request.device_selector)
    else:
        target_path = mod.MODS / "targets" / f"{request.target}.json"
    target_policy = read(target_path) if target_path.is_file() else {}
    if device_selected and target_policy.get("backend") != "xpp":
        raise mod.ModError("Device-selected stock cards require a checked XPP target policy")
    if request.xpp_defines and target_policy.get("backend") not in ("xpp", "xp4"):
        raise mod.ModError("XPP compiler defines require an XPP or XP4 card target")
    if request.default_flags is not None and arm32_target_policy(request.target) is None:
        raise mod.ModError('Custom default compiler flags require a checked Cortex-R4 target')
    if request.candidate_region is not None and arm32_target_policy(request.target) is None:
        raise mod.ModError('Candidate regions require a checked Cortex-R4 target')
    if request.region_candidates is not None and arm32_target_policy(request.target) is None:
        raise mod.ModError('Region candidates require a matching ARM32 image/runtime target')
    if request.options and target_policy.get('backend') not in (None, 'xpp', 'xp4'):
        raise mod.ModError('Selection options need an ARM32 image/runtime or SD card backend')
    if target_policy.get('backend') == 'arm32-emulator':
        from decomp.tools import mod_ninja_arm32_emulator

        if (request.mode != 'emulator' or request.bare_image or request.region is not None
                or request.nonce is not None or request.replace_stock_region_sha256 is not None):
            raise mod.ModError('ARM32 emulator requests refuse image/runtime/placement options')
        return mod_ninja_arm32_emulator.build(mod_ninja_arm32_emulator.Request(
            request.specs, target=request.target, build_mode=request.build_mode), root=root, jobs=jobs)
    if target_policy.get("backend") in ("xpp", "xp4"):
        from decomp.tools import mod_ninja_xpp

        defines = mod_ninja_xpp.define_flags(request.xpp_defines)
        if defines and request.mode != "image":
            raise mod.ModError("XPP compiler defines are supported for release card images only")

        if (request.replace_stock_region_sha256 is not None
                or request.mode not in ("image", "runtime") or request.build_mode != "release"):
            raise mod.ModError("SD card Ninja builds release image and runtime modes")
        return mod_ninja_xpp.build(
            mod_ninja_xpp.Request(request.specs, request.region, mode=request.mode, nonce=request.nonce,
                                  target=request.target, defines=request.xpp_defines,
                                  options=request.options, bare_image=request.bare_image,
                                  require_all=request.require_all, thumb=request.xpp_thumb,
                                  arm_size_policy=request.xpp_arm_size_policy,
                                  device_selector=request.device_selector, stock_card=request.stock_card,
                                  hook_profile=request.xpp_hook_profile),
            root=root, jobs=jobs,
        )
    if target_policy.get("backend") == "exrpro":
        from decomp.tools import mod_ninja_exrpro

        if request.mode != "image" or request.build_mode != "release":
            raise mod.ModError("The exrpro backend builds release image mode")
        return mod_ninja_exrpro.build_generation(request, root=root, jobs=jobs)
    if target_policy.get("arch") == "aarch64":
        from decomp.tools import mod_ninja_aarch64

        if request.bare_image:
            raise mod.ModError("AArch64 Ninja does not use the ARM32 bare image profile")
        return mod_ninja_aarch64.build(
            mod_ninja_aarch64.Request(request.specs, request.target, request.mode, request.build_mode,
                                      nonce=request.nonce, region=request.region,
                                      replace_stock_region_sha256=request.replace_stock_region_sha256,
                                      select_available=request.mode in ("image", "runtime") and not request.require_all,
                                      options=request.options),
            root=root, jobs=jobs,
        )
    if request.replace_stock_region_sha256 is not None:
        raise mod.ModError("Stock-region replacement requires an AArch64 target")
    return _build_arm32(request, root=root, jobs=jobs, replay=replay)


@dataclass(frozen=True)
class ActionCatalogRequest:
    specs: tuple[str, ...]
    target: str = TARGET
    options: tuple[tuple[str, tuple[tuple[str, int], ...]], ...] = ()


@dataclass(frozen=True)
class AssetBundleRequest:
    specs: tuple[str, ...]
    target: str = TARGET
    options: tuple[tuple[str, tuple[tuple[str, int], ...]], ...] = ()


def request_action_catalog(request: ActionCatalogRequest | None = None, *, root=None, jobs=None) -> Path:
    """Build declaration assets only, before settings codecs and C compilation."""
    if request is None:
        from tools.build_fujimod import read_selection, request_options
        selection = read_selection(TARGET)
        request = ActionCatalogRequest(tuple(selection["mods"]), options=request_options(selection))
    return request_asset_bundle("lib-actions", AssetBundleRequest(
        request.specs, target=request.target, options=request.options), root=root, jobs=jobs,
        member="fm_assignment_catalog.generated.json")


def request_asset_bundle(owner: str, request: AssetBundleRequest | None = None, *, root=None,
                         jobs=None, member: str | None = None) -> Path:
    """Build one selected asset bundle and return its materialized directory, without C compilation."""
    if not isinstance(owner, str) or not owner.startswith(mod.LIB_PREFIX):
        raise ValueError("Asset bundle owner must be a library name")
    if member is not None and (not isinstance(member, str) or Path(member).name != member):
        raise ValueError("Asset bundle member must be one output basename")
    if request is None:
        from tools.build_fujimod import read_selection, request_options
        selection = read_selection(TARGET)
        request = AssetBundleRequest(tuple(selection["mods"]), options=request_options(selection))
    return _build_arm32(Request(request.specs, target=request.target, options=request.options,
                               in_place=False, require_all=False), root=root, jobs=jobs,
                        asset_bundle_only=owner, asset_member=member)


def request_component_asset_bundle(component: str, request: AssetBundleRequest, *, root=None,
                                   jobs=None) -> Path:
    """Build one selected mod's generated assets and return its materialized directory."""
    if not isinstance(component, str) or not component or component.startswith(mod.LIB_PREFIX):
        raise ValueError("Asset bundle component must be a mod name")
    return _build_arm32(Request(request.specs, target=request.target, options=request.options,
                               in_place=False, require_all=False), root=root, jobs=jobs,
                        asset_bundle_only=component)


def request_settings_codecs(request: AssetBundleRequest | None = None, *, root=None, jobs=None) -> Path:
    """Build and return the canonical settings vocabulary/codecs bundle, without compiling C."""
    return request_asset_bundle("lib-settings", request, root=root, jobs=jobs)


def compile_commands(request: Request, *, sources, root=None, jobs=None) -> tuple[CompileCommand, ...]:
    """Prepare generated inputs and the exact commands for selected ARM32 sources.

    This stops before object compilation, availability probe links, and images.
    A menu library's final item count is determined by the link; its commands
    cannot be provided by this path without guessing that compiler define.
    """
    sources = frozenset(Path(source).resolve() for source in sources)
    if not sources:
        return ()
    if request.mode != "image" or request.build_mode not in ("debug", "release"):
        raise ValueError("ARM32 compile commands require an image-mode debug or release source selection")
    return _build_arm32(request, root=root, jobs=jobs, command_sources=sources)


def prepare_compile_commands(run, shared, items, *, sources, bundles, target, checked,
                             api, registration, build_mode, jobs=None,
                             target_file=None, symbol_root=None, target_proof=()):
    """Use the ordinary asset/header and compile producers without building objects."""
    materialized, members, generated = asset_compile_inputs(run, bundles)
    if target_file is not None:
        library, catalog = selected_catalog(
            run, run.directory / "catalog", items, members, target_file=target_file,
            symbol_root=symbol_root, target_proof=target_proof)
        if catalog is not None:
            catalog_compile_inputs(generated, library, catalog)
            materialized.append(catalog.report)
    mod_ninja_target_headers.register_headers(
        run, shared / "library-target-headers", items, target, checked,
        generated, members, registration.configuration_inputs)
    _, _, roots, planned = compile_jobs(
        items, shared=shared, mode="image", build_mode=build_mode,
        generated=generated, api=api, registration=registration, menu_item_count=1)
    requested = [job for job in planned if job.source.resolve() in sources]
    missing = sources - {job.source.resolve() for job in requested}
    if missing:
        raise mod.ModError("No ARM32 compile command builds: " + ", ".join(map(str, sorted(missing))))
    if any(job.item.name == "lib-menu" or job.item.name.startswith("lib-menu/") for job in requested):
        raise mod.ModError("Menu compile commands require the linked menu item count")
    commands = []
    compile_items(run, shared, items, mode="image", build_mode=build_mode,
                  generated=generated, api=api, registration=registration,
                  menu_item_count=1, commands=commands)
    inputs = tuple(dict.fromkeys((
        *materialized,
        *(header for job in requested for header in job.generated_headers),
        *((roots.target_header,) if any(job.item.headers.stock for job in requested) else ()),
    )))
    run.build(*inputs, jobs=jobs)
    return tuple(command for command in commands if command.source in sources)


def arm32_workspace(target, *, root=None, driver=mod, default_flags=None, qualification=None):
    profile = dict(graph_inputs=2, target=target, cc=driver.build.CC, ld=driver.build.LD,
                   flags=driver.matching_flags(), defaults=driver.mod_default_flags())
    if default_flags is not None:
        profile['defaults'] = tuple(default_flags)
    if qualification is not None:
        profile['qualification'] = qualification
    if compiler_environment := mod_ninja_replay.compiler_environment():
        profile["environment"] = compiler_environment
    # A graph configured from published facts never serves a build without them.
    if (facts := stock_symbols.facts()) is not None:
        profile["stock_facts"] = str(facts)
    scratch = (Path(root) if root is not None else driver.build.build_root()).resolve()
    checkout = Path(driver.ROOT).resolve()
    # A root inside the checkout is written relative to it; the state directory
    # then names the one live view without hashing a machine path.
    view = checkout if scratch.is_relative_to(checkout) else None
    return NinjaWorkspace(scratch / "ninja" / identity("." if view else str(checkout), root=view)
                          / "arm" / identity(profile, root=view),
                          build_root=scratch, working=checkout)


@dataclass(frozen=True)
class AvailabilityResult:
    path: Path
    state: dict
    menu_plan: Path | None
    projected: list[dict]
    libraries: list[dict]
    objects: list[dict]
    bundles: dict
    generated: dict
    inspection: mod_ninja_inspection.InspectionInputs | None
    catalog_inputs: tuple[Path, ...]
    asset_plan: Path
    asset_reports: list[Path]
    runner: dict
    extensions: mod_ninja_extension.Extensions


def resource_proof_inputs(bundles):
    """The lib-resources generated directory and the bitmap proofs its verifiers read."""
    resources = bundles.get(mod.LIB_PREFIX + "resources")
    if resources is None:
        return None, ()
    return resources.directory, tuple(
        path for path in resources.members if path.name.startswith("bitmap_") and path.suffix == ".json")


def select_available(run, work, configured, checked, header, *, projection, target, library_target,
                     target_file, symbols, firmware_inputs, declarations, policy, api, registration, build_mode,
                     mode, compile_mode, word_relocations, menu_item_count, runtime_archive,
                     symbol_root, environment_plans, menu_policy=None, jobs=None):
    """Qualify the selected closure with the native GC and stock-proof graph."""
    directory = run.directory
    shared = directory / 'shared'
    configuration_inputs = registration.configuration_inputs
    name = work.name
    items = projection.items
    port = bool(target.get('symbol_map'))
    graph = action_graph()
    state = work / "declared.json"
    edge(graph, "declare", state, configured, checked,
         inputs=[configured, checked, *declarations], implicit=policy)
    run.register(f"arm-{name}-declared", graph)
    run.build(state, jobs=jobs)
    state = inspect_incomplete_libraries(
        run, work, state, checked, items=items, target=target, library_target=library_target,
        target_file=target_file,
        target_proof=(*firmware_inputs, *symbols), symbol_root=symbol_root, build_mode=build_mode,
        shared=shared, api=api, header=header, registration=registration,
        environment_plans=environment_plans, jobs=jobs)

    selection = None
    compile_inputs = dict(shared=shared, mode=compile_mode, build_mode=build_mode, api=api,
                          registration=registration, menu_item_count=menu_item_count)
    for index in range(len(items) + 1):
        attempt = work / f"availability-{index}"
        availability = read(state)
        projected = projection.active(availability["active"])
        active_libraries = mod.resolve_libs(projected, target=library_target)
        if word_relocations:
            for item in [*active_libraries, *projected]:
                item["flags"] += " -mword-relocations"
        internal = [mod.runtime_mod(1)] if mode == "runtime" and projected else []
        compile_selection = projection.configure([*internal, *active_libraries, *projected])
        # Selection-aware assets see the manifest's linked mods: the requested
        # mods that remain available, plus the libraries they use.
        asset_selection = [library["name"] for library in active_libraries]
        asset_selection += [item["name"] for item in projected
                            if item["name"] in projection.requested_names]
        active_names = set(availability["active"])
        mod_selection = [dict(name=name, available=int(name in active_names))
                         for name in sorted(projection.requested_names)
                         if name not in {"fujimod", "x70mod-init", "x70mod-runtime"}
                         and not name.startswith(mod.LIB_PREFIX)]
        bundles = prepare_assets(run, directory / "generated", compile_selection, target,
                                 selection=asset_selection, mod_selection=mod_selection, jobs=jobs,
                                 compile_inputs=compile_inputs, return_refusals=True)
        # A generated-input producer may be needed without linking its runtime
        # library. Its report remains a build dependency, but only linked
        # components receive asset metadata in the availability/verified plan.
        linked_owners = {item["name"] for item in compile_selection}
        reports = {owner: str(bundle.report) for owner, bundle in bundles.items()
                   if owner in linked_owners}
        asset_reports = [bundle.report for bundle in bundles.values()]
        track_asset_bundles(bundles, configuration_inputs, environment_plans)
        refusals = {owner: str(bundle.report) for owner, bundle in bundles.items()
                    if bundle.refusal is not None}
        catalog_inputs = ()
        if not refusals:
            materialized, members, generated = asset_compile_inputs(run, bundles)
            catalog_library, catalog = selected_catalog(
                run, directory / "catalog", compile_selection, members,
                target_file=target_file, symbol_root=symbol_root, allow_refusal=port,
                target_proof=(*firmware_inputs, *symbols) if port else ())
            if catalog is not None:
                if port:
                    run.build(catalog.status, jobs=jobs)
                    configuration_inputs.add(catalog.status)
                    if catalog.refusal is not None:
                        refusals[catalog_library] = str(catalog.status)
                    else:
                        mod_ninja_catalog.register_catalog_members(run, catalog)
                if not refusals:
                    catalog_compile_inputs(generated, catalog_library, catalog)
                    catalog_inputs = (catalog.report,)
        if refusals:
            refusal_plan = attempt / "refused-assets.json"
            write(refusal_plan, refusals)
            pruned = attempt / "asset-selection.json"
            graph = action_graph()
            edge(graph, "reject-assets", pruned, configured, checked, state, refusal_plan,
                 inputs=[configured, checked, state, refusal_plan, *map(Path, refusals.values()), *declarations],
                 implicit=policy)
            run.register(f"arm-{name}-asset-selection-{index}", graph)
            run.build(pruned, jobs=jobs)
            state = pruned
            continue
        asset_plan = attempt / "assets.json"
        write(asset_plan, reports)
        mod_ninja_target_headers.register_headers(
            run, shared / "library-target-headers", compile_selection, library_target, checked,
            generated, members, configuration_inputs)
        inspection = None
        if build_mode == "inspection":
            asset_members = (path for paths in members.values() for path in paths)
            sources = inspection_sources(compile_selection, asset_members, header)
            inspection = mod_ninja_inspection.register_inspection(
                run, directory / "inspection", api, sources)
        objects = compile_items(run, shared, compile_selection, mode=compile_mode, build_mode=build_mode,
                                generated=generated, api=api, inspection=inspection,
                                menu_item_count=menu_item_count, registration=registration)
        object_plan = attempt / "objects.json"
        record_objects(object_plan, objects)
        object_facts = [Path(obj["facts"]) for obj in objects]
        # A mod's extension objects also need stock symbols: decide refuses the
        # mod when they are missing, and placement links these same objects.
        extensions = mod_ninja_extension.prepare(
            run, shared, attempt, projected, active_libraries, target=target,
            compile_items=lambda extension_items: compile_extension_items(
                run, attempt, extension_items, target=target, generated=generated, jobs=jobs,
                configuration_inputs=configuration_inputs, environment_plans=environment_plans,
                compile_inputs=compile_inputs,
                compile=lambda items, generated: compile_items(
                    run, shared, items, mode=compile_mode, build_mode=build_mode, generated=generated, api=api,
                    inspection=inspection, menu_item_count=menu_item_count, registration=registration)))
        extension_plan = attempt / "extensions.json"
        extension_inputs = record_objects(extension_plan, extensions.owned)
        runner_plan = attempt / "runner.json"
        graph = action_graph()
        edge(graph, "runner", runner_plan, checked, object_plan,
             inputs=[checked, object_plan, *object_facts])
        run.register(f"arm-{name}-runner-{index}", graph)
        # Generated sources and headers already have producing edges.
        # Also request every bundle for readers of metadata and assets
        # that the compiler doesn't open.
        run.build(runner_plan, *materialized, jobs=jobs)
        runner = read(runner_plan)
        early, late = runner["early"], runner["late"]
        framework = []
        if projected and (early or late or mode == "runtime"):
            framework = compile_items(run, shared,
                                      [mod.init_mod(mode, early or mode == "runtime", late)], mode=compile_mode,
                                      build_mode=build_mode, inspection=inspection, registration=registration)
        framework_plan = attempt / "framework.json"
        record_objects(framework_plan, framework)
        phase_framework = []
        if projected:
            for phase, needed in ((6, early or mode == "runtime"), (7, late)):
                if needed:
                    phase_framework.extend(dict(obj, phase=phase) for obj in compile_items(
                        run, shared, [mod.init_mod(mode, phase == 6, phase == 7)], mode=compile_mode,
                        build_mode=build_mode, inspection=inspection, registration=registration))
        phase_plan = attempt / "framework-phases.json"
        record_objects(phase_plan, phase_framework)
        phase_facts = [Path(obj["facts"]) for obj in phase_framework]
        discarded = attempt / "discarded.json"
        probe = attempt / "diagnostic.elf"
        selection = attempt / "selection.json"
        graph = action_graph()
        if projected:
            diagnostic = [*objects, *framework]
            script = attempt / "diagnostic.ld"
            assignments = attempt / "diagnostic-symbols.rsp"
            diagnostics = attempt / "diagnostic-ld.txt"
            edge(graph, "plan-probe", script, assignments, configured, checked, object_plan, framework_plan,
                 inputs=[configured, checked, object_plan, framework_plan,
                         *(Path(obj["facts"]) for obj in diagnostic)],
                 implicit=[*policy, HELPERS / "mod_ninja_link.py", HELPERS / "mod_qfn_resources.py"],
                 extra_outputs=[assignments])
            link_edge = LinkEdge(
                Path(mod.build.LD), script,
                native_link_objects(run, shared, diagnostic, registration=registration),
                archive=runtime_archive, inputs=(checked, runtime_archive), symbols_file=assignments,
                planning_inputs=planning_link_inputs(diagnostic), planning=True,
                spelling=ScriptSpelling(attempt, 1),
            )
            register_link(run, link_edge, elf=probe, map_file=attempt / "diagnostic.map",
                          diagnostics=diagnostics, trace_gc=True)
            edge(graph, "read-probe-gc", discarded, diagnostics, inputs=[diagnostics])
            probe_inputs = [probe, discarded]
        else:
            probe_inputs = []
        resource_directory, resource_proofs = resource_proof_inputs(bundles)
        edge(graph, "decide", selection, configured, checked, state, object_plan, phase_plan,
             discarded, probe, framework_plan, asset_plan, extension_plan, resource_directory or "",
             inputs=[configured, checked, state, object_plan, phase_plan, framework_plan, asset_plan,
                     extension_plan, *extension_inputs,
                     *object_facts, *phase_facts, *probe_inputs, *asset_reports, *resource_proofs,
                     *firmware_inputs, *symbols, *declarations],
             implicit=policy)
        menu_plan = None
        results = [selection]
        if menu_policy is not None:
            menu_plan = attempt / "menu-layout.json"
            menu_arguments = (probe, object_plan) if projected else ()
            edge(graph, "plan-menu", menu_plan, state, selection, *menu_arguments,
                 inputs=[state, selection, *menu_arguments, *object_facts], implicit=menu_policy)
            results.append(menu_plan)
        run.register(f"arm-{name}-availability-{index}", graph)
        try:
            planned = run.build(*results, jobs=jobs, capture_output=True)
        except subprocess.CalledProcessError as error:
            output = "\n".join((error.stdout or "", error.stderr or ""))
            marker = "ARM32 Ninja plan-menu: "
            diagnostic = next((line.split(marker, 1)[1].strip()
                               for line in output.splitlines() if marker in line), None)
            if diagnostic is None:
                print(output, file=sys.stderr)
                raise
            raise mod.ModError(diagnostic) from error
        if planned.stdout:
            print(planned.stdout, end="")
        if planned.stderr:
            print(planned.stderr, end="", file=sys.stderr)
        configuration_inputs.update(catalog_inputs)
        selected = read(selection)
        if selected["active"] == availability["active"]:
            break
        state = selection
    else:
        raise mod.ModError("ARM32 Ninja availability failed to converge")

    return AvailabilityResult(selection, selected, menu_plan, projected, active_libraries, objects,
                              bundles, generated, inspection, catalog_inputs, asset_plan, asset_reports, runner,
                              extensions)


def _build_arm32(request: Request, *, root: Path | None = None, jobs: int | None = None,
                 replay: bool = False, asset_bundle_only: str | None = None,
                 asset_member: str | None = None,
                 command_sources: frozenset[Path] | None = None) -> Path | tuple[CompileCommand, ...]:
    from decomp.tools.build_graph import global_api
    from tools.build_guard import image_requested_by_test

    if asset_bundle_only is None and command_sources is None:
        image_requested_by_test()

    target = check_supported(request)
    base_target = target
    if mod.build.TARGET.firmware_id != TARGET:
        raise mod.ModError(f'ARM32 Ninja needs the {TARGET} matching toolchain')
    projection = project_request(request, target)
    qualification = None
    if request.candidate_region is not None:
        specs = [str(item['directory']) for item in projection.requested]
        target, _ = mod.candidate_policy(specs, request.target, request.candidate_region, target)
        qualification = dict(kind='candidate', specs=specs, candidate_region=request.candidate_region)
    library_target = {**target, **boot_patch_target_fields(target), **flash_target_fields(target)}
    mod.build.require_toolchain()
    target_file = TARGET_FILE.with_name(f'{request.target}.json')
    port = bool(target.get('symbol_map'))
    items = projection.items
    specs = [str(item["directory"]) for item in projection.requested]
    workspace = arm32_workspace(request.target, root=root, default_flags=request.default_flags,
                                 qualification=qualification)
    directory = workspace.directory
    key_root = workspace.context_root
    shared = directory / "shared"
    build_mode = request.build_mode
    settings = dict(specs=specs, mode=request.mode, bare_image=request.bare_image,
                    region=request.region, in_place=request.in_place and not port, nonce=request.nonce)
    if request.region_candidates is not None:
        settings['region_candidates'] = request.region_candidates
    if not request.target_required_mods:
        settings['target_required_mods'] = False
    if port:
        settings["target"] = request.target
    if build_mode != "release":
        settings["build_mode"] = build_mode
    if request.default_flags is not None:
        settings['default_flags'] = request.default_flags
    if request.candidate_region is not None:
        settings['candidate_region'] = request.candidate_region
    if projection.options:
        settings['options'] = projection.options
    if asset_bundle_only is not None:
        settings["asset_bundle_only"] = asset_bundle_only
        if asset_member is not None:
            settings["asset_member"] = asset_member
    name = identity(settings, root=key_root)
    work = directory / "requests" / name
    results = directory / "results" / name
    configured = work / "request.json"
    result = work / "result.json"
    entry_manifest = work / "replay.ninja"
    if command_sources is not None:
        settings["compile_commands"] = sorted(map(str, command_sources))
        name = identity(settings, root=key_root)
        work = directory / "requests" / name
        configured = work / "request.json"
    if asset_bundle_only is None and command_sources is None and (replay or entry_manifest.is_file()):
        with workspace.locked(batchable=True) as run:
            try:
                if request.require_all and request.candidate_region is None:
                    try:
                        manifest = read(read_result(result) / "manifest.json")
                    except FileNotFoundError as error:
                        raise mod_ninja_replay.NeedsConfiguration("No saved availability for this request") from error
                    unavailable = [item["name"] for item in manifest["availability"] if not item["available"]]
                    if unavailable:
                        raise mod_ninja_replay.NeedsConfiguration(
                            "Required mod unavailable: " + ", ".join(unavailable))
                mod_ninja_replay.build(run, entry_manifest, result, jobs=jobs, quiet=replay)
            except mod_ninja_replay.NeedsConfiguration:
                if replay:
                    raise
            else:
                return read_result(result)

    from tools.ctest.ninja import HostTool, register_tool

    context_mods = copy.deepcopy(items)
    layout_inputs = set()
    libraries = resolve_library_inventory(context_mods, library_target, layout_inputs=layout_inputs)
    ratchet = mod_package.ratchet_file(mod.MODS, mod_package_layout.RATCHET)
    if ratchet.is_file():
        layout_inputs.add(ratchet)
    configuration_inputs = set(layout_inputs)
    firmware_inputs = target_inputs(target_file, target)
    if qualification is not None:
        firmware_inputs = list(dict.fromkeys([*firmware_inputs, *target_inputs(target_file, base_target)]))
        firmware_inputs.extend(Path(spec) / 'mod.json' for spec in qualification['specs'])
        evidence = mod.ROOT / target['candidate_region']['evidence'].partition('#')[0]
        if evidence.is_file():
            firmware_inputs.append(evidence)
    symbol_root = mod.build.symbol_root(target["unit"])
    symbols = mod.build.symbol_files(target["unit"])
    runtime_archive = mod.ROOT / ".tools/arm-runtime/13.2.rel1/libgcc.a"
    sources = list(dict.fromkeys(p for item in [*items, *libraries]
                                 for p in source_inventory(item["directory"], DECLARATION_SUFFIXES | {".py"},
                                                           configuration_inputs=configuration_inputs)))
    inventory = work / "source-inventory.json"
    # A step reconstructs the package layout from the manifests, sources,
    # and headers. The directory watches used to reconfigure the graph would
    # also expose local build and test outputs when given to the step itself.
    package_inputs = list(dict.fromkeys((
        *(source for source in sources if source.suffix in DECLARATION_SUFFIXES),
        *sorted(path for path in layout_inputs if path.is_file()),
    )))
    declarations = [inventory, *package_inputs]
    # Every step decides which target policy applies before it reads anything
    # else, so the policy is an input of the step edges too. The other steps
    # also read this request's packages.
    policy = [*target_policy_inputs(target_file, target, port=port), *package_inputs]
    link_tools = [Path(mod.build.LD), runtime_archive, mod.ROOT / "toolchains/arm_runtime.py",
                  HELPERS / "mod_ninja_link.py"]
    configuration_inputs.update([configured, DRIVER, STEPS, COMPILE_STEP, Path(mod_ninja_replay.__file__),
                                 Path(mod_compile.__file__), Path(mod_ninja_assets.__file__),
                                 Path(mod_ninja_inspection.__file__), Path(mod_ninja_catalog.__file__),
                                 mod_package.ratchet_file(mod.MODS, mod_package.HEADERS),
                                 *mod_package.object_check_inputs(mod.MODS),
                                 *policy, mod.HOT_CODE, *link_tools, *firmware_inputs, *symbols, *declarations,
                                 *(source for source in sources if source.suffix == ".py")])
    include = global_api(target["unit"], ninja=workspace.ninja, jobs=jobs,
                         configuration_inputs=configuration_inputs)
    api = mod_compile.HeaderInputs(include, (include / "api.h", *sorted((include / "api").glob("*.h"))))
    with workspace.locked(batchable=True) as run:
        registration = CompileRegistration(configuration_inputs=configuration_inputs,
                                             default_flags=request.default_flags)
        environment_plans = {}
        # The step actions name the checkout that wrote the request; a step
        # that runs the same graph over another root rewrites these paths.
        write(configured, dict(settings, root=str(mod.ROOT)))
        write(inventory, list(map(str, sources)))
        qualification_file = None
        if qualification is not None:
            qualification_file = shared / 'qualification.json'
            write(qualification_file, qualification)
        if port:
            target_inventory = shared / "target-inputs.json"
            write(target_inventory, list(map(str, firmware_inputs)))
            firmware_inputs = [target_inventory, *firmware_inputs]
        checked, header = register_target(run, shared, request.target, inputs=firmware_inputs,
                                          symbols=symbols, tools=link_tools,
                                          configuration_inputs=configuration_inputs,
                                          qualification=qualification_file)

        if command_sources is not None:
            # Resolve the actual complete closure strictly. Lint must fail on
            # unavailable target libraries rather than report partial coverage.
            selected = projection.configure([*mod.resolve_libs(context_mods, target=library_target), *context_mods])
            run.build(checked, header, jobs=jobs)
            bundles = prepare_assets(run, directory / "generated", selected, target,
                selection=[item["name"] for item in selected
                           if item["name"].startswith(mod.LIB_PREFIX)
                           or item["name"] in projection.requested_names],
                mod_selection=[dict(name=name, available=1) for name in sorted(projection.requested_names)
                               if name not in {"fujimod", "x70mod-init", "x70mod-runtime"}],
                compile_inputs=dict(shared=shared, mode="image", build_mode=build_mode,
                                    api=api, registration=registration, menu_item_count=1), jobs=jobs)
            return prepare_compile_commands(
                run, shared, selected, sources=command_sources, bundles=bundles, target=library_target,
                checked=checked, api=api, registration=registration, build_mode=build_mode, jobs=jobs,
                target_file=target_file, symbol_root=symbol_root, target_proof=(*firmware_inputs, *symbols))

        if asset_bundle_only is not None:
            run.build(checked, header, jobs=jobs)
            # Declaration readers need the selected components and the
            # generated headers supplied by their compile context. Stop at
            # the requested bundle, without checking link-time availability.
            selected = projection.configure([*libraries, *context_mods])
            selection = [item["name"] for item in selected
                         if item["name"].startswith(mod.LIB_PREFIX)
                         or item["name"] in projection.requested_names]
            if asset_bundle_only not in {item["name"] for item in selected}:
                selected.append(mod.load_lib(asset_bundle_only.removeprefix(mod.LIB_PREFIX)))
            bundles = prepare_assets(run, directory / "generated", selected, target,
                selection=selection,
                compile_inputs=dict(shared=shared, mode="image", build_mode=build_mode,
                                    api=api, registration=registration, menu_item_count=1),
                jobs=jobs, stop_after={asset_bundle_only})
            bundle = bundles[asset_bundle_only]
            return bundle.directory / asset_member if asset_member is not None else bundle.directory

        menu_policy = [HELPERS / "mod_ninja_menu.py", *sorted(HELPERS.glob("mod_menu_*.py")),
                       HELPERS / "mod_qfn_resources.py", HELPERS / "modicons.py",
                       mod.ROOT / "tools/gvff.py"]
        mode = request.mode
        available = select_available(run, work, configured, checked, header, projection=projection,
            target=target, library_target=library_target, target_file=target_file,
            symbols=symbols, firmware_inputs=firmware_inputs,
            declarations=declarations, policy=policy, api=api, registration=registration,
            build_mode=build_mode, mode=mode, compile_mode=mode, word_relocations=mode == 'runtime',
            menu_item_count=1, runtime_archive=runtime_archive, symbol_root=symbol_root,
            environment_plans=environment_plans, menu_policy=menu_policy, jobs=jobs)
        selected, selection, menu_plan = available.state, available.path, available.menu_plan
        projected, active_libraries = available.projected, available.libraries
        bundles, generated, inspection = available.bundles, available.generated, available.inspection
        catalog_inputs, asset_plan, asset_reports = available.catalog_inputs, available.asset_plan, available.asset_reports
        runner = available.runner
        early, late = runner['early'], runner['late']

        projection.require_available(selected["disabled"])
        if request.require_all and selected["disabled"]:
            raise mod.ModError("Required mod unavailable: " + "; ".join(
                f"{uid}: {reason['message']}"
                for uid, reasons in selected["disabled"].items() for reason in reasons))
        menu = read(menu_plan)
        menu_count = len(menu["menu_text"]["items"]) if menu.get("menu_text", {}).get("item_size") else 1
        root_bundle = bundles.get(mod.LIB_PREFIX + "menu/roots")
        menu_roots = () if root_bundle is None else tuple(
            path for path in root_bundle.members if path.name == "menu_roots.json")
        resource_directory, resource_proofs = resource_proof_inputs(bundles)
        metadata = work / "metadata-inputs.json"
        write(metadata, dict(catalog=str(catalog_inputs[0]) if catalog_inputs else None,
                             menu_roots=str(menu_roots[0]) if menu_roots else None,
                             resources=str(resource_directory) if resource_directory else None,
                             generated=sorted({str(path.resolve()) for path in (
                                 header, *api.headers, *registration.generated_inputs)}),
                             archives=[str(runtime_archive)]))
        active_plan = work / "active-mods.json"
        write(active_plan, selected["active"])
        overflows = []
        runtime = mode == "runtime"
        runtime_resources = (resource_directory,) if runtime and resource_directory else ()
        lint_stamps = register_lint(run, shared, [*projected, *active_libraries], configuration_inputs)
        # The verifier hashes requested mod sources for the availability
        # report, and compiled library sources for their manifest entries.
        # Headers and generators already reach it through lint, object
        # depfiles, or asset reports; unselected library sources do not.
        provenance = [source for item in items for source in item["sources"]]
        provenance.extend(source for library in active_libraries for source in mod.mode_sources(library, build_mode))
        extensions = available.extensions
        for candidate, (address, size, entry, spills) in enumerate(placement_candidates(request, target)):
            base_placement = work / f"placement-{candidate}"
            final_items = [*active_libraries, *projected]
            nonce = request.nonce
            init_capacity = mod.FINIS_CAPACITY
            init_count = runner["fini_count"]
            while init_capacity < init_count:
                init_capacity *= 2
            if runtime and nonce is None:
                nonce = mod.default_nonce(specs, address)
            if early or late or runtime or spills:
                final_items.append(mod.init_mod(mode, early or runtime or bool(spills), late,
                                                capacity=init_capacity, clear_spill_bss=bool(spills)))
            words_capacity = mod.WORDS_CAPACITY
            while True:
                placement = base_placement
                variant = str(candidate)
                region_plan = dict(address=address, size=size, entry=entry, nonce=nonce,
                                   spill_regions=[dict(item) for item in spills] if spills else [],
                                   spill_policy=target.get("spill_policy"))
                attempt_items = final_items
                if runtime:
                    region_plan["words_capacity"] = words_capacity
                    attempt_items = [mod.runtime_mod(nonce, words_capacity=words_capacity), *final_items]
                    if words_capacity != mod.WORDS_CAPACITY:
                        placement = base_placement / f"words-{words_capacity}"
                        variant += f"-words-{words_capacity}"
                final = compile_items(run, shared, attempt_items, mode=mode, build_mode=build_mode,
                                      generated=generated, api=api, inspection=inspection,
                                      menu_item_count=menu_count, registration=registration)
                final_plan = placement / "objects.json"
                final_inputs = record_objects(final_plan, final)
                region = placement / "region.json"
                write(region, region_plan)
                link_objects = native_link_objects(run, shared, final, registration=registration)
                linked = link_placement(
                    run, placement, (configured, checked, region, active_plan, final_plan, menu_plan),
                    objects=link_objects, planning_inputs=planning_link_inputs(final),
                    facts=[Path(obj["facts"]) for obj in final],
                    sources=declarations, stock_inputs=firmware_inputs,
                    policy=[*policy, *link_tools], archive=runtime_archive, spills=spills, runtime=runtime,
                    runtime_resources=runtime_resources, resource_proofs=resource_proofs if runtime else (), jobs=jobs,
                    extension_imports=extensions.imports if extensions else None)
                required_capacity = linked.outcome.get("required_words_capacity")
                if required_capacity is None:
                    break
                if not runtime or required_capacity <= words_capacity:
                    raise mod.ModError("Invalid runtime words capacity retry")
                words_capacity = required_capacity
            if overflow := linked.outcome.get("overflow"):
                if spills:
                    overflows.append(f"{'+'.join(item['name'] for item in spills)} BSS spill: {overflow}")
                else:
                    overflows.append(overflow)
                continue
            files = placement / "verified.json"
            verified_tree = placement / "verified-tree"
            extension_artifacts = (
                mod_ninja_extension.register_images(
                    run, placement, extensions, checked=checked,
                    resident_elf=linked.elf, archive=runtime_archive)
                if extensions else None)
            extension_images = extension_artifacts[0] if extension_artifacts else None
            inventory_plan = None
            inventory_inputs = []
            if mode == "image" and build_mode == "release" and request.candidate_region is None:
                inventory_plan = placement / "shipping-objects.json"
                inventory_inputs = [Path(obj["source_inputs"]) for obj in
                                    [*final, *(extensions.owned if extensions else ())]]
                write(inventory_plan, list(map(str, inventory_inputs)))
            graph = action_graph()
            # Every object has its stack report unless an inspection build
            # compiled it; the check reads the objects the link kept.
            stack_report = None
            if final and all("stack_usage" in obj for obj in final):
                stack_report = placement / "stack-budget.json"
                headers = [source for source in sources if source.suffix == ".h"]
                edge(graph, "stack-budget", stack_report, final_plan, linked.link_map, linked.script, inventory,
                     inputs=[final_plan, linked.link_map, linked.script, inventory, *headers,
                             *(Path(obj[key]) for obj in final for key in ("object", "stack_usage"))],
                     implicit=[HELPERS / "mod_stack_budget.py",
                               mod_package.ratchet_file(mod.MODS, mod_stack_budget.RATCHET)])
            link_inputs = [linked.plan, linked.elf, linked.link_map, linked.script, linked.discovery, linked.estimate]
            verify_inputs = [configured, checked, region, final_plan, *link_inputs,
                             selection, asset_plan, menu_plan, metadata, *asset_reports, *catalog_inputs,
                             *menu_roots, *resource_proofs, *final_inputs, *firmware_inputs, *symbols,
                             *declarations, *provenance, *verification_context_inputs(target["firmware"]),
                             *lint_stamps, *([inventory_plan, *inventory_inputs] if inventory_plan else []),
                             *((extension_artifacts[0], *extension_artifacts[1])
                               if extension_artifacts else ()),
                             *((stack_report,) if stack_report else ())]
            if any(item["meta"].get(mod_stock_package.REFERENCE) for item in active_libraries):
                package = mod_stock_package.package_path(mod.MODS, target["firmware"])
                exports = read(package)["targets"][mod_stock_package.target_key(target_file, target)]
                verify_inputs.extend((package, *(mod.ROOT / path for path in exports["headers"])))
            if catalog_inputs:
                from tools import firmware_registry

                verify_inputs.extend(mod_ninja_catalog.stock_inputs(firmware_registry.load(target["firmware"])))
            edge(graph, "verify", files, configured, checked, region, final_plan, *link_inputs,
                 selection, asset_plan, menu_plan, metadata, verified_tree,
                 str(extension_images) if extension_images else "",
                 str(inventory_plan) if inventory_plan else "",
                 str(stack_report) if stack_report else "",
                 inputs=list(dict.fromkeys(verify_inputs)),
                 implicit=[*policy, *menu_policy, HELPERS / "mod_footprint.py", HELPERS / "mod_memory_plan.py",
                           HELPERS / "ninja_artifacts.py",
                           mod.ROOT / "decomp/mods/ratchets/resident-buffers.txt",
                           mod.ROOT / "tools/release/bodies.json",
                           mod.MODS / "fujimod.json",
                           *mod_package.object_check_inputs(mod.MODS),
                           HELPERS / "runtime_artifact.py", mod.HEADER,
                           mod.HEADER.parent / "x70_walkthrough_native.h",
                           mod.LIBS / "native_ui.py", mod.LIBS / "resources/catalog/hooks.json"],
                 extra_outputs=[verified_tree])
            run.register(f"arm-{name}-verify-{variant}", graph)
            qualified_at = time.time_ns()
            run.build(files, jobs=jobs)

            current = work / "current"
            current.mkdir(exist_ok=True)
            results.mkdir(parents=True, exist_ok=True)
            publisher = register_tool(run, mod.ROOT, HostTool(
                "ninja-publish", HELPERS / "ninja_publish.c", ("-std=c11", "-O2", "-Wall", "-Wextra", "-Werror")))
            members = read(files)
            published = [files, verified_tree]
            graph = Graph()
            graph.rule("arm32_publish", "$action", audit=True, runner=True)
            command = shlex.join(map(str, [publisher, result, results, current, verified_tree, *members]))
            graph.edge([result], "arm32_publish", published, implicit=[publisher],
                       implicit_outputs=[*(current / member for member in members), results],
                       variables={"action": command})
            run.register(f"arm-{name}-publish", graph)
            run.build(result, jobs=jobs)
            configuration_inputs.update([checked, region, *api.headers, *menu_policy])
            mod_ninja_replay.register(entry_manifest, configuration_inputs,
                                      (plan for plans in environment_plans.values() for plan in plans), qualified_at,
                                      configured=workspace.directory / "build.ninja")
            return read_result(result)
        raise mod.ModError("No qualified target region fits:\n" + "\n".join(overflows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mod", action="append", required=True, dest="specs")
    parser.add_argument("--target", default=TARGET)
    parser.add_argument("--mode", choices=("image", "runtime", "emulator"), default="image")
    parser.add_argument("--build-mode", choices=("release", "inspection", "debug"), default="release")
    parser.add_argument("--bare-image", action="store_true")
    parser.add_argument("--region", help="address:size or a checked XPP region name")
    parser.add_argument("--no-in-place", action="store_true")
    parser.add_argument("--replace-stock-region-sha256")
    parser.add_argument("--device-selector", type=int, help="X-E3 stock payload selector")
    parser.add_argument("--stock-card", type=Path, help="directory containing the selected stock X-E3 SD card files")
    parser.add_argument("--nonce", type=lambda value: int(value, 0))
    parser.add_argument("--require-all", action="store_true", help="the default; kept for old command lines")
    parser.add_argument("--allow-unavailable", action="store_true",
                        help="leave out mods that cannot build instead of failing")
    parser.add_argument("--replay", action="store_true", help="run an already configured ARM32 graph")
    parser.add_argument("--build-root", type=Path)
    parser.add_argument("-j", type=int, dest="jobs")
    args = parser.parse_args()
    region = args.region
    if region is not None and (":" in region or (
            args.target != XE3_TARGET and mod._target_backend(args.target) not in ("xpp", "xp4"))):
        try:
            region = mod.parse_region(region)
        except ValueError:
            parser.error("--region must have the form address:size")
    request = Request(tuple(args.specs), mode=args.mode, bare_image=args.bare_image, region=region,
                      in_place=not args.no_in_place, nonce=args.nonce, require_all=not args.allow_unavailable,
                      build_mode=args.build_mode, target=args.target,
                      replace_stock_region_sha256=args.replace_stock_region_sha256,
                      device_selector=args.device_selector, stock_card=args.stock_card)
    try:
        from decomp.tools import build_progress

        with build_progress.session(mod.ROOT, f"{request.target} mod {request.mode} build"):
            print(build(request, root=args.build_root, jobs=args.jobs, replay=args.replay))
    except (mod.ModError, ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    except subprocess.CalledProcessError:
        parser.exit(1, "Mod Ninja build failed\n")


if __name__ == "__main__":
    main()
