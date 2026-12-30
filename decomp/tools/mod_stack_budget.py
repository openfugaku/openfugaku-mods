"""Check the stack depth of mod code that runs on a known small stack.

The stock timer task runs every expired callback inline on its 3 KiB stack,
and lib/work runs every work item there too (lib/event/README.md). An event
subscriber runs on its emitter's stack, so an event that publishes a stack
bound checks its subscribers against it. A callback that outgrows the stack
writes over whatever lies below it, and the camera hangs without a report.

The check reads GCC's -fstack-usage report for every object and the calls its
relocations record, and adds the frames along each root's deepest call path.
It sees only direct calls: a call through a function pointer, and every frame
of a stock function, are outside it, which is what the stock reserve below the
timer task's stack is for. A path through recursion or an unbounded dynamic
frame has no bound and fails as well.

A task started on a stack of its own (FM_Tasks_start) is checked when its
source declares the entry and the stack's size with FM_STACK_TASK.
"""

from __future__ import annotations

from dataclasses import dataclass, field
import json
from pathlib import Path
import re

from elftools.elf.elffile import ELFFile

# Stock's timer task stack (hw_image_timer_create_task, lib/event/README.md).
TIMER_TASK_STACK = 3072
# Kept for the stock dispatcher's own frames and the stock functions a callback
# calls, whose frames the check cannot see.
TIMER_TASK_STOCK_RESERVE = 1024
TIMER_TASK_BUDGET = TIMER_TASK_STACK - TIMER_TASK_STOCK_RESERVE

# Roots known to exceed their budget, in decomp/mods/ratchets/: remove a line
# when its root fits.
RATCHET = "stack-budget"

# Functions that hand a callback to the stock timer task.
TIMER_STARTERS = frozenset(("x70_timer_start", "FM_TimerClock_start", "ui_sys_start_timer",
                            "software_timer_start"))
WORK_SECTION = "fm_work"
# FM_STACK_RECURSION records: a word of depth, then the function's name.
RECURSION_SECTION = ".x70mod.stack_recursion"
# FM_STACK_TASK records, in the same form: a word of stack bytes, then the
# task entry's name.
TASK_SECTION = ".x70mod.stack_task"
# Kept on a task's own stack for the stock functions its code calls and for
# what the kernel saves there, whose frames the check cannot see.
TASK_STOCK_RESERVE = 1024
EVENT_PREFIX = "fm_ev_"
# FM_Work and FM_Subscriber: a 16-byte record whose first word is the function.
RECORD_SIZE = 16

R_ARM_PC24, R_ARM_ABS32, R_ARM_THM_CALL, R_ARM_CALL, R_ARM_JUMP24, R_ARM_THM_JUMP24 = 1, 2, 10, 28, 29, 30
R_ARM_MOVW_ABS_NC, R_ARM_MOVT_ABS, R_ARM_THM_MOVW_ABS_NC, R_ARM_THM_MOVT_ABS = 43, 44, 47, 48
CALLS = frozenset((R_ARM_PC24, R_ARM_THM_CALL, R_ARM_CALL, R_ARM_JUMP24, R_ARM_THM_JUMP24))
ADDRESSES = frozenset((R_ARM_ABS32, R_ARM_MOVW_ABS_NC, R_ARM_MOVT_ABS, R_ARM_THM_MOVW_ABS_NC,
                       R_ARM_THM_MOVT_ABS))

SHF_EXECINSTR = 4
EVENT_DECLARATION = re.compile(r"^[ \t]*FM_(?:STATE_|NOTICE_)?EVENT\(", re.M)


class StackBudgetError(ValueError):
    pass


@dataclass(frozen=True)
class Function:
    owner: str
    object: str
    name: str
    section: str


@dataclass
class Node:
    function: Function
    frame: int | None = None
    dynamic: bool = False
    calls: list = field(default_factory=list)
    addresses: list = field(default_factory=list)


def read_stack_usage(text):
    """Frames by function name from one .su report: `file:line:col:name<TAB>bytes<TAB>kind`."""
    frames = {}
    for line in text.splitlines():
        if not line.strip():
            continue
        location, size, kind = line.split("\t")
        name = location.rsplit(":", 1)[-1]
        frames[name] = (int(size), kind.split(",")[0] == "dynamic" and "bounded" not in kind)
    return frames


