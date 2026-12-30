"""Bounded edges for the ARM32 mod Ninja qualification graph."""
from __future__ import annotations

from collections import defaultdict
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
import zlib

from decomp.tools import mod, mod_core1_code, mod_core1_sites, mod_ninja, mod_thumb
from decomp.tools import stock_code
from decomp.tools import stock_symbols
from decomp.tools.mod_ninja import (TARGET, Request, RequestProjection, boot_patch_target_fields,
                                    flash_target_fields,
                                    library_inventory, project_request, write)
from decomp.tools.mod_ninja_link import ScriptSpelling
from decomp.tools import ninja_graph
from decomp.tools.ninja_graph import write_if_changed


def read(path):
    """Read a step document, rewriting the paths its checkout recorded.

    A request names the checkout's spec directories absolutely. A step that
    runs the graph over another root (the action check's scratch root) reads the
    same files there."""
    value = mod_ninja.read(path)
    execution = ninja_graph.execution_root()
    if isinstance(value, dict):
        recorded = value.pop("root", None)
        if execution is not None and isinstance(recorded, str):
            value = ninja_graph.rebase_paths(value, recorded, execution)
    return value


STOCK_WORD_USE = re.compile(r'\bFM_(?:TARGET_)?STOCK_WORD(?:_NEXT)?\(\s*(\w+)\s*\)')
STOCK_WORD_NAME = re.compile(r'\bFM_(?:TARGET_)?STOCK_WORD(?:_NEXT)?_(\w+)')


def stock_word_defines(source_symbols, target_symbols, stocks):
    """The stock-word macros the maintained mod sources ask for.

    `FM_STOCK_WORD_<name>` is the reference image's word at the X70 symbol, so a
    hook's expected word still guards the source site on a port. `FM_TARGET_STOCK_WORD_<name>`
    is the selected target's word at the same symbol, which an entry-replaying thunk
    re-executes without baking a source word into the mod.
    """
    from decomp.tools import mod_port, mod_source_files

    names = set()
    for pattern in ('*.c', '*.S'):
        for path in mod_source_files.source_files(mod.MODS, pattern):
            text = path.read_text(errors='ignore')
            names.update(STOCK_WORD_USE.findall(text))
            names.update(STOCK_WORD_NAME.findall(text))
    names &= set(source_symbols) & set(target_symbols)
    if not names:
        return ''
    source = stock_code.reader(mod_port.maps.registry.regions(
        mod_port.maps.registry.load('x70-110')))
    target = stock_code.reader([(stock['base'], stock['data']) for stock in stocks])
    lines = []
    for name in sorted(names):
        at = source_symbols[name]
        target_at = target_symbols[name]
        try:
            word = int.from_bytes(source(at, 4), 'little')
            next_word = int.from_bytes(source(at + 4, 4), 'little')
            target_word = int.from_bytes(target(target_at, 4), 'little')
        except (ValueError, KeyError) as error:
            raise mod.ModError(f'FM_STOCK_WORD({name}) cannot read the stock word: {error}') from error
        lines += [f'#define FM_STOCK_WORD_{name} {word:#010x}',
                  f'#define FM_STOCK_WORD_NEXT_{name} {next_word:#010x}',
                  f'#define FM_TARGET_STOCK_WORD_{name} {target_word:#010x}']
    return '\n'.join(lines) + '\n'


def read_target(out, header, name=TARGET, qualification_file=None):
    from decomp.tools import mod_availability
    from decomp.tools import mod_layout

    name = str(name)
    qualification = read(qualification_file) if qualification_file is not None else {}
    kind = qualification.get('kind')
    if kind not in (None, 'check', 'candidate'):
        raise mod.ModError('Unknown ARM32 target qualification purpose')
    port = {}
    if name == TARGET and kind != 'candidate' and not qualification.get('symbol_map'):
        target, stocks = mod.load_target(name)
        if target.get("symbol_map") or target["unit"] != "app":
            raise mod.ModError("The matching ARM32 Ninja target needs the X70 symbol and stock inputs")
        symbols = mod.build.read_symbols_uncached(target["unit"])
        source_symbols = symbols
    else:
        from decomp.tools import mod_port

        if kind == 'candidate':
            target, stocks, _ = mod.candidate_target(qualification['specs'], name, qualification['candidate_region'])
            rows, all_rows = mod_port.maps.load_map(mod.ROOT / target['symbol_map'],
                mod_port.maps.registry.load(target['firmware']), units=target['stock_units'])
        else:
            target, stocks, rows, all_rows = mod_port.load_target(name, symbol_map=qualification.get('symbol_map'))
        if kind is None:
            mod_port.require_region(target)
        registry = mod_port.maps.registry
        firmware = registry.load(target["firmware"])
        paths = {(unit, section["name"]): section["file"] for unit in target.get('stock_units', ['main'])
                 for section in registry.mapped_manifest(firmware, unit)["sections"]
                 if section.get("executable", True)}
        stock_files = []
        for stock in stocks:
            path = paths[stock["unit"], stock["name"]]
            if mod.sha256(stock["data"]) != stock["sha256"]:
                raise mod.ModError(f"{path} does not match the target's mapped stock hash")
            stock_files.append(dict(path=path, **{key: value for key, value in stock.items() if key != "data"}))
        symbols = {symbol: int(row["other_address"], 0) for symbol, row in rows.items()}
        source_symbols = {symbol: int(row["x70_address"], 0) for symbol, row in rows.items()
                          if row.get("x70_address")}
        symbol_map = (target["symbol_map"] if stock_symbols.facts() is None
                      else str(stock_symbols.path(target["firmware"])))
        port = dict(rows=rows, stock_files=stock_files,
                    stock_symbol_map=dict(file=symbol_map, sha256=mod.sha256((mod.ROOT / symbol_map).read_bytes())))
        if kind == 'check':
            port['all_rows'] = all_rows
    target_fields = {**boot_patch_target_fields(target), **flash_target_fields(target)}
    identity, fields = mod_layout.load(target)
    text = mod_layout.target_defines(target) + mod_layout.header(identity, fields)
    text += stock_word_defines(source_symbols, symbols, stocks)
    write_if_changed(header, text)
    identity["header_sha256"] = mod.sha256(text.encode())
    compiler_symbols = mod_availability.toolchain_symbols(mod)
    write(out, dict(target=target, target_fields=target_fields, layout=identity, fields=fields, symbols=symbols,
                    compiler_symbols=sorted(compiler_symbols), **port))


def target_stocks(checked):
    if "stock_files" not in checked:
        return mod.load_target(checked["target"]["name"])[1]
    return [dict(stock, data=(mod.ROOT / stock["path"]).read_bytes()) for stock in checked["stock_files"]]


def filtered_symbols(checked):
    compiler_symbols = set(checked["compiler_symbols"])
    return {name: address for name, address in checked["symbols"].items()
            if name not in compiler_symbols and not name.startswith("__aeabi_")}


def selection_projection(request, target):
    if request.get('purpose') == 'check':
        from decomp.tools.mod_ninja_check import requested_items

        return RequestProjection(tuple(requested_items(request['specs'], target['name'])), (), ())
    return project_request(Request(**request), target)


