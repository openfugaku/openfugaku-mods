"""Planned memory: place every declared spare-memory buffer at build time.

Each borrowing site declares its buffer with FM_MEMORY_PLAN
(decomp/mods/lib/memory/include/fm_memory_plan.h): class, the phases it
is held in, the setting that makes it exist, its largest size. The records
land in `.x70mod.memory_plan`, a section the link keeps and never loads.

`plan` gives every buffer one address inside the body's spare ranges, less the
linked image (its region and spill span, as lib/memory/exr2/provider.c skips
them). Two buffers may share bytes only when they are never held together: no
phase in common, or settings that exclude each other. A buffer that has no
room is placed where it overlaps the fewest buffers held with it, and each
overlap becomes a refused combination of settings. Required buffers never
overlap anything held with them.

`check` refuses an image in which any combination of settings needs a buffer
that has no room, whatever its class. `bind` writes the addresses into the
linked image (struct fm_memory_place), where lib/memory/exr2/provider.c takes
exactly those bytes, and `check_image` reads them back from the finished image.
"""
from __future__ import annotations

import io
import json
import re
import struct
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

SECTION = ".x70mod.memory_plan"
RECORD = struct.Struct("<48s48s24s5I4BI")
PLACE = struct.Struct("<3I")      # struct fm_memory_place: start, end, held
PLACES = ("__x70mod_memory_places_start", "__x70mod_memory_places_end")
SPILL_RANGES = ("__x70mod_spill_ranges_start", "__x70mod_spill_ranges_end")
SPILL_RANGE = struct.Struct("<II")
REQUIRED, FEATURE, OPTIONAL = 1, 2, 3
CLASSES = {REQUIRED: "required", FEATURE: "feature", OPTIONAL: "optional"}
PHASES = ("rec", "menu", "shot", "playback", "storage", "debug")
ALL_PHASES = (1 << len(PHASES)) - 1
DEVICE, CACHED = 0, 1
LINE = 32
SPARE_FIELDS = 3
# Every cached block takes an entry of the core-1 range table
# (X70_CORE1_CACHES_RANGES, lib/core1-caches). The plan leaves some to the
# unplanned cached leases (CACHED_LEASES, lib/spare-memory/exr2/client.c) and
# to the libraries that register a range themselves: the effect arena and
# lib/grain's store.
CORE1_RANGES = 24
UNPLANNED_CACHED = 4
OTHER_RANGES = 2


class PlanError(ValueError):
    pass


@dataclass(frozen=True)
class Buffer:
    id: str
    klass: int
    phases: int
    when: str
    view: int
    bytes: int
    alignment: int
    place: int = field(default=0, compare=False)      # its struct fm_memory_place, linked address

    @property
    def conditions(self):
        """{key: value} that must all hold; value None means the setting is on."""
        result = {}
        for term in filter(None, (term.strip() for term in self.when.split(","))):
            key, _, value = term.partition("=")
            result[key] = value or None
        return result

    @property
    def size(self):
        return (self.bytes + LINE - 1) & ~(LINE - 1) if self.view == CACHED else self.bytes

    @property
    def align(self):
        return max(self.alignment, LINE) if self.view == CACHED else self.alignment

    def phase_names(self):
        return [name for bit, name in enumerate(PHASES) if self.phases >> bit & 1]

    def as_json(self):
        return dict(id=self.id, klass=CLASSES[self.klass], phases=self.phase_names(),
                    when=self.when, view="cached" if self.view == CACHED else "device",
                    bytes=self.bytes, alignment=self.alignment)


def held_together(a, b):
    """Whether some combination of settings and some phase holds both."""
    if a is b or not a.phases & b.phases:
        return False
    left, right = a.conditions, b.conditions
    return all(left[key] is None or right[key] is None or left[key] == right[key]
               for key in left.keys() & right.keys())