def read_recursion(data):
    """Declared number by function name from one object's FM_STACK_RECURSION or FM_STACK_TASK records."""
    depths, offset = {}, 0
    while offset + 4 < len(data):
        depth = int.from_bytes(data[offset:offset + 4], "little")
        end = data.index(b"\0", offset + 4)
        depths[data[offset + 4:end].decode()] = depth
        offset = (end + 4) & ~3
    return depths


def _branch_addend(data, offset):
    word = int.from_bytes(data[offset:offset + 4], "little")
    imm = word & 0x00ffffff
    if imm & 0x00800000:
        imm -= 0x01000000
    return imm * 4 + 8


class Graph:
    def __init__(self):
        self.nodes: dict[Function, Node] = {}
        self.globals: dict[str, Function] = {}
        self.roots: list[tuple[str, str, Function | str]] = []
        # Declared by any source of the function's owner (component).
        self.recursion: dict[tuple[str, str], int] = {}
        # (owner, object, entry name, stack bytes) of every FM_STACK_TASK.
        self.tasks: list[tuple[str, str, str, int]] = []
        # (object, function name) of every function whose section the link discarded: it is not in the image.
        self.discarded: set[tuple[str, str]] = set()

    def add_object(self, owner, path, report, retained=None):
        with open(path, "rb") as stream:
            elf = ELFFile(stream)
            sections = list(elf.iter_sections())
            symtab = elf.get_section_by_name(".symtab")
            if symtab is None:
                return
            symbols = list(symtab.iter_symbols())
            frames = read_stack_usage(Path(report).read_text()) if report else {}
            declared = elf.get_section_by_name(RECURSION_SECTION)
            if declared is not None:
                for name, depth in read_recursion(declared.data()).items():
                    self.recursion[(owner, name)] = depth
            declared = elf.get_section_by_name(TASK_SECTION)
            if declared is not None:
                self.tasks += [(owner, str(path), name, size) for name, size in read_recursion(declared.data()).items()]
            by_section: dict[int, list] = {}
            arm = set()
            for symbol in symbols:
                index = symbol["st_shndx"]
                if symbol["st_info"]["type"] != "STT_FUNC" or not isinstance(index, int):
                    continue
                section = sections[index].name
                if retained is not None and (str(path), section) not in retained:
                    self.discarded.add((str(path), symbol.name))
                    continue
                function = Function(owner, str(path), symbol.name, section)
                node = self.nodes.setdefault(function, Node(function))
                if symbol.name in frames:
                    node.frame, node.dynamic = frames[symbol.name]
                start = symbol["st_value"] & ~1
                by_section.setdefault(index, []).append((start, start + symbol["st_size"], function))
                if not symbol["st_value"] & 1:
                    arm.add(function)
                if symbol["st_info"]["bind"] in ("STB_GLOBAL", "STB_WEAK"):
                    known = self.globals.get(symbol.name)
                    if known is None or symbol["st_info"]["bind"] == "STB_GLOBAL":
                        self.globals[symbol.name] = function

            def at(index, offset):
                for start, end, function in by_section.get(index, ()):
                    if start <= offset < max(end, start + 1):
                        return function
                return None

            def target(relocation, data, offset, kind):
                symbol = symbols[relocation["r_info_sym"]]
                index = symbol["st_shndx"]
                if symbol["st_info"]["type"] == "STT_SECTION" and isinstance(index, int):
                    if kind in (R_ARM_CALL, R_ARM_JUMP24, R_ARM_PC24):
                        addend = _branch_addend(data, offset)
                    elif kind == R_ARM_ABS32:
                        addend = int.from_bytes(data[offset:offset + 4], "little")
                    else:
                        return None
                    return at(index, (symbol["st_value"] + addend) & ~1)
                if symbol["st_info"]["type"] == "STT_FUNC" and isinstance(index, int):
                    return at(index, symbol["st_value"] & ~1)
                if index == "SHN_UNDEF" and symbol.name:
                    return symbol.name
                return None

            relocated = {}
            for relocations in sections:
                if relocations["sh_type"] != "SHT_REL":
                    continue
                relocated.setdefault(relocations["sh_info"], set()).update(
                    relocation["r_offset"] for relocation in relocations.iter_relocations())
            # The assembler resolves a call within one section without a
            # relocation: recursion, and calls between functions it shares.
            for index, functions in by_section.items():
                data = sections[index].data()
                starts = {start: function for start, _, function in functions}
                for start, end, function in functions:
                    if function not in arm:
                        continue
                    for offset in range(start, min(end, len(data) - 3), 4):
                        if offset in relocated.get(index, ()):
                            continue
                        word = int.from_bytes(data[offset:offset + 4], "little")
                        if word & 0x0f000000 == 0x0b000000 and word >> 28 != 0xf:
                            callee = starts.get(offset + _branch_addend(data, offset))
                            if callee is not None:
                                self.nodes[function].calls.append(callee)
            for relocations in sections:
                if relocations["sh_type"] != "SHT_REL":
                    continue
                index = relocations["sh_info"]
                applied = sections[index]
                data = applied.data() if applied["sh_type"] != "SHT_NOBITS" else b""
                # The linker script keeps every record section.
                records = applied.name == WORK_SECTION or applied.name.startswith(EVENT_PREFIX)
                for relocation in relocations.iter_relocations():
                    offset, kind = relocation["r_offset"], relocation["r_info_type"]
                    if records:
                        if kind == R_ARM_ABS32 and offset % RECORD_SIZE == 0:
                            callee = target(relocation, data, offset, kind)
                            if callee is not None:
                                root = ("work", WORK_SECTION) if applied.name == WORK_SECTION else \
                                    ("event", applied.name[len(EVENT_PREFIX):])
                                self.roots.append((*root, callee))
                        continue
                    if not applied["sh_flags"] & SHF_EXECINSTR:
                        continue
                    caller = at(index, offset)
                    if caller is None:
                        continue
                    callee = target(relocation, data, offset, kind)
                    if callee is None or callee == caller:
                        if callee == caller and kind in CALLS:
                            self.nodes[caller].calls.append(callee)
                        continue
                    if kind in CALLS:
                        self.nodes[caller].calls.append(callee)
                    elif kind in ADDRESSES:
                        self.nodes[caller].addresses.append(callee)

    def resolve(self, callee):
        """A defined function, or the name of one outside the mods (stock)."""
        return self.globals.get(callee, callee) if isinstance(callee, str) else callee

    def timer_roots(self):
        """Functions whose address a caller of a timer starter takes."""
        roots = []
        for node in self.nodes.values():
            if node.function.name in TIMER_STARTERS:
                continue
            if not any(_name(self.resolve(callee)) in TIMER_STARTERS for callee in node.calls):
                continue
            for taken in node.addresses:
                taken = self.resolve(taken)
                if isinstance(taken, Function):
                    roots.append(("timer", node.function.name, taken))
        return roots

    def depth(self, function):
        """(bytes, path, unbounded reason, unreported frames) of the deepest direct call path."""
        memo = {}
        active = set()

        def visit(current):
            if current in memo:
                return memo[current]
            if current in active:
                return (0, [current.name], f"recursion through {current.name}", [])
            active.add(current)
            node = self.nodes[current]
            # A declared recursion repeats its own frame instead of a cycle.
            recursion = self.recursion.get((current.owner, current.name))
            frame = (node.frame or 0) * (recursion or 1)
            best = (0, [], None, [])
            externals = []
            for callee in node.calls:
                callee = self.resolve(callee)
                if recursion and callee == current:
                    continue
                if not isinstance(callee, Function):
                    externals.append(callee)
                    continue
                result = visit(callee)
                if result[2] and not best[2] or (bool(result[2]) == bool(best[2]) and result[0] > best[0]):
                    best = result
            active.discard(current)
            reason = best[2] or (f"{current.name} has a dynamic frame" if node.dynamic else None)
            unreported = ([current.name] if node.frame is None else []) + best[3]
            result = (frame + best[0], [current.name, *best[1]], reason, unreported)
            memo[current] = result
            return result

        return visit(function)