def declare(out, request_file, checked_file):
    from decomp.tools import mod_availability

    request, checked = read(request_file), read(checked_file)
    target, fields = checked["target"], checked["fields"]
    library_target = {**target, **checked.get("target_fields", {})}
    items = selection_projection(request, target).items
    if request.get('candidate_region') is not None:
        write(out, dict(active=[item['name'] for item in items], disabled={},
                        evidence={item['name']: {} for item in items}, hooks={}))
        return
    disabled, resolved, incomplete = mod_availability.declared_requirements(
        items, target, filtered_symbols(checked), checked.get("rows"), fields, mod,
        library_target=library_target)
    active = mod_availability.prune_required_mods(items, disabled, target, mod)
    state = dict(active=[item["name"] for item in active], disabled=disabled, evidence=resolved, hooks={})
    if incomplete:
        state["incomplete"] = [(owner, [lib["name"] for lib in libraries])
                               for owner, libraries in incomplete.items()]
    write(out, state)


def inspect_incomplete(out, declared_file, checked_file, diagnostic_plan):
    """Extend disabled reasons from partial object facts, without establishing reachability."""
    from decomp.tools import mod_availability

    declared, checked, plans = map(read, (declared_file, checked_file, diagnostic_plan))
    if [owner for owner, _ in declared.pop("incomplete")] != [plan["consumer"] for plan in plans]:
        raise mod.ModError("Incomplete library diagnostic plan does not match the declared selection")
    symbols = filtered_symbols(checked)
    events = [event for plan in plans for event in plan.get("events", [])]
    ignored = linker_symbols(events) | set(checked["compiler_symbols"])
    for plan in plans:
        consumer = plan["consumer"]
        objects = entries(plan["objects"])
        defined = {name for obj in objects for name in obj["facts"]["defined"]}
        missing = set()
        for obj in objects:
            needs = mod_availability.retained_names(Path(obj["object"]), obj["references"], set())
            needs.update(hook["name"] for hook in obj["hooks"] if hook["kind"] == 4)
            for name in needs - defined - ignored:
                symbol = plan["aliases"].get(name, name)
                if symbol not in symbols:
                    missing.add((obj["owner"], symbol))
        declared["disabled"][consumer].extend(plan["refusals"])
        declared["disabled"][consumer].extend(
            dict(kind="symbol", owner=owner, symbol=symbol,
                 message="Stock or library symbol unavailable: " + symbol)
            for owner, symbol in sorted(missing))
    write(out, declared)


def entries(path):
    objects = [dict(item, **read(item["facts"])) for item in read(path)]
    # JSON stores relocation locations as arrays. Restore the tuples that
    # mod_port's semantic hook policies compare against their declarations.
    for obj in objects:
        for hook in obj["hooks"]:
            for field in ("site", "expected_symbol", "target_site"):
                if field in hook:
                    hook[field] = tuple(hook[field])
    return objects


def paths(objects):
    return [(item["owner"], Path(item["object"])) for item in objects]


def link_output_path(name, directory, level):
    """Resolve a linker diagnostic's input spelling against its script directory."""
    path = Path(name)
    if path.is_absolute():
        return path.resolve()
    if path.parts[:level] != ("..",) * level:
        raise ValueError(f"Linker input {name} is not spelled {level} levels up")
    return directory.joinpath(*path.parts[level:]).resolve()


def verify_packages(items, libraries, objects, checked):
    from decomp.tools import mod_package, mod_stock_package

    if not any(item["meta"].get("layer") for item in (*items, *libraries)):
        return
    # These symbols are supplied by the freestanding AAPCS32 toolchain runtime.
    abi = set(checked["compiler_symbols"])
    abi.update(name for library in libraries if library["library"] == mod.COMPILER_RUNTIME
               for name in library["meta"].get("local_symbols", ()))
    # mod.linker_script defines the declared region's end in every ARM32 link.
    abi.update(("__start_fm_picture_tags", "__stop_fm_picture_tags", "__x70_stock_display_filters_start",
                "__x70_stock_display_filters_end", "__x70mod_region_limit"))
    # The linker bounds each declared event's handler section.
    abi.update(f"__{edge}_fm_ev_{event}" for library in libraries
               for event in library["meta"].get("events", ()) for edge in ("start", "stop"))
    refs = {item["meta"][mod_stock_package.REFERENCE] for item in libraries
            if item["meta"].get("layer") == "implementation" and mod_stock_package.REFERENCE in item["meta"]}
    stock_names = {}
    if refs:
        target = checked["target"]["name"]
        target_file = mod.MODS / "targets" / f"{target}.json"
        resolved = filtered_symbols(checked)
        stock_names = {ref: mod_package.stock_package_names(
            mod.MODS, target_file, ref, resolved=resolved) for ref in refs}
    mod_package.verify_objects(mod.MODS, [*items, *libraries],
                               ((owner, obj["object"]) for obj in objects
                                for owner, _ in obj.get("aliases", ((obj["owner"], obj["source"]),))),
                               abi_symbols=abi, stock_symbols=stock_names)


def summaries(objects):
    return [(item["owner"], Path(item["object"]), mod.object_summary_from_facts(item["facts"]))
            for item in objects]


def plan_runner(out, checked_file, object_plan):
    objects = entries(object_plan)
    summaries = [(item["owner"], Path(item["object"]),
                  mod.object_summary_from_facts(item["facts"])) for item in objects]
    early = any(summary["sizes"].get("fm_ev_FM_BootSettings", 0)
                for _, _, summary in summaries)
    late = any(summary["sizes"].get(name, 0) for _, _, summary in summaries
               for name in ("fm_ev_FM_BootScreenOn", "fm_ev_FM_BootBackground"))
    if not late:
        from decomp.tools import mod_phase
        late = any(mod_phase.has_declared_code_phase(path.read_bytes(), 'overlays')
                   for _, path, summary in summaries
                   if summary['sizes'].get('.x70mod.hook_phases', 0))
        if not late:
            from tools import firmware_registry
            checked = read(checked_file)
            firmware = firmware_registry.load(checked["target"]["firmware"])
            ranges = mod_phase.phase_ranges(firmware, infer_kernel_bss=False)
            late = mod_phase.has_overlay_code_site(summaries, filtered_symbols(checked), ranges)
    fini_count = sum(kind == mod.FINI_KIND for item in objects for kind in item["facts"]["kinds"])
    write(out, dict(early=early, late=late, fini_count=fini_count))


def linker_symbols(events=()):
    script = mod.linker_script(0x02000000, 0x02000000, [], {}, events=events)
    return (set(re.findall(r"\b(__x70\w+|__fm_feature_registry_(?:start|end)|"
                           r"__start_fm_\w+|__stop_fm_\w+)\s*=", script)))


def plan_probe(out, symbols_file, request_file, checked_file, object_plan, framework_plan):
    """Plan a diagnostic GC link whose bytes cannot reach publication."""
    from decomp.tools.mod_ninja_link import write_link_symbols

    request, checked = read(request_file), read(checked_file)
    projection = selection_projection(request, checked["target"])
    library_target = {**checked["target"], **checked.get("target_fields", {})}
    libraries = library_inventory(projection.items, library_target)
    events = [lib["meta"] for lib in libraries]
    objects = [*entries(object_plan), *entries(framework_plan)]
    defined = {name for obj in objects for name in obj["facts"]["defined"]}
    referenced = {name for obj in objects for name in obj["facts"]["undefined"]}
    compiler = set(checked["compiler_symbols"])
    linker = linker_symbols(events)
    # The old link could resolve weak stock references too. Keep those real
    # addresses, without putting unrelated stock exports into the ELF.
    provides = {name: address for name, address in filtered_symbols(checked).items()
                if name in referenced and name not in defined and not name.startswith("@") and ":" not in name}
    # Only missing strong references get placeholders: reachability can
    # still be measured, and availability rejects any retained use.
    required = {name for obj in objects for name in obj["needs"]}
    for name in sorted(required - defined - linker - compiler - provides.keys()):
        provides[name] = 0x02000000
    script = mod.linker_script(
        0x02000000, 0x02000000, paths(objects), provides,
        runtime=request["mode"] == "runtime", events=events,
        facts=[obj["facts"] for obj in objects],
        naming=ScriptSpelling(Path(out).parent, 1))
    write_if_changed(out, script)
    write_link_symbols(symbols_file, provides)