def most_held(buffers):
    """The largest set of buffers some combination of settings and phases holds at once."""
    together = {a.id: {b.id for b in buffers if held_together(a, b)} for a in buffers}
    best = []

    def grow(held, candidates):
        nonlocal best
        if len(held) > len(best):
            best = held
        while candidates and len(held) + len(candidates) > len(best):
            first, *candidates = candidates
            grow([*held, first], [other for other in candidates if other in together[first]])

    grow([], sorted(together, key=lambda key: (-len(together[key]), key)))
    return best


def combination(*buffers):
    """The settings under which all of `buffers` are held, as text."""
    terms = sorted({term.strip() for buffer in buffers for term in buffer.when.split(",") if term.strip()})
    return " and ".join(terms) or "every setting"


def _text(raw):
    return raw.split(b"\0", 1)[0].decode("ascii")


def records(elf_bytes):
    """The linked image's buffers, one per instance; None without a plan section."""
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(elf_bytes))
    section = elf.get_section_by_name(SECTION)
    if section is None:
        return None
    raw = section.data()
    if len(raw) % RECORD.size:
        raise PlanError(f"{SECTION} is {len(raw)} bytes, not whole {RECORD.size}-byte records")
    symbols = {}
    table = elf.get_section_by_name(".symtab")
    if table is not None:
        symbols = {symbol.name: symbol["st_value"] for symbol in table.iter_symbols() if symbol.name}
    buffers, seen = [], set()
    for (identity, when, items, size, alignment, count, per_item, item_bytes, klass, view, phases,
         _, places) in RECORD.iter_unpack(raw):
        identity, when, items = _text(identity), _text(when), _text(items)
        if identity in seen:
            raise PlanError(f"memory plan: {identity} is declared twice")
        seen.add(identity)
        if klass not in CLASSES or not phases or phases & ~ALL_PHASES or view not in (DEVICE, CACHED):
            raise PlanError(f"memory plan: {identity} has an invalid class, phase or view")
        if klass == REQUIRED and when:
            raise PlanError(f"memory plan: required buffer {identity} cannot depend on {when}")
        if items:
            start, stop = symbols.get(f"__start_{items}"), symbols.get(f"__stop_{items}")
            if start is None or stop is None:
                raise PlanError(f"memory plan: {identity} is sized by {items}, which the link does not bound "
                                f"(no __start_{items} or __stop_{items})")
            if (stop - start) % item_bytes:
                raise PlanError(f"memory plan: {identity}: {items} is not whole {item_bytes}-byte records")
            size += per_item * ((stop - start) // item_bytes)
        for index in range(count):
            name = identity if count == 1 else f"{identity}[{index}]"
            buffers.append(Buffer(name, klass, phases, when, view, size, alignment, places + index * PLACE.size))
    return buffers


def spill_ranges(elf_bytes):
    """[(start, end)] of every spill window: the link script's own table (mod.py spill_range_table), which the
    provider, the startup zeroing and the cache maintenance read on the camera. Windows can be in any order."""
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(elf_bytes))
    bounds = {symbol.name: symbol["st_value"] for symbol in elf.get_section_by_name(".symtab").iter_symbols()
              if symbol.name in SPILL_RANGES}
    if len(bounds) != 2:
        raise PlanError(f"memory plan: the link has no {' or '.join(name for name in SPILL_RANGES if name not in bounds)}")
    start, end = (bounds[name] for name in SPILL_RANGES)
    if end < start or (end - start) % SPILL_RANGE.size:
        raise PlanError(f"memory plan: the spill range table is {end - start} bytes, not whole pairs")
    return list(SPILL_RANGE.iter_unpack(_loaded(elf, start, end - start))) if end > start else []