def _name(callee):
    return callee if isinstance(callee, str) else callee.name


def event_declarations(headers):
    """Event name -> (context, published stack bound) from FM_EVENT declarations."""
    events = {}
    for header in headers:
        text = Path(header).read_text(errors="replace")
        for match in EVENT_DECLARATION.finditer(text):
            arguments = _arguments(text, match.end())
            if len(arguments) < 5:
                continue
            try:
                bound = int(arguments[4], 0)
            except ValueError:
                bound = None
            events[arguments[0]] = (arguments[1], bound)
    return events


def _arguments(text, start):
    """Top-level comma-separated arguments of a call whose '(' precedes start."""
    depth, quote, current, arguments = 0, None, [], []
    for index in range(start, len(text)):
        character = text[index]
        if quote:
            current.append(character)
            if character == quote and text[index - 1] != "\\":
                quote = None
            continue
        if character in "\"'":
            quote = character
        elif character == "(":
            depth += 1
        elif character == ")":
            if depth == 0:
                arguments.append("".join(current).strip())
                return arguments
            depth -= 1
        elif character == "," and depth == 0:
            arguments.append("".join(current).strip())
            current = []
            continue
        current.append(character)
    return arguments


def budget_for(kind, source, events):
    if kind in ("timer", "work"):
        return TIMER_TASK_BUDGET
    context, bound = events.get(source, (None, None))
    if bound:
        return bound
    if context == "FM_EVENT_TIMER_TASK":
        return TIMER_TASK_BUDGET
    return None