def read_probe_gc(out, diagnostics):
    status, _, errors = diagnostics.read_text(errors="replace").partition("\n")
    if status != "ok":
        raise mod.ModError(f"Invalid diagnostic linker status in {diagnostics}")
    discarded = set()
    trace = re.compile(r"removing unused section [`']([^']+)' in file [`']([^']+)'", re.IGNORECASE)
    for line in errors.splitlines():
        if match := trace.search(line):
            discarded.add((str(link_output_path(match[2], Path(diagnostics).parent, 1)), match[1]))
    write(out, sorted(discarded))


def attach_asset_metadata(reports, items):
    by_name = {item["name"]: item for item in items}
    for owner, report in reports.items():
        if owner not in by_name:
            raise mod.ModError(f"Asset report has no selected owner: {owner}")
        status = read(report)
        if status["kind"] != "success":
            raise mod.ModError(f"Refused asset bundle in selected plan: {owner}")
        by_name[owner]["assets"] = status["assets"]


def reject_assets(out, request_file, checked_file, prior_file, asset_plan):
    """Prune consumers when a selected asset or catalog lacks checked target inputs."""
    from decomp.tools import mod_availability

    request, checked, prior = map(read, (request_file, checked_file, prior_file))
    target = checked["target"]
    library_target = {**target, **checked.get("target_fields", {})}
    items = selection_projection(request, target).items
    active = [item for item in items if item["name"] in prior["active"]]
    libraries = mod.resolve_libs(active, target=library_target)
    _, consumers = mod_availability.ownership(active, libraries)
    disabled = prior["disabled"]
    for owner, report in read(asset_plan).items():
        status = read(report)
        if status["kind"] != "target-input":
            continue
        affected = consumers.get(owner, set())
        if not affected:
            raise mod.ModError(f"Refused asset has no selected consumer: {owner}")
        if request.get('candidate_region') is not None:
            raise mod.ModError(status['message'])
        for uid in affected:
            disabled.setdefault(uid, []).append(dict(kind="resource", owner=owner, message=status["message"]))
    remaining = mod_availability.prune_required_mods(items, disabled, target, mod)
    if len(remaining) >= len(active):
        raise mod.ModError("An asset refusal did not narrow the mod selection")
    write(out, dict(active=[item["name"] for item in remaining], disabled=disabled,
                    evidence=prior["evidence"], hooks=prior["hooks"]))


def decide(out, request_file, checked_file, prior_file, object_plan, phase_plan, discarded_file,
           diagnostic_file, framework_plan, asset_plan, extension_plan, resource_generated=None):
    from decomp.tools import mod_availability

    request, checked, prior = read(request_file), read(checked_file), read(prior_file)
    target = checked["target"]
    library_target = {**target, **checked.get("target_fields", {})}
    items = selection_projection(request, target).items
    active = [item for item in items if item["name"] in prior["active"]]
    disabled, evidence, hooks_checked = prior["disabled"], prior["evidence"], prior["hooks"]
    if active:
        stocks = target_stocks(checked)
        libraries = mod.resolve_libs(active, target=library_target)
        events = [lib["meta"] for lib in libraries]
        attach_asset_metadata(read(asset_plan), [*active, *libraries])
        owners, consumers = mod_availability.ownership(active, libraries)
        aliases = {name: stock for lib in libraries for name, stock in lib["aliases"].items()}
        objects = entries(object_plan)
        framework = entries(phase_plan)
        diagnostic = [*objects, *entries(framework_plan)]
        # Extension objects link against the resident image and their own libraries.
        extension_objects = [obj for obj in entries(extension_plan) if obj["mod"] in prior["active"]]
        defined = {name for obj in [*objects, *framework] for name in obj["facts"]["defined"]}
        discarded = {tuple(row) for row in read(discarded_file)}
        init_owners = defaultdict(set)
        inputs = []
        for obj in objects:
            uids = set().union(*(owners.get(tuple(alias), set()) for alias in obj["aliases"]))
            inputs.append((obj["object"], uids, set(obj["needs"]),
                           [dict(hook, mod=obj["owner"]) for hook in obj["hooks"]]))
            sizes = obj["facts"]["sizes"]
            if sizes.get("fm_ev_FM_BootSettings", 0):
                init_owners[6].update(uids)
            if sizes.get("fm_ev_FM_BootScreenOn", 0) or sizes.get("fm_ev_FM_BootBackground", 0):
                init_owners[7].update(uids)
        inputs.extend((obj["object"], {obj["mod"]}, set(obj["needs"]),
                       [dict(hook, mod=obj["owner"]) for hook in obj["hooks"]]) for obj in extension_objects)
        if request["mode"] == "runtime":
            init_owners[6].update(prior["active"])
        inputs.extend((obj["object"], init_owners[obj["phase"]], set(obj["needs"]), obj["hooks"])
                      for obj in framework)
        diagnostic_summaries = {path: summary for _, path, summary in summaries(diagnostic)}
        references = {Path(obj["object"]): obj["references"] for obj in objects}
        # Each extension links alone with --gc-sections from its roots: only
        # the references that link keeps are the mod's stock needs.
        from decomp.tools import mod_extension
        for owner in {obj["mod"] for obj in extension_objects}:
            owned = [obj["object"] for obj in extension_objects if obj["mod"] == owner]
            kept = mod_availability.gc_retained_undefined(owned, mod_extension.ROOTS, mod_extension.KEEP)
            references.update({Path(path): {"retained": sorted(names)} for path, names in kept.items()})
        failures, _ = mod_availability.linked_decisions(
            inputs, paths(diagnostic), diagnostic_file.read_bytes(), discarded,
            target=target, stocks=stocks, symbols=filtered_symbols(checked), rows=checked.get("rows"), aliases=aliases,
            defined=defined, linker_names=linker_symbols(events), compiler_symbols=set(checked["compiler_symbols"]),
            framework_paths={obj["object"] for obj in framework}, consumers=consumers,
            resolved=evidence, checked=hooks_checked, api=mod, object_summary=diagnostic_summaries.__getitem__,
            retained_references=lambda path, drops: mod_availability.retained_names(path, references[path], drops),
            resource_generated=resource_generated)
        if request.get('candidate_region') is not None and any(failures.values()):
            raise mod.ModError('\n'.join(reason['message'] for reasons in failures.values() for reason in reasons))
        disabled.update((uid, reasons) for uid, reasons in failures.items() if reasons and uid not in disabled)
        mod_availability.drop_defined_symbol_reasons(disabled, defined)
    active_names = [item["name"] for item in mod_availability.prune_required_mods(items, disabled, target, mod)]
    write(out, dict(active=active_names, disabled=disabled, evidence=evidence, hooks=hooks_checked))


def source_hashes(item, sources):
    return {str(source.relative_to(item["directory"])): mod.sha256(source.read_bytes()) for source in sources}


def selected_items(projection, target, selected_names, *, mode, target_fields=()):
    items = projection.active(selected_names)
    libraries = mod.resolve_libs(items, target={**target, **target_fields})
    projection.configure([*items, *libraries])
    if mode == "runtime":
        for item in [*items, *libraries]:
            item["flags"] += " -mword-relocations"
    return items, libraries