def spare_spans(target, symbols, spills):
    """Free spans of the body's spare ranges once the linked image is placed.

    `symbols` maps the link script's bounds to addresses and `spills` is
    spill_ranges(): the provider skips __x70mod_region_start..end and every
    spill window, physical."""
    alias = int(str(target.get("uncached_alias", "0")), 0)
    physical = (lambda address: address & ~alias) if alias else (lambda address: address)
    ranges = []
    for index in range(SPARE_FIELDS):
        start = target.get(f"memory_spare_start_{index}")
        end = target.get(f"memory_spare_end_{index}")
        if start is None or end is None:
            continue
        start, end = int(str(start), 0), int(str(end), 0)
        if end > start:
            ranges.append((start, end))
    linked = []
    for start, end in ((symbols.get("__x70mod_region_start"), symbols.get("__x70mod_region_end")), *spills):
        if start is not None and end is not None and physical(end) > physical(start):
            linked.append((physical(start), physical(end)))
    spans = []
    for start, end in ranges:
        pieces = [(start, end)]
        for low, high in linked:
            pieces = [piece for begin, finish in pieces for piece in (
                (begin, min(finish, low)), (max(begin, high), finish)) if piece[1] > piece[0]]
        spans.extend(pieces)
    return sorted(spans)


@dataclass
class Plan:
    spans: list
    placed: dict = field(default_factory=dict)        # id -> address
    buffers: dict = field(default_factory=dict)       # id -> Buffer
    refused: list = field(default_factory=list)       # (buffer, [buffers it overlaps])
    off: list = field(default_factory=list)           # optional buffers with no room at all
    errors: list = field(default_factory=list)

    def feature_refusals(self):
        return [(buffer, others) for buffer, others in self.refused if buffer.klass == FEATURE]

    def optional_refusals(self):
        return [(buffer, others) for buffer, others in self.refused if buffer.klass == OPTIONAL]

    def sharing(self):
        """Every pair of buffers that shares bytes: the code must never hold both."""
        placed = sorted(self.placed.items(), key=lambda item: (item[1], item[0]))
        return [(self.buffers[a], self.buffers[b]) for index, (a, at) in enumerate(placed)
                for b, other in placed[index + 1:] if other < at + self.buffers[a].size]

    def as_json(self):
        return dict(
            spans=[dict(start=f"0x{start:08x}", end=f"0x{end:08x}", bytes=end - start)
                   for start, end in self.spans],
            free_bytes=sum(end - start for start, end in self.spans),
            buffers=[dict(self.buffers[key].as_json(), address=f"0x{address:08x}")
                     for key, address in sorted(self.placed.items(), key=lambda item: item[1])],
            shared=[[a.id, b.id] for a, b in self.sharing()],
            refused=[dict(buffer=buffer.id, klass=CLASSES[buffer.klass],
                          overlaps=[other.id for other in others],
                          combinations=sorted({combination(buffer, other) for other in others}))
                     for buffer, others in self.refused],
            off=[buffer.id for buffer in self.off],
            errors=self.errors)


def _align(address, alignment):
    return (address + alignment - 1) & ~(alignment - 1)


def _fits(spans, size, alignment, busy):
    """Best fit: the start in the smallest free gap; busy is [(start, end)]."""
    best = None
    busy = sorted(busy)
    for low, high in spans:
        cursor = low
        for start, end in [*busy, (high, high)]:
            if end <= cursor and start < high:
                continue
            gap_start, gap_end = _align(cursor, alignment), min(start, high)
            if gap_end >= gap_start + size:
                waste = gap_end - gap_start - size
                if best is None or waste < best[0]:
                    best = (waste, gap_start)
            cursor = max(cursor, end)
            if cursor >= high:
                break
    return None if best is None else best[1]


# Placement orders the planner tries; the plan with the fewest refusals wins.
# Required buffers always go first. Greedy placement fragments differently by
# order, so one order alone refuses combinations that fit.
ORDERS = (
    lambda buffer: (buffer.klass, buffer.when != "", -buffer.size, buffer.id),
    lambda buffer: (buffer.klass != REQUIRED, -buffer.size, buffer.id),
    lambda buffer: (buffer.klass != REQUIRED, buffer.when, -buffer.size, buffer.id),
    lambda buffer: (buffer.klass != REQUIRED, -bin(buffer.phases).count("1"), buffer.when, -buffer.size, buffer.id),
)