def ratchet_key(row):
    return f"{row['owner']}:{row['function']}"


def check(objects, *, events=None, retained=None, known=frozenset()):
    """Report every root's deepest direct path; failures exceed a budget or have no bound.

    objects: (owner, object path, stack report path) for each linked object.
    known: `owner:function` roots (decomp/mods/ratchets/stack-budget.txt) that
    already exceed their budget; they are reported as known, not failed."""
    graph = Graph()
    for owner, path, report in objects:
        graph.add_object(owner, path, report, retained)
    events = events or {}
    rows, failures, seen = [], [], set()
    stacks, roots = {}, [*graph.roots, *graph.timer_roots()]
    for owner, path, name, size in graph.tasks:
        entry = next((function for function in graph.nodes if function.object == path and function.name == name), None)
        if entry is None and (path, name) in graph.discarded:
            continue   # the link kept no caller of the entry, so no task starts on it in this image
        if entry is None:
            raise StackBudgetError(f"{owner}: FM_STACK_TASK names {name}, which {path} does not define")
        stacks[entry] = size
        roots.append(("task", f"{size}-byte stack", entry))
    for kind, source, function in roots:
        function = graph.resolve(function)
        if not isinstance(function, Function) or (kind, source, function) in seen:
            continue
        seen.add((kind, source, function))
        depth, path, unbounded, unreported = graph.depth(function)
        budget = stacks[function] - TASK_STOCK_RESERVE if kind == "task" else budget_for(kind, source, events)
        row = dict(kind=kind, source=source, function=function.name, owner=function.owner,
                   bytes=depth, budget=budget, path=path)
        if unbounded:
            row["unbounded"] = unbounded
        if unreported:
            row["unreported"] = sorted(set(unreported))
        rows.append(row)
        if budget is not None and (unbounded or depth > budget):
            if ratchet_key(row) in known:
                row["known"] = True
            else:
                failures.append(row)
    rows.sort(key=lambda row: (row["kind"], row["source"], -row["bytes"], row["function"]))
    return dict(timer_task_stack=TIMER_TASK_STACK, timer_task_budget=TIMER_TASK_BUDGET,
                roots=rows, failures=failures)


def describe(row):
    limit = row["unbounded"] if "unbounded" in row else f"{row['bytes']} bytes over a {row['budget']}-byte budget"
    return (f"{row['owner']}: {row['kind']} root {row['function']} ({row['source']}): {limit}; "
            f"path {' -> '.join(row['path'])}")


def write_report(out, report):
    Path(out).write_text(json.dumps(report, indent=1, sort_keys=True) + "\n")
    if report["failures"]:
        raise StackBudgetError("stack budget exceeded:\n" + "\n".join(map(describe, report["failures"])))