def check_region(target, stocks, mode, address, size, spills=()):
    if address < 0 or address % 32 or size <= 0 or address + size > 1 << 32:
        raise mod.ModError(f"region 0x{address:08x}+0x{size:x}: expected a positive 32-byte-aligned ARM32 range")
    for stock in stocks:
        if address < stock["base"] + len(stock["data"]) and stock["base"] < address + size:
            raise mod.ModError(f"region 0x{address:08x}+0x{size:x} overlaps {stock['name']}")
    spills = tuple(spills or ())
    if spills and mode != "image":
        raise mod.ModError("spill regions require an image build")
    for index, spill in enumerate(spills):
        spill_address, spill_size = spill["address"], spill["size"]
        if (spill_address < 0 or spill_address % 32
                or spill_size <= 0 or spill_address + spill_size > 1 << 32):
            raise mod.ModError(f"spill region {spill['name']} is not a positive 32-byte-aligned image range")
        if spill_address < address + size and address < spill_address + spill_size:
            raise mod.ModError(f"spill region {spill['name']} overlaps the primary region")
        for other in spills[:index]:
            if spill_address < other["address"] + other["size"] and other["address"] < spill_address + spill_size:
                raise mod.ModError(f"spill region {spill['name']} overlaps {other['name']}")
        for stock in stocks:
            if spill_address < stock["base"] + len(stock["data"]) and stock["base"] < spill_address + spill_size:
                raise mod.ModError(f"spill region {spill['name']} overlaps {stock['name']}")
    for clear in target.get("bss_clears", []) if mode == "image" else ():
        start, end = mod.number(clear["start"]), mod.number(clear["end"])
        if address < end and start < address + size:
            raise mod.ModError(f"region 0x{address:08x}+0x{size:x} intersects "
                               f"0x{start:08x}..0x{end:08x}, zeroed at boot")


_MAP_INPUT = re.compile(r"^ (\S+)\s+0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)\s+(\S.*)$")
_MAP_INPUT_PATH = re.compile(r"^\s+(\S+)\(([^()]+)\)\s*$")
_MAP_INPUT_NAME = re.compile(r"^\s+(\.[^\s()]+)\s*$")
_MAP_INPUT_ADDRESS = re.compile(r"^\s+0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)\s+(\S.*?)\s*$")


def retained_sections(link_map):
    """Input sections placed by the linker map, keyed by (object, section).

    GNU ld prints a kept input either on one line (input name, address, size,
    object) or as an object-and-section line followed by a name line and an
    address line. Sections discarded by --gc-sections appear only under the
    separate "Discarded input sections" heading, before the map's body."""
    present, name, obj, started = set(), None, None, False
    for line in link_map.read_text(errors="replace").splitlines():
        if not started:
            started = line.startswith("Linker script and memory map")
            continue
        if line and not line[0].isspace():
            name = obj = None
            continue
        match = _MAP_INPUT.match(line)
        if match:
            section, address, size, source = match.groups()
            if (int(address, 16) and int(size, 16) and not section.startswith("*")
                    and not source.startswith("*")):
                present.add((source.split(" (", 1)[0], section))
            name = obj = None
            continue
        match = _MAP_INPUT_PATH.match(line)
        if match:
            obj, name = match.groups()
            if obj.startswith("*"):
                # A script pattern such as *(.text .text.*), not an input: the
                # input after it stands on its own.
                name = obj = None
            continue
        match = _MAP_INPUT_ADDRESS.match(line)
        if match:
            address, size, source = match.groups()
            if name and int(address, 16) and int(size, 16) and (obj is None or source == obj):
                present.add((obj or source, name))
            name = obj = None
            continue
        match = _MAP_INPUT_NAME.match(line)
        if match:
            name = match[1]
            continue
        name = obj = None
    return present


def stack_budget(out, object_plan, map_file, script_file, inventory):
    """Check the deepest direct call path of every callback on a known small stack."""
    from decomp.tools import mod_stack_budget

    objects = read(object_plan)
    spell = ScriptSpelling(Path(script_file).parent, 2)
    original = {spell(obj["object"]): obj["object"] for obj in objects}
    retained = {(original[source], section) for source, section in retained_sections(map_file)
                if source in original}
    headers = [path for path in read(inventory) if path.endswith(".h")]
    from decomp.tools import mod_package

    report = mod_stack_budget.check(
        [(obj["owner"], obj["object"], obj["stack_usage"]) for obj in objects],
        events=mod_stack_budget.event_declarations(headers), retained=retained,
        known=mod_package.read_exceptions(mod.MODS, mod_stack_budget.RATCHET))
    try:
        mod_stack_budget.write_report(out, report)
    except mod_stack_budget.StackBudgetError as error:
        raise mod.ModError(str(error)) from error


def linked_records(elf, objects):
    owners = [(item["owner"], item["facts"]["sizes"].get(".x70mod.hooks", 0)) for item in objects]
    hooks = elf["sections"].get(".x70mod.hooks", dict(address=mod.HOOKS_BASE, data=b""))
    strings = elf["sections"].get(".x70mod.strings", dict(address=mod.HOOKS_BASE, data=b""))
    return mod.parse_records((hooks["address"], hooks["data"]), (strings["address"], strings["data"]), owners)


def plan_menu(out, prior_file, selection_file, probe=None, object_plan=None):
    from decomp.tools import mod_ninja_menu

    # Only the diagnostic link of the final selection can size the menu.
    if probe is None or read(prior_file)["active"] != read(selection_file)["active"]:
        write(out, {})
    else:
        definitions = mod.defined_symbols(summaries(entries(object_plan)))
        mod_ninja_menu.emit_plan(out, probe.read_bytes(), definitions)