def _cost(result):
    return (len(result.errors),
            sum(len(others) for _, others in result.feature_refusals()),
            len(result.off),
            sum(len(others) for _, others in result.optional_refusals()))


def plan(buffers, spans):
    """One address per buffer; see the module documentation."""
    return min((_place(buffers, spans, order) for order in ORDERS), key=_cost)


def _place(buffers, spans, order):
    result = Plan(spans=list(spans), buffers={buffer.id: buffer for buffer in buffers})
    placed = []
    for buffer in sorted(buffers, key=order):
        together = [(result.placed[other.id], result.placed[other.id] + other.size, other)
                    for other in placed if held_together(buffer, other)]
        address = _fits(spans, buffer.size, buffer.align, [(start, end) for start, end, _ in together])
        if address is not None:
            result.placed[buffer.id] = address
            placed.append(buffer)
            continue
        if buffer.klass == REQUIRED:
            need = sum(other.size for _, _, other in together if other.klass == REQUIRED)
            result.errors.append(
                f"required buffer {buffer.id} ({buffer.size} bytes) has no room: "
                f"{sum(end - start for start, end in spans)} spare bytes in {len(spans)} spans, "
                f"{need} held by other required buffers")
            continue
        # Overlap only buffers that some setting turns off while this one is on:
        # the fewest, then the fewest bytes.
        movable = [(start, end, other) for start, end, other in together
                   if other.klass != REQUIRED and not other.conditions.items() <= buffer.conditions.items()]
        fixed = [(start, end) for start, end, other in together if (start, end, other) not in movable]
        best = None
        for low, high in spans:
            starts = {_align(low, buffer.align), *(_align(end, buffer.align) for _, end in fixed),
                      *(_align(end, buffer.align) for _, end, _ in movable),
                      *(_align(start, buffer.align) for start, _, _ in movable)}
            for start in sorted(starts):
                end = start + buffer.size
                if start < low or end > high or any(start < f_end and f_start < end for f_start, f_end in fixed):
                    continue
                hit = [other for o_start, o_end, other in movable if start < o_end and o_start < end]
                score = (len(hit), sum(other.size for other in hit), start)
                if best is None or score < best[0]:
                    best = (score, start, hit)
        if best is None:
            if buffer.klass == FEATURE:
                result.errors.append(
                    f"feature buffer {buffer.id} ({buffer.size} bytes, {combination(buffer)}) has no room "
                    "beside the buffers always held with it")
            else:
                result.off.append(buffer)
            continue
        _, address, hit = best
        if not hit:
            raise PlanError(f"memory plan: {buffer.id} has room at 0x{address:08x} that the first pass missed")
        result.placed[buffer.id] = address
        placed.append(buffer)
        result.refused.append((buffer, hit))
    return result


def check(plan_result):
    """Error text for an image the plan refuses, or None.

    Every buffer must have room beside every buffer it can be held with, in
    every combination of settings: nothing refuses a combination while the
    camera runs, so the build refuses it."""
    errors = list(plan_result.errors)
    for buffer, others in plan_result.refused:
        for other in others:
            errors.append(f"{combination(buffer, other)}: {buffer.id} ({buffer.size} bytes) and "
                          f"{other.id} ({other.size} bytes) do not fit together")
    errors += [f"{buffer.id} ({buffer.size} bytes, {combination(buffer)}) has no room" for buffer in plan_result.off]
    cached = most_held([buffer for buffer in plan_result.buffers.values() if buffer.view == CACHED])
    limit = CORE1_RANGES - UNPLANNED_CACHED - OTHER_RANGES
    if len(cached) > limit:
        errors.append(f"{len(cached)} cached buffers can be held at once and core 1's range table has {limit} "
                      f"entries for them: {', '.join(cached)}")
    if not errors:
        return None
    return "memory plan refused:\n  " + "\n  ".join(errors)


