#!/usr/bin/env python3
"""Select one permanent image-resource arena and its checked relocations."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[4]

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
from tools import firmware_registry as registry
from tools import function_bounds
from tools import function_peers
from tools.bringup.firmware_batches import latest_exr2
from tools.bringup.locators import memory_map
from tools.bringup.locators.corpus import Corpus
from tools import stock_facts


LIBRARY = Path(__file__).resolve().parent
TARGETS = ROOT / "decomp/mods/targets"
PHASE = "FM_PHASE_MAIN"


class FixedMemoryError(StockInputError):
    pass


def _number(value):
    if isinstance(value, int):
        return value
    return int(value, 0)


def _target(firmware_id):
    path = TARGETS / f"{firmware_id}.json"
    if not path.is_file():
        raise FixedMemoryError(f"{firmware_id}: no checked mod target")
    target = json.loads(path.read_text())
    entry = registry.load(firmware_id)
    if target.get("firmware") != firmware_id or target.get("firmware_sha256") != entry["source"]["sha256"]:
        raise FixedMemoryError(f"{firmware_id}: mod target identity differs")
    return target, entry


def _symbol_bases(target, name):
    """The reviewed X70 and selected-image addresses of a mapped data symbol."""
    if not target.get("symbol_map"):
        from decomp.tools import build
        address = build.read_symbols("app")[name]
        return address, address
    path = stock_facts.target_file(target, "symbol_map")
    document = json.loads(path.read_text())
    row = document.get("facts", {}).get("mod_symbols", {}).get("value", {}).get("symbols", {}).get(name)
    if not isinstance(row, dict) or "reference_address" not in row or "address" not in row:
        raise FixedMemoryError(f"{target.get('firmware')}: {name} has no checked two-image base")
    return _number(row["reference_address"]), _number(row["address"])


def _regions(target):
    rows = target.get("regions")
    if rows is None:
        rows = [target["region"]] if target.get("region") else []
    result = []
    for row in [*rows, *target.get("spill_regions", [])]:
        if not isinstance(row, dict):
            raise FixedMemoryError("mod region is not an object")
        start, size = _number(row.get("address")), _number(row.get("size"))
        if start < 0 or size <= 0 or start + size > 0x100000000:
            raise FixedMemoryError("mod region escapes the A32 address space")
        result.append((start, start + size, row.get("name")))
    return result


def _span(reservation):
    exclusion = reservation.get("exclusion")
    if exclusion:
        return _number(exclusion[0]), _number(exclusion[1])
    start = _number(reservation["physical_address"])
    return start, start + _number(reservation["size"])


def _client_spans(client):
    return tuple(sorted(_span(row) for row in client["reservations"] if row["size"]))


def _intersects(left, right):
    return left[0] < right[1] and right[0] < left[1]


def _overlaps_any(span, spans):
    return any(_intersects(span, item[:2]) for item in spans)


def _merged(spans):
    return [tuple(row) for row in memory_map.merge(spans)]


def _uniform_runs(reservations):
    slots = sorted((row for row in reservations if row["size"]),
                   key=lambda row: _number(row["physical_address"]))
    runs = []
    current = []
    for slot in slots:
        start, end = _span(slot)
        if (current and start == _number(current[-1]["physical_address"]) + _number(current[-1]["size"])
                and _number(slot["size"]) == _number(current[-1]["size"])):
            current.append(slot)
        else:
            if current:
                runs.append(current)
            current = [slot]
    if current:
        runs.append(current)
    return runs


def _arena_group(recording):
    mode = next((row for row in recording["modes"] if row["mode"] == 0), None)
    if mode is None:
        raise FixedMemoryError("mode 0 recording layout is absent")
    candidates = []
    for client in mode["clients"]:
        if not client.get("canonical") or client["shared_bucket"] != 0 or not client["count"]:
            continue
        runs = _uniform_runs(client["reservations"])
        if not runs:
            continue
        run = max(runs, key=lambda rows: (len(rows), sum(_number(row["size"]) for row in rows)))
        candidates.append((len(run), sum(_number(row["size"]) for row in run), -client["group"], client))
    if not candidates:
        raise FixedMemoryError("no canonical bucket-0 arena group in mode 0")
    _, _, _, client = max(candidates)
    return mode, client


def _preferred_run(group, request_bytes, blockers, preferred):
    """The hand-authored slot run for one firmware, checked like a generic one."""
    slots = [row for row in group["reservations"] if row["size"]]
    by_slot = {_number(row["slot"]): row for row in slots}
    chosen = []
    for slot in preferred:
        row = by_slot.get(slot)
        if row is None:
            raise FixedMemoryError(f"preferred slot {slot} is absent from the arena group")
        chosen.append(row)
    start = _number(chosen[0]["physical_address"])
    finish = _number(chosen[-1]["physical_address"]) + _number(chosen[-1]["size"])
    if sum(_number(row["size"]) for row in chosen) < request_bytes:
        raise FixedMemoryError("preferred arena slots do not cover the requested bytes")
    if any(_number(row["physical_address"]) + _number(row["size"])
           != _number(chosen[index + 1]["physical_address"])
           for index, row in enumerate(chosen[:-1])):
        raise FixedMemoryError("preferred arena slots are not one contiguous run")
    if _overlaps_any((start, finish), blockers):
        raise FixedMemoryError("preferred arena slots overlap a fixed reservation or mod region")
    return [(len(chosen), -start, chosen, start, finish)]


def _slot_preferences(request, firmware_id):
    preferences = request.get("slots")
    if preferences is None:
        return None
    if not isinstance(preferences, dict):
        raise FixedMemoryError("fixed-memory request slots must be an object")
    preferred = preferences.get(firmware_id)
    if preferred is None:
        return None
    if (not isinstance(preferred, list) or not preferred
            or any(type(slot) is not int or slot <= 0 for slot in preferred)):
        raise FixedMemoryError("preferred arena slots are not positive integers")
    if any(later <= earlier for earlier, later in zip(preferred, preferred[1:])):
        raise FixedMemoryError("preferred arena slots are not strictly ascending")
    return preferred


def _policy(request):
    if (request.get("schema") != 1 or type(request.get("bytes")) is not int
            or request["bytes"] <= 0):
        raise FixedMemoryError("fixed-memory request policy is invalid")
    return request["bytes"]


def _slot_runs(group, request_bytes, blockers, preferred=None):
    if preferred is not None:
        return _preferred_run(group, request_bytes, blockers, preferred)
    slots = sorted((row for row in group["reservations"] if row["size"]),
                   key=lambda row: _number(row["physical_address"]))
    runs = []
    for first in range(len(slots)):
        total, run = 0, []
        for slot in slots[first:]:
            if run:
                previous = run[-1]
                if _number(slot["physical_address"]) != \
                        _number(previous["physical_address"]) + _number(previous["size"]):
                    break
            run.append(slot)
            total += _number(slot["size"])
            if total >= request_bytes:
                start = _number(run[0]["physical_address"])
                end = _number(run[-1]["physical_address"]) + _number(run[-1]["size"])
                if not _overlaps_any((start, end), blockers):
                    runs.append((len(run), -start, run, start, end))
                break
    if not runs:
        raise FixedMemoryError("no contiguous arena slot run satisfies the request and exclusions")
    return sorted(runs, key=lambda row: (row[0], -row[3]))


def _literal_occurrences(corpus, value):
    needle = struct.pack("<I", value)
    places = []
    for unit in registry.unit_names(corpus.entry):
        view = corpus.in_unit(unit)
        for base, raw in view.regions:
            offset = raw.find(needle)
            while offset >= 0:
                places.append((unit, base + offset))
                offset = raw.find(needle, offset + 4)
    return places


def _relocation_candidate(mode, client, other_claims, blockers, dram_size):
    reservations = [row for row in client["reservations"] if row["size"]]
    if len(reservations) != 1:
        raise FixedMemoryError(f"mode {mode['mode']} group {client['group']} has {len(reservations)} slots")
    slot = reservations[0]
    size = _number(slot["size"])
    if size <= 0:
        raise FixedMemoryError("relocated client has no size")
    free = memory_map.complement(mode["union"], dram_size, minimum=1, alignment=0x1000)
    claims = _merged(other_claims)
    choices = []
    for gap in free:
        for lo, hi in claims:
            start = max(_number(gap["address"]), lo)
            end = min(_number(gap["address"]) + _number(gap["size"]), hi)
            start = (start + 0xfff) & ~0xfff
            while start + size <= end:
                clash = next((item for item in blockers
                              if _intersects((start, start + size), item[:2])), None)
                if clash is None:
                    choices.append(start)
                    break
                start = (clash[1] + 0xfff) & ~0xfff
    if not choices:
        raise FixedMemoryError(f"mode {mode['mode']} group {client['group']} has no free 4 KiB-aligned range")
    address = max(choices)
    if address > 0x100000000 - size:
        raise FixedMemoryError("relocation escapes the A32 address space")
    return slot, address


def _mode_has_arena_group(mode, arena_spans):
    return any(set(_client_spans(client)) == set(arena_spans) for client in mode["clients"] if client["count"])


def plan(firmware_id):
    target, entry = _target(firmware_id)
    request = json.loads((LIBRARY / "request.json").read_text())
    request_bytes = _policy(request)
    corpus = Corpus(firmware_id)
    layout = memory_map.locate(corpus)
    recording = layout["recording"]
    mode_zero, arena = _arena_group(recording)
    if arena["shared_bucket"] != 0:
        raise FixedMemoryError("arena group has a nonzero bucket")
    arena_spans = _client_spans(arena)
    descriptor_base = min(client["entries_address"] for mode in recording["modes"]
                          for client in mode["clients"] if client["entries_address"])
    x70_descriptor_base, symbol_base = _symbol_bases(target, "record_object_slot_descriptors")
    if symbol_base != descriptor_base:
        raise FixedMemoryError("record_object_slot_descriptors differs from the recording descriptor base")
    x70 = Corpus("x70-110")
    fixed = [(row["address"], row["address"] + row["size"], row["name"])
             for row in layout["fixed_reservations"] if row["size"]]
    blockers = [*fixed, *_regions(target), *((row["address"], row["address"] + row["size"])
                                             for row in mode_zero["outside_reservations"])]
    refusal = None
    slots = physical = end = relocations = None
    preferred = _slot_preferences(request, firmware_id)
    # Check the adjacent loan window against the same exclusions and
    # cross-mode relocations. It never contributes to permanent capacity.
    loan = _slot_preferences({"slots": request.get("loan_slots", {})}, firmware_id)
    if loan:
        if not preferred or loan[-1] >= preferred[0]:
            raise FixedMemoryError("loan slots must precede a pinned arena")
        _preferred_run(arena, request_bytes, blockers, preferred)
        preferred = loan + preferred
    for _, _, candidate_slots, start, finish in _slot_runs(
            arena, request_bytes, blockers, preferred):
        run_span = (start, finish)
        overlapping = []
        try:
            for mode in recording["modes"]:
                for client in mode["clients"]:
                    spans = _client_spans(client)
                    if not spans or set(spans) == set(arena_spans):
                        continue
                    if not any(_intersects(span, run_span) for span in spans):
                        continue
                    if (client["semaphore"] == arena["semaphore"] and not client.get("canonical")
                            and spans != arena_spans):
                        raise FixedMemoryError(
                            f"noncanonical group {client['group']} in mode {mode['mode']} "
                            "shares the arena handle")
                    overlapping.append((mode, client))

            candidate_relocations = []
            taken = {}
            for mode, client in overlapping:
                if _mode_has_arena_group(mode, arena_spans):
                    raise FixedMemoryError(f"mode {mode['mode']} group {client['group']} cannot be relocated")
                other_claims = [(row[0], row[1]) for other in recording["modes"]
                                if other["mode"] != mode["mode"]
                                for item in other["clients"] for row in _client_spans(item)]
                used = taken.setdefault(mode["mode"], [])
                slot, replacement = _relocation_candidate(
                    mode, client, other_claims,
                    [*fixed, *_regions(target), run_span, *used], layout["dram_size"])
                used.append((replacement, replacement + _number(slot["size"])))
                descriptor = _number(slot["descriptor"])
                word = descriptor + 4
                stock = _number(slot["address"])
                if corpus.words(word, 1)[0] != stock:
                    raise FixedMemoryError(f"descriptor word {word:#x} differs from its checked address")
                literals = _literal_occurrences(corpus, stock)
                if any(address != word for _, address in literals):
                    raise FixedMemoryError(f"descriptor word {word:#x} also appears as a literal")
                offset = word - descriptor_base
                x70_word = x70_descriptor_base + offset
                x70_stock = x70.words(x70_word, 1)[0]
                candidate_relocations.append(dict(
                    mode=mode["mode"], group=client["group"], descriptor=descriptor,
                    word=word, offset=offset, size=_number(slot["size"]), stock=stock,
                    x70_word=x70_word, x70_stock=x70_stock,
                    replacement=replacement, replacement_word=replacement | 0x40000000))
        except FixedMemoryError as error:
            if preferred is not None:
                raise FixedMemoryError(
                    f"preferred arena slots {preferred[0]}..{preferred[-1]} are unusable: {error}") from error
            refusal = error
            continue
        slots, physical, end, relocations = candidate_slots, start, finish, candidate_relocations
        break
    if relocations is None:
        raise refusal or FixedMemoryError("no arena slot run satisfies the recording rules")

    loan_start = physical
    if loan:
        slots = slots[len(loan):]
        physical = _span(slots[0])[0]
    return dict(firmware_id=firmware_id, target=target, entry=entry, layout=layout,
                loan_start=loan_start,
                descriptor_base=descriptor_base, x70_descriptor_base=x70_descriptor_base,
                arena=dict(group=arena["group"], handle=arena["semaphore"],
                           slots=[_number(row["slot"]) - 1 for row in slots],
                           physical=physical, bytes=end - physical, request_bytes=request_bytes),
                relocations=relocations)


def _header(decision):
    arena = decision["arena"]
    return "\n".join([
        f"/* Generated for {decision['firmware_id']}; do not edit. */",
        "#ifndef FM_FIXED_MEMORY_TARGET_GENERATED_H",
        "#define FM_FIXED_MEMORY_TARGET_GENERATED_H",
        "",
        f"#define FM_FIXED_MEMORY_PHYSICAL   0x{arena['physical']:08x}u   /* {decision['firmware_id']} */",
        f"#define FM_FIXED_LOAN_START        0x{decision['loan_start']:08x}u",
        f"#define FM_FIXED_MEMORY_BYTES      0x{arena['bytes']:08x}u",
        "",
        "#endif",
        "",
    ])


def _relocations(decision):
    base = decision["descriptor_base"]
    alias = registry.number(decision["entry"]["cpu"]["uncached_alias"])
    lines = [f"/* Generated for {decision['firmware_id']}; do not edit. */",
             '#include "api.h"', '#include "x70mod.h"', "",
             "extern unsigned char record_object_slot_descriptors[];", ""]
    if not decision["relocations"]:
        lines.append("/* No descriptor relocations. */")
    for row in decision["relocations"]:
        offset = row["word"] - base
        if not 0 <= offset < 0x100000:
            raise FixedMemoryError("descriptor word is outside the checked descriptor pool")
        x70_offset = row["x70_word"] - decision["x70_descriptor_base"]
        if not 0 <= x70_offset < 0x100000:
            raise FixedMemoryError("X70 descriptor word is outside the checked descriptor pool")
        if x70_offset == offset and row["x70_stock"] == row["stock"]:
            lines.append(
                f"FM_HOOK_WORD((unsigned int)record_object_slot_descriptors + 0x{offset:x}u, "
                f"0x{row['replacement'] | alias:08x}u, 0x{row['stock']:08x}u, {PHASE});")
        else:
            lines.append(
                f"FM_HOOK_WORD_AT_TARGET((unsigned int)record_object_slot_descriptors + 0x{x70_offset:x}u, "
                f"(unsigned int)record_object_slot_descriptors + 0x{offset:x}u, "
                f"0x{row['replacement'] | alias:08x}u, 0x{row['x70_stock']:08x}u, "
                f"0x{row['stock']:08x}u, {PHASE});")
    lines.append("")
    return "\n".join(lines)


def _include(inputs, path):
    path = Path(path).resolve()
    if not path.is_relative_to(ROOT) or not path.is_file():
        return
    inputs[str(path.relative_to(ROOT))] = hashlib.sha256(path.read_bytes()).hexdigest()


def _inputs(decision):
    entry = decision["entry"]
    inputs = {}
    for path in (
        LIBRARY / "request.json", TARGETS / f"{decision['firmware_id']}.json",
        ROOT / "tools/bringup/locators/memory_map.py",
        ROOT / "tools/bringup/locators/record_slot_descriptors.py",
        ROOT / "tools/bringup/locators/corpus.py",
        ROOT / "tools/bringup/locators/firmware_image.py",
        ROOT / "tools/bringup/locators/instruction_contract.py",
        ROOT / "tools/firmware_registry.py", ROOT / "tools/corpus.py",
        ROOT / "tools/firmware_bytes.py", ROOT / "tools/sd_boot/locate.py",
        registry.source_path(entry), stock_facts.firmware_file(entry, "facts.json"),
    ):
        _include(inputs, path)
    for unit in registry.unit_names(entry):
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
    return inputs


def generate(out, firmware_id):
    decision = plan(firmware_id)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    (out / "fixed_memory_target.generated.h").write_text(_header(decision))
    (out / "fixed_memory_relocations.generated.c").write_text(_relocations(decision))
    return _inputs(decision)


def _report(firmware_id):
    try:
        decision = plan(firmware_id)
    except (FixedMemoryError, ValueError, KeyError, IndexError, OSError,
            registry.RegistryError) as error:
        return f"{firmware_id} refused: {error}"
    arena = decision["arena"]
    moves = ", ".join(
        f"mode {row['mode']} group {row['group']} {row['word']:#x}->{row['replacement']:#x}"
        for row in decision["relocations"]) or "none"
    return (f"{firmware_id} planned: group {arena['group']} slots "
            f"{arena['slots'][0]}..{arena['slots'][-1]} "
            f"{arena['physical']:#x}+{arena['bytes']:#x}; relocations {moves}")


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path)
    parser.add_argument("--target")
    parser.add_argument("--inputs", type=Path)
    parser.add_argument("--all-exr2", action="store_true")
    args = parser.parse_args(argv)
    if args.all_exr2:
        for firmware_id in latest_exr2():
            print(_report(firmware_id))
        return 0
    if not args.target:
        parser.error("--target or --all-exr2 is required")
    target_path = Path(args.target)
    if target_path.suffix == ".json" and target_path.is_file():
        target_document = json.loads(target_path.read_text())
        firmware_id = target_document.get("firmware")
    else:
        firmware_id = args.target
    if not firmware_id:
        parser.error("--target does not name a firmware")
    out = args.out or (LIBRARY / "out" / firmware_id)
    try:
        inputs = generate(out, firmware_id)
    except FixedMemoryError as error:
        sys.stderr.write(json.dumps(dict(kind="target-input", message=str(error))))
        return 78
    if args.inputs:
        args.inputs.write_text(json.dumps(inputs, sort_keys=True, indent=2) + "\n")
    print(f"wrote {out} for {firmware_id}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