def checked_patch_plan(elf_bytes, elf, records, overrides, objects, target, stocks, symbols, items, libraries,
                       *, runtime=False, standalone=False, resource_generated=None):
    """Resolve semantic hooks and verify stock once for this final link."""
    from decomp.tools import mod_port
    from decomp.tools import mod_phase
    from decomp.tools import mod_stock_values
    from tools import firmware_registry

    if target.get("symbol_map") or any(rec["kind"] in (8, mod.mod_entry.ENTRY_KIND) or rec.get("target_site")
                                       for rec in records):
        mod_port.verify_records(records, paths(objects), target, stocks, elf=elf,
                                aliases={name: stock for lib in libraries for name, stock in lib["aliases"].items()},
                                resource_generated=resource_generated)
    override_by_name = {item['name']: item for item in overrides}
    for record in records:
        if record['kind'] == 4:
            record['stock_address'] = override_by_name[record['name']]['stock']
    firmware = firmware_registry.load(target['firmware'])
    try:
        event_names = [name.removeprefix('fm_ev_') for name in mod.event_sections(
            [lib['meta'] for lib in libraries]) if name.startswith('fm_ev_')]
        object_summaries = summaries(objects)
        subscribers = list(mod_phase.subscribers(elf_bytes, event_names, 4))
        mod_phase.assign_subscriber_owners(subscribers, object_summaries, 4)
        phase_ranges = mod_phase.phase_ranges(firmware)
        hook_ranges = mod_phase.phase_ranges(firmware, infer_kernel_bss=False)
        mod_phase.hook_phases(elf_bytes, records, hook_ranges)
        core1_sites = mod_core1_sites.listed(mod._catalog_soc_id(target['firmware']))
        if core1_sites and not target.get('symbol_map'):
            misspelled = mod_core1_sites.unknown(core1_sites, symbols)
            if misspelled:
                raise ValueError(f'{mod_core1_sites.SITES.name} lists stock functions the symbols do not have, so '
                                 'the check cannot see hooks there: ' + ', '.join(misspelled))
        if core1_sites:
            unrecorded = mod_core1_sites.check(records, mod_core1_code.core1_functions(elf_bytes),
                                               mod.symbolizer(symbols, stocks), core1_sites)
            if unrecorded:
                raise ValueError('hooks at stock sites core 1 runs are not core-1 code:\n' + '\n'.join(unrecorded))
        graph = mod_phase.RelocationGraph(elf_bytes)
        handlers = [(f"{record['mod']} {record['name']}", record['value'], record['phase'], False)
                    for record in records if record.get('phase')
                    and record['kind'] in (1, 2, 4, 5, mod.mod_entry.ENTRY_KIND)]
        for record in records:
            if record.get('site_kind') == 'data-word':
                region = graph.region_at(record['value'])
                if region is not None:
                    handlers.append((f"{record['mod']} {region[3]}", record['value'], record['phase'], False))
        handlers += [(f"{item['mod']} {item['event']} {item['name']}", item['address'], item['phase'],
                      True)
                     for item in subscribers if item['phase']]
        works = list(mod_phase.works(elf_bytes, 4))
        handlers += [(f"work {item['name']}", item['address'], item['phase'], True) for item in works]
        mod_phase.refuse_long_work(graph, works, mod_phase.long_computation_symbols(libraries, object_summaries))
        phase_violations = mod_phase.check(graph, handlers, phase_ranges)
        for violation in phase_violations:
            print(f'phase violation: {violation}', file=sys.stderr)
    except (ValueError, KeyError, OSError) as error:
        raise mod.ModError(str(error)) from error
    for record in records:
        if record['kind'] == 4 and 'phase' in record:
            override_by_name[record['name']]['phase'] = record['phase']
    read_word = mod.word_reader(stocks)
    try:
        if mod.thumb_target(target):
            returns = mod_thumb.exception_return_records(
                target, [obj["facts"] for obj in objects],
                {name: row["value"] for name, row in elf["symbols"].items()}, standalone=standalone)
            records = [*records, *returns]
        arm_entries = mod_thumb.link_entries(elf_bytes)
        entry_records = [dict(record, value=arm_entries.stock_address(record['value']))
                         if record['kind'] == mod.mod_entry.ENTRY_KIND else record for record in records]
    except ValueError as error:
        raise mod.ModError(str(error)) from error
    lowered, entry_patches = mod.mod_entry.arm32_records(entry_records, elf, read_word, mod.encode_branch)
    words = mod.plan_words(lowered, overrides, read_word, mod.symbolizer(symbols, stocks), arm_entries)
    from decomp.tools import binding_grades
    refused = binding_grades.check(target, words)
    if refused:
        raise mod.ModError('\n'.join(refused))
    for word in words:
        record = next((row for row in lowered if row['mod'] == word['mod'] and row['name'] == word['name']
                       and (row['address'] == word['address'] or row['kind'] == 4)), None)
        if record and 'phase' in record:
            word.update(phase=record['phase'], site_kind=record['site_kind'])
    stock_values = mod_stock_values.check(
        words, elf_bytes, elf, firmware=target["firmware"], symbols=symbols, read_stock=read_word,
        components=[*libraries, *items])
    inits = mod.boot_subscriptions(elf_bytes, object_summaries, 4)
    finis = mod.plan_finis(records, inits) if runtime else None
    return dict(words=words, inits=inits, finis=finis,
                phase_violations=phase_violations, subscribers=subscribers, stock_values=stock_values,
                entry_patches=[(at, data.hex()) for at, data in entry_patches],
                arm_entry_patches=[(at, data.hex()) for at, data in arm_entries.patches],
                arm_entries=dict(reserved=arm_entries.reserved, used=len(arm_entries.entries)))


def plan_link(out, request_file, checked_file, region_file, active_plan, object_plan, menu_plan,
              script_file, discovery_file, symbols_file, sizing_file=None):
    """Choose a link recipe from the checked selection and its object contracts."""
    from decomp.tools.mod_ninja_link import write_link_symbols

    request, checked, region = read(request_file), read(checked_file), read(region_file)
    target, stocks = checked["target"], target_stocks(checked)
    address, size = region["address"], region["size"]
    mode = request["mode"]
    spills = region["spill_regions"]
    check_region(target, stocks, mode, address, size, spills)
    objects = entries(object_plan)
    object_paths = paths(objects)
    facts = [obj["facts"] for obj in objects]
    summary = summaries(objects)
    projection = project_request(Request(**request), target)
    items, libraries = selected_items(projection, target, read(active_plan), mode=mode,
                                      target_fields=checked.get("target_fields", {}))
    events = [lib["meta"] for lib in libraries]
    mod.check_lifetime_ownership(summary)
    mod.check_replaced_stock(summary, libraries)
    defined = mod.defined_symbols(summary)
    sizes = {name: fact["sizes"][f".text.{name}"] for _, _, fact in summary
             for name in fact["defined"] if f".text.{name}" in fact["sizes"]}
    symbols = checked["symbols"]
    from decomp.tools import mod_picture_metadata
    try:
        mod_picture_metadata.validate(
            target,
            [(obj["owner"], record) for obj in objects for record in obj["facts"].get("picture_tags", ())],
            stocks, symbols, selected_owners={obj["owner"] for obj in objects},
        )
    except ValueError as error:
        raise mod.ModError(str(error)) from error
    provides = {name: addr for name, addr in filtered_symbols(checked).items()
                if name not in defined and not name.startswith("@") and ":" not in name}
    # An alias names a stock symbol only some firmwares have; it resolves where
    # the mods reference it, and a referenced alias the firmware lacks is refused.
    unresolved = {}
    for lib in libraries:
        for alias, stock in lib["aliases"].items():
            if stock not in symbols:
                unresolved[alias] = (lib["library"], stock)
                continue
            if alias in defined or (alias in provides and provides[alias] != symbols[stock]):
                raise mod.ModError(f"library {lib['library']}: alias {alias} collides with a defined name")
            provides[alias] = symbols[stock]
    needed = {name for obj in objects for name in obj["facts"]["undefined"]}
    for alias in sorted(needed & unresolved.keys() - provides.keys()):
        library, stock = unresolved[alias]
        raise mod.ModError(f"library {library}: alias {alias} names {stock}, which this firmware does not have")
    assignments = {name: addr for name, addr in provides.items() if name in needed}
    runtime = mode == "runtime"
    menu = read(menu_plan)
    records = [dict(kind=hook["kind"], name=hook["name"], mod=obj["owner"])
               for obj in objects for hook in obj["hooks"]]
    mod.check_stock_names(defined, symbols, {r["name"] for r in records if r["kind"] == 4},
                          mod.local_definitions([*libraries, *items]))
    # A corpus boundary does not authorize overwriting a port's stock code.
    in_place = request["in_place"] and not target.get("symbol_map")
    ends = {}
    if not target.get("symbol_map"):
        mod.build.BUILT_SYMBOLS[(target["unit"], str(mod.DECOMP))] = symbols
        ends = mod.build.extents(target["unit"], [(stock["base"], stock["data"]) for stock in stocks])
    overrides = mod.plan_overrides(records, defined, symbols, ends, sizes, mode, in_place)
    # The linker runs in a stage inside the variant directory below this
    # placement, one level below the directory holding these scripts.
    placement = Path(script_file).parent

    spell = ScriptSpelling(placement, 2)

    moved = [(row["name"], row["stock"], row["object"])
             for row in overrides if row["placement"] == "in-place"]
    # The provisional script is linked only to measure a spill. Keep it as
    # an inspection artifact as well for any in-place placement.
    discovery = None
    if moved or spills:
        discovery = mod.linker_script(address, size, object_paths, assignments, runtime=runtime,
                                      spill_regions=spills, fit=False, events=events, facts=facts,
                                      naming=spell, **menu)
    script = mod.linker_script(address, size, object_paths, assignments, moved, runtime=runtime,
                               spill_regions=spills, events=events, facts=facts, naming=spell,
                               image=mode == "image", **menu)
    for override in overrides:
        override["object"] = str(override["object"])
    write_if_changed(script_file, script)
    write_if_changed(discovery_file, discovery or "")
    if sizing_file is not None:
        # Ask ld for the three measurements instead of parsing all symbols
        # and allocated section data from this provisional ELF.
        write_if_changed(sizing_file, discovery + """
SECTIONS { .x70mod.sizing 0 (INFO) : {
    LONG(__x70mod_region_end);
    LONG(__x70mod_spill_bss_bytes);
    LONG(__x70mod_spill_shared_bytes);
} }
""")
    write_link_symbols(symbols_file, assignments)
    write(out, dict(records=records, overrides=overrides, events=events))