def bind(plan_result):
    """[(linked address, bytes)]: the ELF patches that give every buffer its place."""
    return [(buffer.place, PLACE.pack(address, address + buffer.size, 0))
            for key, address in sorted(plan_result.placed.items()) for buffer in [plan_result.buffers[key]]]


def places(elf_bytes):
    """{id: (start, end)} as the linked image has them."""
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(elf_bytes))
    return {buffer.id: PLACE.unpack(_loaded(elf, buffer.place, PLACE.size))[:2] for buffer in records(elf_bytes)}


def check_image(elf_bytes, plan_result):
    """Error text when the finished image's places are not a valid plan, or None.

    Reads the addresses the camera will use, not the planner's: whole, inside
    the spare spans, aligned, and apart from every buffer held with them."""
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(elf_bytes))
    bounds = {symbol.name: symbol["st_value"] for symbol in elf.get_section_by_name(".symtab").iter_symbols()
              if symbol.name in PLACES}
    buffers = records(elf_bytes)
    size = bounds.get(PLACES[1], 0) - bounds.get(PLACES[0], 0)
    errors, found = [], []
    if size != len(buffers) * PLACE.size:
        errors.append(f"{len(buffers)} planned buffers and {size} bytes of places")
    for buffer in buffers:
        start, end, held = PLACE.unpack(_loaded(elf, buffer.place, PLACE.size))
        if (end - start != buffer.size or start & (buffer.align - 1) or held or
                not any(low <= start and end <= high for low, high in plan_result.spans)):
            errors.append(f"{buffer.id} is bound to 0x{start:08x}..0x{end:08x}")
        errors += [f"{buffer.id} and {other.id} are bound to the same bytes" for other, low, high in found
                   if start < high and low < end and held_together(buffer, other)]
        found.append((buffer, start, end))
    return "memory plan not bound:\n  " + "\n  ".join(errors) if errors else None


def _loaded(elf, address, size):
    for section in elf.iter_sections():
        start = section["sh_addr"]
        if (section["sh_flags"] & 2 and section["sh_type"] == "SHT_PROGBITS" and
                start <= address and address + size <= start + section["sh_size"]):
            return section.data()[address - start:address - start + size]
    raise PlanError(f"memory plan: no loaded section holds 0x{address:08x}")


def from_json(document):
    """A plan read back from memory-plan.json: its spans, buffers and addresses."""
    classes = {name: klass for klass, name in CLASSES.items()}
    buffers = [Buffer(item["id"], classes[item["klass"]],
                      sum(1 << PHASES.index(name) for name in item["phases"]), item["when"],
                      CACHED if item["view"] == "cached" else DEVICE, item["bytes"], item["alignment"])
               for item in document["buffers"]]
    return Plan(spans=[(int(span["start"], 16), int(span["end"], 16)) for span in document["spans"]],
                placed={item["id"]: int(item["address"], 16) for item in document["buffers"]},
                buffers={buffer.id: buffer for buffer in buffers})


def report(plan_result):
    """Text lines for the build log."""
    lines = [f"memory plan: {len(plan_result.placed)} buffers in "
             f"{sum(end - start for start, end in plan_result.spans)} spare bytes, "
             f"at most {len(most_held(list(plan_result.buffers.values())))} held at once"]
    for bit, name in enumerate(PHASES):
        held = [plan_result.buffers[key] for key in plan_result.placed
                if plan_result.buffers[key].phases >> bit & 1]
        if held:
            lines.append(f"memory plan: {name}: {len(held)} buffers declare {sum(buffer.size for buffer in held)} bytes")
    for a, b in plan_result.sharing():
        lines.append(f"memory plan: {a.id} and {b.id} share bytes")
    for buffer, others in plan_result.optional_refusals():
        lines.append(f"memory plan: {buffer.id} is off with "
                     + "; ".join(sorted({combination(other) for other in others})))
    for buffer in plan_result.off:
        lines.append(f"memory plan: {buffer.id} is off: no room")
    return lines