def size_spill(out, plan_file, region_file, object_plan, menu_plan, discovery, link_map, script_file):
    """Place only enough zero storage to fit, using the native sizing link."""
    from elftools.elf.elffile import ELFFile

    plan, region, menu = map(read, (plan_file, region_file, menu_plan))
    objects = entries(object_plan)
    address, size = region["address"], region["size"]
    with discovery.open("rb") as stream:
        elf = ELFFile(stream)
        section = elf.get_section_by_name(".x70mod.sizing")
        if (not elf.little_endian or elf.elfclass != 32 or section is None
                or section["sh_flags"] & 2 or section["sh_size"] != 12):
            raise mod.ModError("Sizing link did not emit three ARM32 spill measurements")
        end, spilled_bss, spilled_shared = struct.unpack("<3I", section.data())
    need = None if region.get("spill_policy") == "full" else max(
        0, end + spilled_bss + spilled_shared - (address + size) + mod.SPILL_MARGIN)
    kept = retained_sections(link_map)
    placement = Path(script_file).parent

    spell = ScriptSpelling(placement, 2)

    # The sizing link's script spelled its inputs the same way, so the map's
    # retained-section keys are these names.
    sections = [dict(object=str(obj["object"]), **section)
                for obj in objects for section in obj["facts"]["zero_storage_sections"]
                if section["section"] != mod.INIT_STACK_SECTION
                and (spell(obj["object"]), section["section"]) in kept]
    moved = [(row["name"], row["stock"], Path(row["object"]))
             for row in plan["overrides"]
             if row["placement"] == "in-place"]
    script = mod.linker_script(
        address, size, paths(objects), {}, moved,
        spill_regions=region["spill_regions"], spill_sections=sections,
        spill_need=need,
        facts=[obj["facts"] for obj in objects],
        events=plan.get("events", []), naming=spell, image=True, **menu)
    write_if_changed(script_file, script)
    write(out, dict(need=need))


def check_linked_declarations(data, elf, objects, plan):
    """Check that the linked hooks and override placements match the plan."""
    mod.check_stock_choice_persistence(data, linked=elf)
    try:
        mod_core1_code.check(data)
    except ValueError as error:
        raise mod.ModError(str(error)) from error
    final_records = linked_records(elf, objects)
    if plan["records"] != [{key: row[key] for key in ("kind", "name", "mod")} for row in final_records]:
        raise mod.ModError("linked hook records differ from the compiler facts")
    overrides = plan["overrides"]
    moved = []
    for override in overrides:
        name, stock, size = (override[key] for key in ("name", "stock", "size"))
        if override["placement"] == "in-place":
            section = elf["sections"].get(f".text.{name}")
            if section is None or section["address"] != stock or section["size"] != size:
                raise mod.ModError(f"pass 2 did not place {name} at 0x{stock:08x} with {size} bytes")
            moved.append((name, stock))
        override["address"] = elf["symbols"][name]["value"]
    return overrides, moved, final_records


def check_runtime_link(out, request_file, checked_file, region_file, active_plan, object_plan,
                       plan_file, raw_elf, diagnostics, elf_file, resource_generated=None):
    """Check whether the runtime image needs another link with a larger table."""
    from decomp.tools.mod_ninja_link import placement_refusal

    if refusal := placement_refusal(diagnostics):
        write_if_changed(elf_file, b"")
        write(out, dict(overflow=refusal))
        return
    request, checked, region = map(read, (request_file, checked_file, region_file))
    objects = entries(object_plan)
    data = raw_elf.read_bytes()
    elf = mod.read_elf(data)
    overrides, moved, records = check_linked_declarations(data, elf, objects, read(plan_file))
    target, stocks = checked["target"], target_stocks(checked)
    projection = project_request(Request(**request), target)
    items, libraries = selected_items(projection, target, read(active_plan), mode="runtime",
                                      target_fields=checked.get("target_fields", {}))
    patch_plan = checked_patch_plan(
        data, elf, records, overrides, objects, target, stocks, checked["symbols"], items, libraries,
        runtime=True, standalone=not request.get("target_required_mods", True),
        resource_generated=resource_generated)
    patches = [(at, bytes.fromhex(code)) for at, code in
               (*patch_plan["entry_patches"], *patch_plan["arm_entry_patches"])]
    data = mod.patch_elf_many(data, [*patches, *mod.canonical_call_patches(elf, records)])
    result = dict(overrides=overrides, moved=moved, runtime_plan=patch_plan)
    capacity = region["words_capacity"]
    while capacity < len(patch_plan["words"]):
        capacity *= 2
    if capacity != region["words_capacity"]:
        result["required_words_capacity"] = capacity
    write_if_changed(elf_file, data)
    write(out, result)