def plan_image(elf_bytes, target, symbols):
    """The image's plan, or None when it declares no buffers or the body has no spare ranges."""
    buffers = records(elf_bytes)
    if not buffers or all(target.get(f"memory_spare_start_{index}") is None for index in range(SPARE_FIELDS)):
        return None
    spans = spare_spans(target, symbols, spill_ranges(elf_bytes))
    if not spans:
        return None
    return plan(buffers, spans)


# The still chain's memory on X-Processor Pro and 4 (lib/still-passes/xpp/include/xpp_still_memory.h, which checks
# STILL_LAYOUT against the compiler).

STILL_FEATURE = "fm_still_feature_"          # FM_STILL_PASS's record of each linked pass
STILL_PLAN = "FM_XppStillArena_plan"         # {shared scratch, capacity}
STILL_LAYOUT = dict(table_bytes=28, scratch=12, spec_bytes=20)


@dataclass
class StillMemory:
    scratch: int       # what the passes share, one after another
    capacity: int      # for it and every pass's tables; 0: the body lends no tables
    passes: dict       # name -> (scratch bytes the pass declares, table bytes)


def still_memory(elf_bytes):
    """The StillMemory of an image with that chain, or None."""
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(elf_bytes))
    symbols = [(symbol.name, symbol["st_value"]) for symbol in elf.get_section_by_name(".symtab").iter_symbols()]
    plan_at = next((value for name, value in symbols if name == STILL_PLAN), None)
    if plan_at is None:
        return None

    def words(address, count=1):
        return struct.unpack(f"<{count}I", _loaded(elf, address, 4 * count))
    passes = {}
    for name, at in symbols:
        if name.startswith(STILL_FEATURE):
            specs, count = words(words(at)[0] + STILL_LAYOUT["scratch"], 2)
            declared = sum(_align(words(specs + k * STILL_LAYOUT["spec_bytes"])[0], 64) for k in range(count))
            passes[name.removeprefix(STILL_FEATURE)] = (declared, words(at + STILL_LAYOUT["table_bytes"])[0])
    return StillMemory(*words(plan_at, 2), passes)


def still_refusal(memory):
    """Why the linked passes cannot all run on one photo, or None. Every pass can be on at once."""
    errors = [f"{name} declares {declared:,} bytes of scratch and the target shares {memory.scratch:,}"
              for name, (declared, _) in sorted(memory.passes.items()) if declared > memory.scratch]
    if memory.capacity:
        needed = memory.scratch
        for _, tables in memory.passes.values():
            if tables:
                needed = _align(needed, 64) + tables
        if needed > memory.capacity:
            errors.append(f"the still effects need {needed:,} bytes and the target gives {memory.capacity:,}, "
                          f"{needed - memory.capacity:,} too few: {memory.scratch:,} shared, "
                          + ", ".join(f"{name} {tables:,}" for name, (_, tables) in sorted(memory.passes.items()) if tables))
    return "; ".join(errors) or None


# The lint: borrowing calls outside the planner.

# Any mention counts: a function pointer to a borrowing call escapes the plan too.
BORROW = re.compile(r"\b(x70_spare_memory_reserve(?:_cached)?|FM_Memory_reserve(?:Session|Lease))\b")
PROVIDERS = ("lib/spare-memory/", "lib/memory/")
# The plan is made for ARM32 images; an X-Processor 5 image borrows from stock's heap at run time.
UNPLANNED_ARCHITECTURE = "/arch/aarch64/"
RATCHET = Path(__file__).resolve().parents[1] / "mods" / "ratchets" / "unplanned-memory.txt"
# lib/memory implementations whose FM_Memory_reserveLease lends a buffer of stock's own pool for one job and hands it
# back. The plan places buffers in the body's spare ranges; such a lease takes nothing from them, and a planned borrow
# there comes from the session arena, whose bytes are never lent again. lib/memory/exr2 is not one of them: its leases
# are spare memory like any other borrow.
STOCK_POOL_LEASES = frozenset(("memory/xpp/xt4-image-pool",))