def verify(out, request_file, checked_file, region_file, object_plan, linked_file,
           elf_file, map_file, script_file, discovery_file, estimate_file,
           selection_file, asset_plan, menu_plan, metadata_file, verified_tree,
           extension_images=None, inventory_plan=None, stack_report=None):
    from decomp.tools import mod_availability
    from decomp.tools import mod_footprint
    from decomp.tools import mod_layout
    from decomp.tools import mod_memory_plan
    from decomp.tools import mod_menu_manifest
    from decomp.tools import stock_fields
    from decomp.tools import mod_ninja_menu
    from decomp.tools.ninja_artifacts import replace_verified_tree

    request, checked, region, linked, selection = map(
        read, (request_file, checked_file, region_file, linked_file, selection_file))
    target, stocks = checked["target"], target_stocks(checked)
    candidate = target.get('candidate_region')
    prefix = 'candidate-' if candidate else ''
    mode = request["mode"]
    build_mode = request.get("build_mode", "release")
    mode_flags = mod.compiler_mode_flags(build_mode, "arm32")
    address, size = region["address"], region["size"]
    objects = entries(object_plan)
    object_paths = paths(objects)
    defined = mod.defined_symbols(summaries(objects))
    projection = project_request(Request(**request), target)
    items, libraries = selected_items(projection, target, selection["active"], mode=mode,
                                      target_fields=checked.get("target_fields", {}))
    verify_packages(items, libraries, objects, checked)
    report = mod_availability.availability_report(
        projection.items, selection["disabled"], selection["evidence"], selection["hooks"], mod)
    source_digests = {entry["name"]: entry["sources"] for entry in report}
    attach_asset_metadata(read(asset_plan), [*items, *libraries])
    data = elf_file.read_bytes()
    elf = mod.read_elf(data)
    metadata = read(metadata_file)
    runtime = mode == "runtime"
    if runtime:
        if "required_words_capacity" in linked:
            raise mod.ModError("Cannot verify a runtime link that needs a larger words table")
        overrides, moved = linked["overrides"], linked["moved"]
        plan = linked["runtime_plan"]
        patches = []
    else:
        overrides, moved, records = check_linked_declarations(data, elf, objects, linked)
        plan = checked_patch_plan(
            data, elf, records, overrides, objects, target, stocks, checked["symbols"], items, libraries,
            resource_generated=Path(metadata["resources"]) if metadata["resources"] else None)
        patches = mod.canonical_call_patches(elf, records)
        linked_patches = [*plan["entry_patches"], *plan["arm_entry_patches"]]
        if linked_patches:
            data = mod.patch_elf_many(data, [(at, bytes.fromhex(code)) for at, code in linked_patches])
            elf = mod.read_elf(data)
    memory_plan = mod_memory_plan.plan_image(
        data, target, {name: symbol["value"] for name, symbol in elf["symbols"].items()})
    if memory_plan is not None:
        if refusal := mod_memory_plan.check(memory_plan):
            raise mod.ModError(refusal)
        data = mod.patch_elf_many(data, mod_memory_plan.bind(memory_plan))
        elf = mod.read_elf(data)
    words, inits, finis = plan["words"], plan["inits"], plan["finis"]
    ranges = [(address, size, region["entry"])]
    for spill in region["spill_regions"]:
        ranges.append((spill["address"], spill["size"], spill))
    payload, contents, extra_regions = b"", [], []
    for base, _, image, sections_in_region, entry in mod.region_images(
            elf, ranges, [name for name, _ in moved]):
        if base == address:
            payload, contents = image, sections_in_region
        else:
            extra_regions.append((base, image, sections_in_region, entry))
    runtime_block = None
    with_inits = any(obj["owner"] == mod.INIT_MOD for obj in objects)
    if candidate and (with_inits or overrides or len(words) != 1 or words[0]['kind'] != 'word'
            or any(section['name'] in ('.bss', '.x70mod.shared') and section['size'] for section in contents)):
        raise mod.ModError('candidate build requires one data word, no init/override/BSS/shared state')
    init_offsets = None
    if runtime:
        payload, fini_patches, init_offsets = mod.fini_layout(elf, address, payload, finis)
        patches.extend(fini_patches)
        payload, runtime_patches, runtime_block = mod.runtime_layout(
            elf, address, payload, words, region["nonce"], inits, init_offsets, region["words_capacity"], finis)
        runtime_block["teardown_version"] = mod.teardown_version([*libraries, *items], inits)
        patches.extend(runtime_patches)
    data = mod.patch_elf_many(data, patches)
    if runtime:
        runtime_block["elf_sha256"] = mod.sha256(data)
    images = {stock["name"]: bytearray(stock["data"]) for stock in stocks}

    def write_stock(at, code):
        unit = next(stock for stock in stocks if stock["base"] <= at
                    and at + len(code) <= stock["base"] + len(stock["data"]))
        offset = at - unit["base"]
        images[unit["name"]][offset:offset + len(code)] = code

    for name, at in moved:
        write_stock(at, elf["sections"][f".text.{name}"]["data"])
    for word in words:
        write_stock(word["address"], struct.pack("<I", word["new"]))
    sections = {}
    region_name = f"{prefix}region-{address:08x}.bin"
    scripts = {prefix + 'mods.ld': script_file.read_text()}
    link_info = dict(passes=1, final="pass 1: everything in the region", script=prefix + 'mods.ld')
    if moved:
        scripts["mods-pass1.ld"] = discovery_file.read_text()
        link_info = dict(passes=2, final="pass 2: in-place overrides linked at their stock addresses, the rest in the region",
                         script="mods.ld", pass1_script="mods-pass1.ld")
    if (spill_need := read(estimate_file).get("need")) is not None:
        link_info["spill_need"] = spill_need
    with tempfile.TemporaryDirectory(dir=out.parent) as temporary:
        stage = Path(temporary)
        for stock in stocks:
            image = images[stock["name"]]
            changed = image != stock["data"]
            name = stock["file"] if changed and not candidate else None
            if name is not None:
                (stage / name).write_bytes(image)
            sections[stock["name"]] = dict(address=stock["base"], size=len(image), file=name,
                                          sha256=mod.sha256(image), changed=changed)
        if payload:
            (stage / region_name).write_bytes(payload)
        extra_region_entries = []
        for base, image, sections_in_region, entry in extra_regions:
            filename = f"region-{base:08x}.bin"
            (stage / filename).write_bytes(image)
            extra_region_entries.append(dict(
                name=entry["name"], address=f"0x{base:08x}", size=len(image), file=filename,
                sha256=mod.sha256(image), contents=[section["name"] for section in sections_in_region],
                sections=sections_in_region, initialization=entry["initialization"],
                status=entry["status"], io_policy=entry["io_policy"],
            ))
        (stage / (prefix + 'mods.elf')).write_bytes(data)
        for name, text in scripts.items():
            (stage / name).write_text((f"/* {candidate['status']} */\n" if candidate else '') + text)
        # The map names each object as the link script spelled it.
        spelled = [(owner, ScriptSpelling(Path(script_file).parent, 2)(path))
                   for owner, path in object_paths]
        footprint = mod_footprint.footprint(map_file.read_text(), spelled, data)
        if target["firmware"] in release_bodies():
            selection = json.loads((mod.ROOT / RELEASE_SELECTION_FILE).read_text())["mods"]
            large = mod_footprint.release_resident(footprint.large, [item["name"] for item in items], selection)
            problems = mod_footprint.resident_problems(large, mod_footprint.resident_allowances(
                (mod.ROOT / mod_footprint.RESIDENT_RATCHET).read_text()))
            if problems:
                raise mod.ModError("\n".join(problems))
        (stage / (prefix + 'footprint.json')).write_text(json.dumps(mod_footprint.as_json(footprint), indent=1) + "\n")
        (stage / (prefix + 'placements.json')).write_text(
            json.dumps(mod_footprint.placements_json(footprint), separators=(",", ":")) + "\n")
        if stack_report:
            (stage / (prefix + 'stack-budget.json')).write_bytes(stack_report.read_bytes())
        if memory_plan is not None:
            if refusal := mod_memory_plan.check_image(data, memory_plan):
                raise mod.ModError(refusal)
            (stage / (prefix + 'memory-plan.json')).write_text(
                json.dumps(memory_plan.as_json(), indent=1) + "\n")
        defaults = (mod.mod_default_flags() if request.get('default_flags') is None
                    else ' '.join(request['default_flags']))
        mod_entries = [dict(name=item["name"],
                            directory=os.path.relpath(Path(item["directory"]).resolve(), mod.ROOT),
                            description=item["meta"].get("description", ""),
                            sources={relative: source_digests[item["name"]][relative] for relative in (
                                str(source.relative_to(item["directory"]))
                                for source in mod.mode_sources(item, build_mode))},
                            flags=" ".join(f"{mod.matching_flags()} {defaults} "
                                           f"{mod.architecture_flags(item, 'arm32')} {mode_flags}".split()),
                            allow_raw=item["allow_raw"],
                            library_closure=[lib.removeprefix(mod.LIB_PREFIX) for lib in item["lib_includes"]],
                            **({"libs": item["libs"]} if item["libs"] else {}),
                            **({"assets": item["assets"]} if item.get("assets") else {})) for item in items]
        lib_entries = [dict(name=lib["library"], sources=source_hashes(lib, mod.mode_sources(lib, build_mode)),
                            aliases=lib["aliases"], libs=lib["libs"],
                            local_symbols=lib["meta"].get("local_symbols", []),
                            **({"boot_files": lib["boot_files"]} if lib.get("boot_files") else {}),
                            **({"assets": lib["assets"]} if lib.get("assets") else {})) for lib in libraries]
        region_entry = region["entry"] or {}
        selection_fields = projection.manifest_fields(mod_entries, report)
        manifest = mod.manifest(
            target, mode, selection_fields.pop("mods"), address, size, len(payload),
            dict(file=region_name, sha256=mod.sha256(payload)), contents, words, overrides, sections,
            mod.manifest_symbols(elf, defined), link_info, alignment=max(
                [32] + [elf["sections"][entry["name"]]["alignment"] for entry in contents]),
            status=region_entry.get("status"), region_name=region_entry.get("name"),
            runtime=runtime_block, inits=inits if with_inits else None, finis=finis, libs=lib_entries,
            extra_regions=extra_region_entries)
        manifest["phase_violations"] = plan["phase_violations"]
        manifest["stock_values"] = plan["stock_values"]
        manifest["subscribers"] = [
            dict(item, address=f"0x{item['address']:08x}", subscriber=f"0x{item['subscriber']:08x}")
            for item in plan["subscribers"]
        ]
        required, errors = mod_layout.requirements([*libraries, *items], checked["fields"])
        if errors:
            raise mod.ModError("\n".join(errors))
        stock_errors = stock_fields.check(
            data, footprint.placements, target["firmware"],
            stock_fields.body_owners(target.get("name"), target["firmware"], items, libraries),
            stock_fields.layout_field_offsets(checked["fields"]),
            {alias: stock for lib in libraries for alias, stock in lib["aliases"].items()})
        if stock_errors:
            raise mod.ModError("\n".join(stock_errors))
        manifest.update(selection_fields, build_mode=build_mode,
                        target_layout=dict(checked["layout"], required_fields=required, errors=errors))
        if candidate:
            manifest.pop('availability', None)
            manifest.update(mode='candidate', status=candidate['status'], candidate_region=candidate,
                            ready_for_hardware=False, live_safe=False)
            manifest['live_safe_reasons'].append(candidate['status'])
            for artifact in [*manifest['regions'], *manifest['words']]:
                artifact['status'] = candidate['status']
            (stage / 'candidate-README.txt').write_text(candidate['status'] + '\n'
                'Every candidate-* artifact is static review output. Region occupancy, cache publication\n'
                'and full-boot lifetime are unconfirmed. No stock image or installer input is emitted.\n')
        if stock_symbol_map := checked.get("stock_symbol_map"):
            manifest["stock_symbol_map"] = stock_symbol_map
        if catalog_report := metadata["catalog"]:
            manifest["native_catalog"] = read(catalog_report)
        if menu := read(menu_plan):
            roots = Path(metadata["menu_roots"]) if metadata["menu_roots"] else None
            manifest.update(mod_ninja_menu.verified_metadata(
                data, defined, menu, elf["symbols"], target["firmware"], stage, roots))
        menu_manifest = mod_menu_manifest.inspect(stage, manifest, data)
        menu_bytes = (json.dumps(menu_manifest, indent=2) + "\n").encode()
        menu_name = prefix + 'menu-manifest.json'
        (stage / menu_name).write_bytes(menu_bytes)
        manifest["menu_manifest"] = dict(file=menu_name, sha256=mod.sha256(menu_bytes))
        if runtime:
            from decomp.tools import runtime_artifact

            runtime_artifact.prepare(stage, manifest)
        if candidate:
            manifest['artifacts'] = [dict(file=path.name, status=candidate['status'],
                                         sha256=mod.sha256(path.read_bytes())) for path in sorted(stage.iterdir())]
        if extension_images:
            # Loadable extensions linked against this mods.elf (lib/extension/DESIGN.md).
            # The pack hashes the installed region, after the runtime layout
            # and fini patches, because that is what the loader reads back.
            from decomp.tools import mod_extension

            images = {identifier: Path(path).read_bytes()
                      for identifier, path in read(extension_images)}
            # The linker script declares the region start locally in the entry
            # expression; the linked region base is the same address.
            start = elf["symbols"].get("__x70mod_region_start", {}).get("value", address)
            end = elf["symbols"]["__x70mod_rodata_end"]["value"]
            if not address <= start <= end <= address + len(payload):
                raise mod.ModError("extension resident CRC range is outside the region payload")
            pack_bytes = mod_extension.pack(
                images, zlib.crc32(payload[start - address:end - address]), end - start)
            pack_name = prefix + "extensions.bin"
            (stage / pack_name).write_bytes(pack_bytes)
            manifest["extensions"] = dict(file=pack_name, sha256=mod.sha256(pack_bytes))
        if inventory_plan:
            import shlex

            inputs = set()
            for receipt in read(inventory_plan):
                # The compile edge emits one normalized Make rule per object.
                rule = shlex.split(Path(receipt).read_text())
                if len(rule) < 2 or not rule[0].endswith(":"):
                    raise ValueError(f"Invalid compiler input receipt: {receipt}")
                inputs.update(path.replace("$$", "$") for path in rule[1:])
            generated = set(metadata["generated"])

            def provenance(path):
                """Name a compiler input relative to the checkout when it is inside it."""
                candidate = Path(path)
                return (candidate.relative_to(mod.ROOT).as_posix()
                        if candidate.is_absolute() and candidate.is_relative_to(mod.ROOT) else os.fspath(path))

            (stage / "source-inputs.json").write_text(json.dumps({
                "archives": [provenance(path) for path in metadata["archives"]],
                "sources": [provenance(path) for path in sorted(inputs - generated)],
                "generated": [provenance(path) for path in sorted(inputs & generated)],
            }) + "\n")
        (stage / (prefix + 'manifest.json')).write_text(json.dumps(manifest, indent=2) + "\n")
        files = sorted(file.name for file in stage.iterdir())
        replace_verified_tree(stage, verified_tree)
        write(out, files)