def _code(text):
    """C source without comments and string literals, line numbers kept."""
    text = re.sub(r"/\*.*?\*/", lambda match: "\n" * match[0].count("\n"), text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return re.sub(r'"(?:\\.|[^"\\\n])*"', '""', text)


def unplanned_calls(mods_root):
    """[(relative path, line, call)] for direct borrowing calls in mod sources."""
    found = []
    for path in sorted(path for pattern in ("*.c", "*.h") for path in Path(mods_root).rglob(pattern)):
        relative = path.relative_to(mods_root).as_posix()
        if (relative.startswith(PROVIDERS) or "/tests/" in f"/{relative}" or UNPLANNED_ARCHITECTURE in f"/{relative}"
                or not path.is_file()):
            continue
        code = _code(path.read_text(errors="replace"))
        for match in BORROW.finditer(code):
            found.append((relative, code.count("\n", 0, match.start()) + 1, match[1]))
    return found


def _strings(value):
    """Every string in a JSON document, keys included."""
    if isinstance(value, dict):
        for key, item in value.items():
            yield key
            yield from _strings(item)
    elif isinstance(value, list):
        for item in value:
            yield from _strings(item)
    elif isinstance(value, str):
        yield value


def stock_pool_libraries(mods_root):
    """The libraries that only link beside a provider of STOCK_POOL_LEASES, as "name/part".

    Read from the bodies' wiring: every profile that names the library selects such a provider for `memory` itself.
    A library that a library's or mod's own manifest names can reach a body by another way, so it is not one."""
    mods_root = Path(mods_root)
    pooled, elsewhere = set(), set()
    for path in mods_root.glob("targets/wiring/*.json"):
        libs = json.loads(path.read_text()).get("libs", {})
        named = set(_strings(libs))
        (pooled if STOCK_POOL_LEASES & set(libs.get("memory", ())) else elsewhere).update(named)
    for name in ("lib.json", "mod.json"):
        for path in mods_root.rglob(name):
            elsewhere.update(_strings(json.loads(path.read_text())))
    return pooled - elsewhere


def _library(mods_root, relative):
    """The library a source under lib/ belongs to, as the wiring names it; None for a mod's source."""
    if not relative.startswith("lib/"):
        return None
    for directory in Path(relative).parents:
        if (Path(mods_root) / directory / "lib.json").exists():
            return directory.relative_to("lib").as_posix()
    return None


def ratchet(path=RATCHET):
    """{source: borrowing calls} still allowed without a plan record ("path count" per line)."""
    if not path.exists():
        return {}
    lines = (line.split() for line in path.read_text().splitlines() if line.strip() and not line.startswith("#"))
    return {source: int(count) for source, count in lines}


def lint(mods_root, allowed):
    """Error lines for unplanned borrowing outside the ratchet, and stale ratchet lines."""
    calls = unplanned_calls(mods_root)
    if any(call == "FM_Memory_reserveLease" for _, _, call in calls):
        pooled = stock_pool_libraries(mods_root)
        calls = [(relative, line, call) for relative, line, call in calls
                 if call != "FM_Memory_reserveLease" or _library(mods_root, relative) not in pooled]
    counts = Counter(relative for relative, _, _ in calls)
    errors = [f"{relative}:{line}: {call} outside the memory plan; declare it with FM_MEMORY_PLAN "
              "(lib/memory/include/fm_memory_plan.h) and borrow with FM_PLAN_RESERVE or FM_PLAN_RESERVE_SESSION"
              for relative, line, call in calls if counts[relative] > allowed.get(relative, 0)]
    errors += [f"{RATCHET.name}: {relative} borrows directly {counts[relative]} times, not {count}; "
               + ("lower its count" if counts[relative] else "remove its line")
               for relative, count in sorted(allowed.items()) if counts[relative] < count]
    return errors


# A still pass takes no memory while the camera runs: a refusal would save the photo without its effect.
# The film look a photo is made with counts too.
STILL_LIBRARIES = ("lib/still-passes/", "lib/film-engine/xpp/", "lib/film-tables/")
STILL_SOURCE = re.compile(r'#include\s+"[^"]*(?:xpp_still\w*|fm_still_\w+|still_\w+)\.h"|\bFM_StillPass\b')
TAKE = re.compile(r"\b((?:x70_|FM_)?(?:malloc|calloc|realloc|memalign)(?:_\w+)?|x70_spare_memory_(?:reserve|borrow)\w*|"
                  r"FM_Memory_reserve\w*|FM_XppGraphics_reserve\w*)\s*\(")
STILL_RATCHET = RATCHET.with_name("still-pass-memory.txt")


def still_takes(mods_root):
    """[(relative path, line, call)] for memory taken at run time in the still passes' sources."""
    found = []
    for path in sorted(path for pattern in ("*.c", "*.h", "*.inc") for path in Path(mods_root).rglob(pattern)):
        relative = path.relative_to(mods_root).as_posix()
        if re.search(r"(^|/)(tests|host)/", relative) or not path.is_file():
            continue
        text = path.read_text(errors="replace")
        if not relative.startswith(STILL_LIBRARIES) and not STILL_SOURCE.search(text):
            continue
        code = _code(text)
        for match in TAKE.finditer(code):
            line = code[code.rfind("\n", 0, match.start()) + 1:match.start()]
            if not re.match(r"\s*(?:extern|static)?\s*(?:unsigned\s+char|void)\s*\*\s*$", line):    # a declaration
                found.append((relative, code.count("\n", 0, match.start()) + 1, match[1]))
    return found


def still_lint(mods_root, allowed):
    """Error lines for a still pass that takes memory at run time outside the ratchet, and stale ratchet lines."""
    calls = still_takes(mods_root)
    counts = Counter(relative for relative, _, _ in calls)
    errors = [f"{relative}:{line}: {call} in a still pass; declare its memory: FM_StillScratchSpec for one photo's, "
              "X70_DATA_REGION_LATE for tables kept between photos (lib/still-passes/xpp/README.md)"
              for relative, line, call in calls if counts[relative] > allowed.get(relative, 0)]
    errors += [f"{STILL_RATCHET.name}: {relative} takes memory {counts[relative]} times, not {count}; "
               + ("lower its count" if counts[relative] else "remove its line")
               for relative, count in sorted(allowed.items()) if counts[relative] < count]
    return errors


def main(argv=None):
    import argparse
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("lint", help="refuse borrowing calls outside the planner")
    show = sub.add_parser("show", help="plan a linked mods.elf against its target")
    show.add_argument("elf", type=Path)
    show.add_argument("target", type=Path, help="decomp/mods/targets/<id>.json")
    arguments = parser.parse_args(argv)
    if arguments.command == "lint":
        mods = Path(__file__).resolve().parents[1] / "mods"
        errors = lint(mods, ratchet()) + still_lint(mods, ratchet(STILL_RATCHET))
        print("\n".join(errors) if errors else "memory plan lint: no unplanned borrowing")
        return 1 if errors else 0
    from elftools.elf.elffile import ELFFile
    data = arguments.elf.read_bytes()
    table = ELFFile(io.BytesIO(data)).get_section_by_name(".symtab")
    symbols = {symbol.name: symbol["st_value"] for symbol in table.iter_symbols() if symbol.name}
    result = plan_image(data, json.loads(arguments.target.read_text()), symbols)
    if result is None:
        print("memory plan: nothing to plan")
        return 0
    print("\n".join(report(result)))
    print(json.dumps(result.as_json(), indent=1))
    refusal = check(result)
    if refusal:
        print(refusal)
    return 1 if refusal else 0


if __name__ == "__main__":
    raise SystemExit(main())