RELEASE_BODIES_FILE = "tools/release/bodies.json"
RELEASE_SELECTION_FILE = "decomp/mods/fujimod.json"


def release_bodies():
    """Firmware ids FujiMod releases ship for; their images hold the resident-buffer ratchet."""
    return {body["firmware"] for body in json.loads((mod.ROOT / RELEASE_BODIES_FILE).read_text())["bodies"]}


def shared_lint(out, kind, name):
    """Refuse firmware addresses in a shared library or shared mod (mod.lint_shared_library)."""
    problems = mod.lint_shared_library(mod.load_lib(str(name)) if str(kind) == "lib" else mod.load_mod(str(name)))
    if problems:
        raise ValueError("\n".join(problems))
    out.parent.mkdir(parents=True, exist_ok=True)
    out.touch()


def main():
    command, *arguments = sys.argv[1:]
    actions = dict(target=read_target, declare=declare, runner=plan_runner, decide=decide,
                   verify=verify)
    actions.update({"plan-link": plan_link, "size-spill": size_spill, "check-runtime-link": check_runtime_link})
    actions.update({"plan-probe": plan_probe, "read-probe-gc": read_probe_gc})
    actions.update({"reject-assets": reject_assets, "inspect-incomplete": inspect_incomplete})
    actions["plan-menu"] = plan_menu
    actions["shared-lint"] = shared_lint
    actions["stack-budget"] = stack_budget
    # Optional trailing paths arrive as empty strings when an edge has none.
    # Path('') is '.' and is truthy, so an absent optional path must stay absent.
    argv = [Path(arg) if arg else None for arg in arguments]
    try:
        actions[command](*argv)
    except (OSError, ValueError, mod.ModError, subprocess.CalledProcessError) as error:
        sys.exit(f"ARM32 Ninja {command}: {error}")


if __name__ == "__main__":
    main()
