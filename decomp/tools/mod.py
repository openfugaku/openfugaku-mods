#!/usr/bin/env python3
"""Build firmware mods: compile, link into a RAM region, verify every hook
against stock bytes, and write region files, changed unit binaries and
manifest.json. See decomp/mods/README.md (the contract).

usage: mod.py list
       mod.py build --mod NAME|DIR [--mod ...] [--out DIR] [--mode image|runtime]
                    [--region ADDR:SIZE] [--no-in-place] [--target x70-110]
                    [--nonce N] [--check] [--xpp-define NAME]
       mod.py test [MOD ...] [-v]

X70 release images and X-T1 release images in the default region print the
shared Ninja result, or export a private copy when --out is given. X70 runtime
builds export a writable copy for installer qualification. Their default export
prefix is decomp/mods/<first mod>/out/runtime.
The command prints the path of the completed build.

X100VI 1.31 release call-counter emulator builds print the shared Ninja
result. The release runtime-install-probe-xp5 with an explicit nonzero
nonce uses Ninja and exports a writable copy.

`test` runs decomp/mods/<mod>/tests/test_*.py (unittest) for the named mods
("lib" names the framework tests in decomp/mods/lib/tests), or for every mod
and lib when none is named; the tests build what they need into the mod's
out/ directory. The exit status is nonzero when a test fails.

--mode runtime also links the control stub lib/runtime.S at the region base
and fills its words table after the final link (README "Runtime mode").
Boot subscriptions link lib/startup/exr2/arch/arm32/init.S and its event ranges (README "Init").

Targets whose JSON declares "backend": "xpp" (X-T20 2.11) or "xp4" (X-T3 5.11) build with the
Cortex-A7 SD card build, decomp/tools/mod_sd_card_a7.py (bodies mod_xpp.py and mod_xp4.py), instead
of the native X70 toolchain: the X-Processor Pro with its Arm GNU 13.2.Rel1 compiler, the
X-Processor 4 with its matching-build GCC 7.3.1. Qualified X-T20 release images print the shared Ninja result
by default. An explicit --out is a fresh writable directory, not a cache prefix.
--xpp-define adds a validated uppercase macro to an XPP/XP4 release image build. It is intended
for opt-in diagnostics and is not available for runtime or other processor builds.

The stock image is firmware/mapped; a mod build is stock bytes + region
bytes + word writes. Compiles and links use build.py's native toolchain. Nothing here touches a camera.
"""
import argparse
import bisect
import copy
import fcntl
import functools
import hashlib
import io
import importlib.util
import json
import os
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from datetime import datetime, timezone
from functools import lru_cache
from pathlib import Path

# Matching-build selection is purpose-specific. Emulator backends must not
# resolve DECOMP_FIRMWARE or inherit its ABI merely to import common planners.
# Load this directory's build.py by file location: the repository root's
# `build/` directory can occupy the top-level `build` name, and this module must
# always be the matching build, not whatever that name resolves to. The lazy
# loader keeps the import cycle between the two modules.
if 'decomp.tools.matching_build' in sys.modules:
    build = sys.modules['decomp.tools.matching_build']
else:
    _build_spec = importlib.util.spec_from_file_location(
        'decomp.tools.matching_build', Path(__file__).with_name('build.py'))
    _build_spec.loader = importlib.util.LazyLoader(_build_spec.loader)
    build = importlib.util.module_from_spec(_build_spec)
    sys.modules['decomp.tools.matching_build'] = build
    _build_spec.loader.exec_module(build)
DECOMP = Path(__file__).resolve().parents[1]
ROOT = DECOMP.parent
from decomp.tools import mod_elf, mod_entry, mod_library_dependencies, mod_package_layout, mod_thumb, strict_json  # noqa: E402
from decomp.tools import stock_code  # noqa: E402
from decomp.tools.build_timing import timed  # noqa: E402
from decomp.tools.mod_pinned_firmware import firmware_scope, pinned_firmware  # noqa: E402

MODS = DECOMP / "mods"
HEADER = MODS / "include" / "x70mod.h"
KINDS = {1: "bl", 2: "b", 3: "word", 4: "override", 5: "insn", 8: "call",
         10: "fini", 11: "insn_call", 12: "long-branch", mod_entry.ENTRY_KIND: "entry"}
# ldr pc, [pc, #-4]: the word at a long branch's address; the literal after it holds the target.
LONG_BRANCH_WORD = 0xe51ff004
FINI_KIND = 10
# Records that fill a function table instead of writing a stock word.
TABLE_KINDS = (FINI_KIND,)
LIBS = MODS / "lib"
CATALOG = ROOT / "fujimod" / "catalog"
COMPILER_RUNTIME = "compiler-runtime"
LIB_PREFIX = "lib-"             # internal name of a library mod: lib-<name>
RECORD = struct.Struct("<5I")
HOOKS_BASE = 0x7F000000          # .x70mod.hooks/.strings: linked, never loaded
UNCACHED = 0x40000000
SECTION_ORDER = (".text", ".fm_feature_registry", ".rodata", ".data", ".bss", ".bss.spill", ".x70mod.shared.spill",
                 ".x70mod.shared")
_SPILL_SECTION = re.compile(r"^\.(?:bss|x70mod\.shared)\.spill(?:\.\d+)?$")


def region_section(name):
    """True for a region output section or one of its numbered spill sections."""
    return name in SECTION_ORDER or _SPILL_SECTION.fullmatch(name) is not None
def mod_default_flags():
    return build.DEFAULT_FLAGS


# ARM32 mod and library code is compiled for size, after the processor defaults and
# before the manifest's own flags. The "owners" of hot-code.json (a name covers its
# sub-libraries) run per pixel, per shot or per frame and keep the defaults. Its
# "size_owners" are sub-libraries of those that do not: the nearest name decides.
SIZE_FLAGS = "-Os -fomit-frame-pointer"
HOT_CODE = MODS / "hot-code.json"


def parse_hot_code(document):
    """{owner: whether it is hot}, from hot-code.json's two lists."""
    hot, size = document["owners"], document["size_owners"]
    missing = [name for name in (*hot, *size) if not (
        (MODS / "lib" / name.removeprefix(LIB_PREFIX)).is_dir() if name.startswith(LIB_PREFIX)
        else (MODS / name / "mod.json").is_file())]
    if missing:
        raise ModError(f"{HOT_CODE.name} names no mod or library: {', '.join(missing)}")
    owners = dict.fromkeys(hot, True)
    for name in size:
        if name in owners or not nearest_hot_code(owners, name):
            raise ModError(f"{HOT_CODE.name}: size owner {name} is not a sub-library of a hot owner")
    return owners | dict.fromkeys(size, False)


def nearest_hot_code(owners, name):
    """What the nearest of this owner and its parents says; False without one."""
    while name not in owners:
        name, separator, _ = name.rpartition("/")
        if not separator:
            return False
    return owners[name]


@functools.cache
def hot_code():
    return parse_hot_code(strict_json.load(HOT_CODE))


def hot_owner(name):
    """Whether hot-code.json keeps the processor defaults for this owner."""
    return nearest_hot_code(hot_code(), name)


def owner_flags(name):
    """Size flags for an owner outside hot-code.json."""
    return "" if hot_owner(name) else SIZE_FLAGS


def thumb_target(target):
    """Whether a target's mods compile as Thumb-2: its processor's mod profile
    allows it and the target names the stock exception returns the build
    rewrites to restore a Thumb status whole (mod_thumb.TARGET_FIELDS)."""
    return (isinstance(target, dict) and build.build_cpu.resolve(build.TARGET.cpu).mod_thumb
            and all(field in target for field in mod_thumb.TARGET_FIELDS))


def thumb_owner(item):
    """Whether an owner's C compiles as Thumb-2: in a closure that
    resolve_libs resolved for a thumb_target, outside hot-code.json, outside relocatable code
    (`-mword-relocations`: extensions and runtime leases, whose loaders
    accept only ARM relocations) and outside owners that use the VFP unit
    (`-mfpu`): stock enables it per task by trapping the first VFP
    instruction, and the emulator enters that trap only from ARM state.
    mod_thumb.thumb_source picks the sources."""
    flags = [*shlex.split(item.get("flags", "")), *shlex.split(architecture_flags(item, "arm32"))]
    return (item.get("thumb_target", False) and not hot_owner(item["name"])
            and "-mword-relocations" not in flags
            and not any(flag.startswith("-mfpu=") for flag in flags))


def matching_flags():
    """build.py's current code-generation flags without its include paths, plus data sections."""
    return re.sub(r"\s*-I\S+", "", build.COMMON_FLAGS) + " -fdata-sections"
RAW = re.compile(r"\b0[xX][0-9a-fA-F]{6,8}\b|\b(?:FUN|DAT)_[0-9a-fA-F]+\b")
# Runtime mode: control stub linked first in the region (README "Runtime mode").
RUNTIME_SOURCE = MODS / "lib" / "runtime.S"
RUNTIME_MOD = "x70mod-runtime"
RUNTIME_MAGIC = 0x4D303758       # "X70M", state +0
WORDS_CAPACITY = 128             # x70mod_words entries of {address, old, new}; the
                                 # minimum: a build with more words doubles it.
RUNTIME_OPERATIONS = {"install": 1, "rollback": 2, "status": 3, "init": 4, "teardown": 5}
# What a build's TEARDOWN guarantees; the installer reuses a torn-down region
# only from builds at its required version. 2: every timer, task, stock store,
# heap block (freed after ROLLBACK) and the Focalized UI session and GL are stopped,
# and nothing restarts once TEARDOWN begins.
RUNTIME_TEARDOWN_VERSION = 2
RUNTIME_STATE = {"magic": 0, "nonce": 4, "installed": 8, "calls": 12, "last_status": 16,
                 "last_op": 20, "inits_done": 24, "token": 28, "worker_mailbox": 0x20,
                 "finis_done": 0x30, "live": 0x34,
                 "control_mailbox": 0x40, "control_mailbox_size": 44, "size": 0x80}
# control mailbox words: nonce, op, status, result, words holding new, words holding old,
# CP14 CPU id, token, inits_done, finis_done, live (resources the lifetime registry
# still holds); worker mailbox: nonce, CP14 CPU id, status, lines.
# Init table (README "Init"): lib/startup/exr2/arch/arm32/init.S, linked in runtime mode and in image mode
# when a mod has a boot subscriber; image mode adds its boot hook.
INIT_SOURCE = MODS / "lib/startup/exr2/arch/arm32/init.S"
# init.S's own stack for every init; never spilled: clearing the spill region
# is itself an early init that runs on it.
INIT_STACK_SECTION = ".bss.x70mod_init_stack"
# FM_CROSS_CORE storage (fm_mod_declarations.h): each input is aligned to a
# data-cache line, and lines_group() puts a group's inputs first and pads the
# group to a line, so every object owns whole lines.
LINES_PREFIX = mod_elf.LINES_PREFIX
LINE_BYTES = 32


def lines_group(selectors, suffix=""):
    """The linker statements of one FM_CROSS_CORE group, bounded by
    __x70mod_lines_start{suffix} and __x70mod_lines_end{suffix}
    (decomp/tools/mod_core1_code.py reads the bounds). selectors: the
    group's input selectors, or a wildcard. An empty group adds no bytes."""
    start, end = f"__x70mod_lines_start{suffix}", f"__x70mod_lines_end{suffix}"
    if not selectors:
        return f"{start} = .; {end} = .;"
    return (f"{start} = .; {selectors} . = {start} == . ? . : ALIGN({LINE_BYTES}); {end} = .;")
INIT_MOD = "x70mod-init"
FINIS_CAPACITY = 32              # x70mod_finis function pointers
# Libraries' "owns_stock" lists name the stock primitives that start something
# a teardown must stop; any other mod or library referencing one fails the build.


class ModError(Exception):
    """A build input or result violates the mod contract."""


class TargetInputError(ModError):
    """A checked target input is unavailable to one library or mod."""

    def __init__(self, owner, message):
        super().__init__(message)
        self.owner = owner


class TargetLibraryError(TargetInputError):
    """A library has no checked dependency selection or target field for the current target."""

    def __init__(self, owner, message):
        super().__init__(owner, message)
        self.reasons = [dict(kind="resource", owner=owner, message=message)]


def inspection_omitted_calls(diagnostics, removed):
    calls = re.findall(r"implicit declaration of function ['‘]([A-Za-z_]\w*)['’]", diagnostics)
    return sorted(removed.intersection(calls))


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def check_build_mode(mode):
    """Refuse a compiler build mode no build defines."""
    if mode not in ('release', 'debug', 'inspection'):
        raise ModError('Unknown compiler build mode: ' + str(mode))


def compiler_mode_flags(mode, architecture):
    """Flags that follow a package's own. Debug sets no -O level: the -O1 default precedes the package's
    flags, so a package that declares a level keeps it. AArch64 debug builds keep frame pointers, which
    the emulator's read watches walk; A32 debug code unwinds from its DWARF (-g3) and nothing walks an
    A32 frame-pointer chain, so it omits them as release does: they cost every function a prologue,
    and X70's debug image must fit the same regions as its release image.

    A call to a function no included header declares fails the compile: C would take its result and
    arguments as int, and GCC 4.6's default dialect does not even warn. Inspection keeps the warning,
    which names the calls to the declarations it removed (inspection_omitted_calls)."""
    if architecture not in mod_package_layout.ARCHITECTURES:
        raise ModError('Unknown compiler architecture: ' + str(architecture))
    check_build_mode(mode)
    if mode == 'inspection':
        return '-O0 -Wimplicit-function-declaration'
    declared = '-Werror=implicit-function-declaration'
    if mode == 'release':
        return declared
    frame_pointer = '-fno-omit-frame-pointer ' if architecture == 'aarch64' else ''
    return f'-g3 {frame_pointer}-DX70MOD_DEBUG {declared}'


def settings_layout_flags(owners):
    """Use one settings descriptor ABI across the selected image."""
    return ("-DFM_SETTINGS_NAMED_DOCUMENTS",) if "lib-my-menu" in owners else ()


def architecture_flags(item, architecture):
    """Keep portable source flags separate from CPU-specific compiler options."""
    choices = item['meta'].get('architecture_flags', {})
    if (not isinstance(choices, dict) or set(choices) - {'arm32', 'aarch64'}
            or any(not isinstance(value, str) for value in choices.values())):
        raise ModError('architecture_flags must map arm32/aarch64 to compiler flag strings')
    if architecture not in ('arm32', 'aarch64'):
        raise ModError('Unknown compiler architecture: ' + architecture)
    size = owner_flags(item['name']) if architecture == 'arm32' and item.get('name') else ''
    package = item.get('directory')
    path_flags = ''
    if package is not None:
        path = Path(package) / 'arch' / architecture / 'flags'
        if path.exists() and not path.is_file():
            raise ModError(f"{item.get('name', item.get('library', package))}: {path} must be a file")
        if path.is_file():
            try:
                path_flags = path.read_text().strip()
            except (OSError, UnicodeError) as error:
                raise ModError(f"Cannot read architecture flags from {path}: {error}") from error
    return ' '.join(filter(None, (size, item['flags'], choices.get(architecture, ''), path_flags)))


def architecture_flag_inputs(item, architecture):
    """The selected package flag file, when present, for configured-build freshness."""
    if architecture not in ('arm32', 'aarch64'):
        raise ModError('Unknown compiler architecture: ' + architecture)
    package = item.get('directory')
    if package is None:
        return ()
    path = Path(package) / 'arch' / architecture / 'flags'
    return (path,) if path.is_file() else ()


def number(value):
    return int(value,0) if isinstance(value,str) else value


# ------------------------------------------------------------ A32 branches

def decode_branch(word, address):
    """{"link", "cond", "target"} for an A32 b/bl word, else None (blx imm
    and every other instruction)."""
    cond = word >> 28
    if cond == 0xF or (word >> 25) & 7 != 0b101:
        return None
    offset = word & 0xFFFFFF
    if offset & 0x800000:
        offset -= 1 << 24
    return dict(link=bool(word >> 24 & 1), cond=cond,
                target=(address + 8 + offset * 4) & 0xFFFFFFFF)


def encode_branch(address, target, link=False, cond=0xE):
    """An A32 B/BL from `address`. An unconditional call to a Thumb target
    (bit 0 set) is a BLX imm, which interworks; B and a conditional BL cannot
    switch state, so their Thumb targets are reached through an ARM entry."""
    if address % 4:
        raise ModError(f"branch 0x{address:08x} -> 0x{target:08x}: unaligned site")
    if target & 1:
        if not link or cond != 0xE:
            raise ModError(f"branch 0x{address:08x} -> 0x{target:08x}: a Thumb target needs an ARM "
                           "entry (only an unconditional call interworks)")
        offset = (target & ~1) - address - 8
        if not -(1 << 25) <= offset < (1 << 25):
            raise ModError(f"blx 0x{address:08x} -> 0x{target:08x} is out of range (+-32 MB)")
        return 0xFA000000 | (offset >> 1 & 1) << 24 | (offset >> 2 & 0xFFFFFF)
    if target % 4:
        raise ModError(f"branch 0x{address:08x} -> 0x{target:08x}: unaligned target")
    offset = (target - address - 8) // 4
    if not -(1 << 23) <= offset < (1 << 23):
        raise ModError(f"branch 0x{address:08x} -> 0x{target:08x} is out of range (+-32 MB)")
    return (cond << 28) | ((0xB if link else 0xA) << 24) | (offset & 0xFFFFFF)


# ------------------------------------------------------------ mods and lint

def object_bss_sections(objects, *, facts=None):
    """BSS input sections in link order as (object path, name, byte size)."""
    objects = list(objects)
    if facts is None:
        facts = mod_elf.object_facts([path for _, path in objects])
    return [(str(path), name, size)
            for (_, path), item in zip(objects, facts, strict=True)
            for name, size in item['bss_sections']]


def object_zero_storage_sections(objects, *, facts=None):
    """Whole zero-filled inputs without relocations, in object link order."""
    objects = list(objects)
    if facts is None:
        facts = mod_elf.object_facts([path for _, path in objects])
    return [dict(object=str(path), **section)
            for (_, path), item in zip(objects, facts, strict=True)
            for section in item['zero_storage_sections']]


def select_budgeted_sections(sections, budget):
    """Select largest whole inputs up to a byte budget, returning them in input order.

    Input-section names break equal-size ties before input order. Stop at the
    first input that would exceed the budget; smaller later inputs do not bypass it.
    """
    if budget is not None and (type(budget) is not int or budget < 0):
        raise ValueError("section budget must be a nonnegative integer or None")
    ranked = sorted(enumerate(sections),
                    key=lambda row: (-row[1]["size"], row[1]["section"], row[0]))
    selected, used = [], 0
    for index, section in ranked:
        size = section["size"]
        if budget is not None and used + size > budget:
            break
        selected.append((index, section))
        used += size
    return [section for _, section in sorted(selected)]


def select_spill_sections(sections, capacity, text_bytes, need=None, pool_bytes=0):
    """Pack whole zero-filled inputs into one reserved gap, largest first.

    Budget each input's worst-case alignment padding, plus the menu pool's
    four-byte alignment, the shared area's 32-byte alignment and the shared
    pools (pool_bytes, shared_pool_bytes), which the region gives up first. This
    bound remains valid when garbage collection removes inputs. A later declaration
    pass reserves its actual menu text size before selecting inputs again.

    With `need` (bytes the region must give up), selection stops once the
    selected inputs cover it, so the rest of the gap stays free spare memory
    (lib/spare-memory skips only the spill range actually linked).
    """
    remaining = capacity - text_bytes - 3 - 31 - pool_bytes - LINE_PADDING
    selected, covered = [], pool_bytes
    for section in sorted(sections, key=lambda item: -item["size"]):
        if need is not None and covered >= need:
            break
        cost = section["size"] + section["alignment"] - 1
        if cost <= remaining:
            selected.append(section)
            remaining -= cost
            covered += section["size"]
    return selected


# A spill state's bss pads the end of its FM_CROSS_CORE group and its own end
# to whole lines (lines_group, the ALIGN before each bss end): at most one line
# less a byte each, which no input's own alignment accounts for.
LINE_PADDING = 2 * (LINE_BYTES - 1)

# The shared pools' alignment padding: row storage and the Fn ids each align to 4.
POOL_PADDING = 6


def shared_pool_bytes(menu_rows, qfn_text):
    """Bytes the menu rows and Fn text pools take in a shared area, padding included."""
    pools = menu_rows['bytes'] + qfn_text['bytes']
    return pools + POOL_PADDING if pools else 0


def spill_layout(regions, sections, text_bytes, need=None, pool_bytes=0):
    """Pack whole zero-filled inputs into the ordered spill reservations.

    One reservation keeps the existing largest-first selection. With several,
    earlier reservations fill before later ones, and shared inputs follow the
    cached inputs in each reservation. pool_bytes: the shared pools
    (shared_pool_bytes), placed at the start of the first reservation's shared area
    that holds them; a state's "pools" says it holds them.
    """
    if not regions:
        return []
    if len(regions) == 1:
        region = regions[0]
        if pool_bytes > number(region["size"]) - text_bytes - 3 - 31:
            pool_bytes = 0
        selected = select_spill_sections(sections, number(region["size"]), text_bytes, need, pool_bytes)
        return [dict(region=region, index=0, bss_end=0,
                     bss=[item for item in selected if not item["shared"]],
                     shared=[item for item in selected if item["shared"]],
                     shared_end=0, text=True, pools=bool(pool_bytes))]

    states = [dict(region=region, index=index, bss_end=0, bss=[], shared_end=0,
                   shared=[], text=False, pools=False) for index, region in enumerate(regions)]

    def place(size, alignment, *, item=None, text=False):
        alignment = max(1, alignment)
        for state in states:
            start = (state["bss_end"] + alignment - 1) & ~(alignment - 1)
            # The link lays FM_CROSS_CORE inputs out first, so budget each input's worst-case padding as well.
            if start + size + alignment - 1 <= number(state["region"]["size"]) - LINE_PADDING:
                state["bss_end"] = start + size
                if item is not None:
                    state["bss"].append(item)
                state["text"] = state["text"] or text
                return True
        return False

    # The sizing link measures the menu text pool inside the region; placed
    # here, it is part of what the region gives up.
    covered = 0
    if text_bytes:
        if place(text_bytes, 4, text=True):
            covered = text_bytes
        else:
            states[0]["text"] = True
    else:
        states[0]["text"] = True

    for section in sorted((item for item in sections if not item["shared"]),
                          key=lambda item: -item["size"]):
        if need is not None and covered >= need:
            break
        if place(section["size"], section["alignment"], item=section):
            covered += section["size"]

    for state in states:
        state["shared_end"] = (state["bss_end"] + 31) & ~31
    # The sizing link measures the shared pools inside the region too.
    if pool_bytes:
        for state in states:
            if state["shared_end"] + pool_bytes <= number(state["region"]["size"]):
                state["shared_end"] += pool_bytes
                state["pools"] = True
                covered += pool_bytes
                break
    for section in sorted((item for item in sections if item["shared"]),
                          key=lambda item: -item["size"]):
        if need is not None and covered >= need:
            break
        alignment = max(32, section["alignment"])
        for state in states:
            start = (state["shared_end"] + alignment - 1) & ~(alignment - 1)
            if start + section["size"] <= number(state["region"]["size"]):
                state["shared_end"] = start + section["size"]
                state["shared"].append(section)
                covered += section["size"]
                break
    return states


def strip_comments(text, assembly=False):
    """Comments replaced by blanks, keeping line numbers."""
    pattern = r"/\*.*?\*/|//[^\n]*" + (r"|@[^\n]*" if assembly else "")
    return re.sub(pattern, lambda m: re.sub(r"[^\n]", " ", m.group(0)), text, flags=re.S)


# Hook declarations carry instruction encodings (an expected or replacement
# word) that look like addresses; the tool checks those against the stock
# bytes itself, so literals inside a hook macro's argument list are exempt.
# FM_HOOK_ENTRY_ARGS ends in FM_HOOK_INSN and expects
# FM_STOCK_WORD(target), the target's own stock word.
HOOK_ARGS = re.compile(r"\b(?:FM_HOOK_(?:BL|B|WORD|WORD_AT|CODE_WORD|PTR|INSN|CALL)|fm_hook_(?:bl|b|word|code_word|insn|call)|FM_HOOK_ENTRY_ARGS|X70MOD_RECORD)\b[^\n]*")


def native_metadata_addresses(code):
    """Ignore only literal address fields in the unloaded native UI contract.

    Choice data, callbacks and arbitrary expressions keep ordinary lint rules.
    The compiler/Inventory validates the emitted observation metadata; this
    does not permit runtime pointers or patches elsewhere in a mod.
    """
    spans = []
    declarations = {'NATIVE_SETTING':(14,(2,10,12)), 'NATIVE_QFN_CONTAINER':(5,(1,3))}
    for match in re.finditer(r'\b(NATIVE_SETTING|NATIVE_QFN_CONTAINER)\s*\(', code):
        count, address_fields = declarations[match.group(1)]
        start, depth, arguments = match.end(), 1, []
        for position in range(start, len(code)):
            char = code[position]
            if char == '(':
                depth += 1
            elif char == ')':
                depth -= 1
            if depth == 0 or (char == ',' and depth == 1):
                arguments.append((start, position))
                start = position + 1
                if depth == 0:
                    break
        if depth or len(arguments) != count:
            continue
        for index in address_fields:
            begin, end = arguments[index]
            literal = re.fullmatch(r'\s*(0x[0-9a-fA-F]{6,8})\s*', code[begin:end])
            if literal:
                spans.append((begin+literal.start(1), begin+literal.end(1)))
    for begin, end in reversed(sorted(spans)):
        code = code[:begin] + ' '*(end-begin) + code[end:]
    return code


def lint(path, text):
    """Raw guest addresses and FUN_/DAT_ names outside comments and outside
    hook declarations, as "file:line: ..." messages."""
    code = strip_comments(text, assembly=str(path).endswith(".S"))
    code = native_metadata_addresses(code)
    code = HOOK_ARGS.sub(lambda m: re.sub(r"0x[0-9a-fA-F]{6,8}", lambda h: " " * len(h.group(0)), m.group(0)), code)
    return [f"{path}:{code.count(chr(10), 0, m.start()) + 1}: raw firmware address or name "
            f"'{m.group(0)}' (use stock symbol names, or \"allow_raw\": true in mod.json)"
            for m in RAW.finditer(code)]


# Shared libraries and shared mods build for every body, so the build reads
# all of their sources, headers and .def/.inc tables and refuses any
# Ghidra automatic name (FUN_, DAT_, PTR_, g_) or hex
# literal (any integer suffix) that the code uses as an address. A literal is
# an address when it sits in the operand of a pointer cast, in an assembly
# `=` load, in a comparison with an address-named value, or in the definition
# of a name that is address-named or used in one of those places, followed
# through the library's own macros, enums and assignments. Masks, hashes,
# magics and colors stay ordinary constants. Code a target selects
# (target_libs, soc_libs, target_sources, firmware-id directories, an
# implementation a wiring profile selects for its interface) is not
# shared; it may hold one body's addresses. A shared mod is one the
# fujimod.json feature set lists without a "targets" restriction.
# Ghidra's automatic names: FUN_/DAT_/PTR_ plus an address, and g_ plus eight hex digits.
STOCK_NAME = re.compile(r"\b(?:(?:FUN|DAT|PTR)_[0-9a-fA-F]+|g_[0-9a-fA-F]{8})\b")
HEX_LITERAL = re.compile(r"\b0[xX][0-9a-fA-F]{6,8}[uUlL]{0,3}\b")
IDENTIFIER = re.compile(r"\b[A-Za-z_]\w*\b")
PREVIEW_BLOCK = re.compile(
    r"^\s*#\s*(?:ifdef\s+FOCAL_PREVIEWS\b|if\s+FOCAL_PREVIEWS\b|"
    r"if\s+defined\s*(?:\(\s*FOCAL_PREVIEWS\s*\)|\s+FOCAL_PREVIEWS\b))"
)
PREPROCESSOR_CONDITIONAL = re.compile(r"^\s*#\s*(if|ifdef|ifndef|endif|else|elif)\b")
POINTER_CAST = re.compile(r"\(\s*(?:(?:const|volatile|struct|union|enum|unsigned|signed)\s+)*[A-Za-z_]\w*"
                          r"(?:\s+(?:const|volatile|int|long|short|char))*\s*\*[\s*]*(?:(?:const|volatile)\s*)*\)")
ADDRESS_NAME = re.compile(r"(?:^|_)(?:addr|address|mmio|reg|regs|register|registers|(?<!id_)base)(?:_|$)", re.I)
COMPARED_ADDRESS = re.compile(r"(?:^|_)(?:addr|address)(?:_|$)", re.I)
DEFINITION = re.compile(r"^[ \t]*#[ \t]*define[ \t]+(\w+)(?:\([^)\n]*\))?([^\n]*)"
                        r"|^[ \t]*\.(?:equ|set)[ \t]+(\w+)[ \t]*,([^\n]*)"
                        r"|\bconst\b[^;={}()]*?\b([A-Za-z_]\w*)(?:\[[^\]]*\])*[ \t]*=(?!=)([^;]*)", re.M)
ENUM_BODY = re.compile(r"\benum\b[^{;]*\{([^}]*)\}")
ENUM_MEMBER = re.compile(r"\b([A-Za-z_]\w*)\s*=\s*([^,]*)")
COMPARISON = re.compile(r"\b([A-Za-z_]\w*)\s*(?:<=?|>=?|==|!=)\s*(0[xX][0-9a-fA-F]{6,8}[uUlL]{0,3})\b"
                        r"|\b(0[xX][0-9a-fA-F]{6,8}[uUlL]{0,3})\s*(?:<=?|>=?|==|!=)\s*([A-Za-z_]\w*)\b")
# A mod's `preview/` sources are host-side Focal samples that
# tools.focalized_ui.preview compiles; the mod build never links them, so
# their stock artwork IDs are not shared code. Similarly `linux/` holds
# Linux-coprocessor helper sources built separately for the guest.
SHARED_SKIP = frozenset({"out", "gen", "preview", "tests", "linux", "__pycache__", "upstream"})
# Source files the shared-code lint reads: code, headers and the X-macro tables headers include.
SHARED_SUFFIXES = (".c", ".S", ".h", ".def", ".inc")


def catalog_manifests(libs=None):
    """(manifest, root) for every lib.json under `libs` and every mod.json
    beside it, outside SHARED_SKIP directories: the manifests a build step
    reads to tell shared parts from body-selected ones. A Ninja step that
    classifies parts declares all of them."""
    libs = Path(LIBS if libs is None else libs)
    manifests = [(path, libs) for path in sorted(libs.rglob("lib.json"))]
    manifests += [(path, libs.parent) for path in sorted(libs.parent.rglob("mod.json"))
                  if not path.is_relative_to(libs)]
    return [(path, root) for path, root in manifests if not SHARED_SKIP & set(path.relative_to(root).parts)]


@lru_cache(maxsize=8)
def _target_selected_libraries(libs):
    """Library names that only some bodies link: those a lib.json or mod.json
    selects through target_libs or soc_libs, the implementations a body's wiring
    profile selects for their interface, and libraries restricted by their own
    "targets", except those shared code also links unconditionally.

    A mod selects SoC libraries too (battery-registers' soc_libs picks exr2-boot-card
    for EXR II), so mods count as selectors as well as libraries. A wiring profile
    (targets/wiring/NAME.json) lists shared libraries as well, so only a part that
    sits in the wired library's service (its top folder) and declares the implementation
    layer counts.
    A name that a shared mod's or shared library's own "libs" lists builds for
    every body wherever else it is selected, so it is shared; the libraries a
    shared library lists are shared in turn."""
    selected = set()
    libs = Path(libs)
    for profile in sorted((libs.parent / "targets" / "wiring").glob("*.json")):
        for name, parts in mod_library_dependencies.read_wiring(profile).libs.items():
            for part in parts:
                manifest = libs / part / "lib.json"
                if part.startswith(name.split("/")[0] + "/") and manifest.is_file() \
                        and strict_json.load(manifest).get("layer") == "implementation":
                    selected.add(part)
    library_meta, mod_meta = {}, []
    for path, root in catalog_manifests(libs):
        meta = strict_json.load(path)
        if root == libs:
            library_meta[path.parent.relative_to(libs).as_posix()] = meta
        else:
            mod_meta.append((path.parent.name, meta))
        for key in ("target_libs", "soc_libs"):
            for dependencies in (meta.get(key) or {}).values():
                selected.update(dependencies)
    restricted = {name for name, meta in library_meta.items() if "targets" in meta}
    feature_set = libs.parent / "fujimod.json"
    features = set(strict_json.load(feature_set)["mods"]) if feature_set.is_file() else set()
    pending = [name for mod_name, meta in mod_meta if mod_name in features and "targets" not in meta
               for name in meta.get("libs") or ()]
    pending += [name for name, meta in library_meta.items() if name not in selected | restricted
                for name in meta.get("libs") or ()]
    unconditional = set()
    while pending:
        name = pending.pop()
        if name in unconditional or name in restricted:
            continue
        unconditional.add(name)
        pending += library_meta.get(name, {}).get("libs") or ()
    return frozenset((selected - unconditional) | restricted)


@lru_cache(maxsize=1)
def _firmware_ids():
    from tools import firmware_registry
    return frozenset(firmware_registry.entries())


def shared_library(item):
    """True for a library every body builds: not target- or SoC-selected and
    not under a firmware-id directory."""
    name = item.get("library")
    return bool(name) and name not in _target_selected_libraries(str(LIBS)) \
        and not _firmware_ids() & set(Path(name).parts)


@lru_cache(maxsize=1)
def _feature_set_mods():
    return frozenset(strict_json.load(MODS / "fujimod.json")["mods"])


def shared_mod(item):
    """True for a mod every body builds: in the fujimod.json feature set and
    without a "targets" restriction."""
    return "library" not in item and Path(item["directory"]).name in _feature_set_mods() \
        and firmware_scope(item["meta"]) is None


def shared_code(item):
    return shared_library(item) or shared_mod(item)


def shared_library_files(item, *, directories=None):
    """A shared library's or shared mod's own .c/.S/.h files and the .def/.inc
    tables they include, without nested
    libraries, firmware-id directories, target_sources, soc_sources and upstream code."""
    from decomp.tools.mod_source_files import record_directory

    root = item["directory"]
    exempt = {(root / source).resolve() for key in ("target_sources", "soc_sources")
              for sources in (item["meta"].get(key) or {}).values() for source in sources}
    files = []
    for directory, subdirs, names in os.walk(root):
        directory = Path(directory)
        subdirs[:] = sorted(name for name in subdirs if name not in SHARED_SKIP
                            and name not in _firmware_ids() and not (directory / name / "lib.json").exists())
        found = [directory / name for name in sorted(names)
                 if Path(name).suffix in SHARED_SUFFIXES and (directory / name).resolve() not in exempt]
        record_directory(directories, directory, found, root=root)
        files += found
    return files


CAST_OR_UNARY = re.compile(r"\s*(?:[-~!*&+]|\(\s*[A-Za-z_][\w\s]*\**\s*\)(?=\s*[\w(]))")
POSTFIX_MEMBER = re.compile(r"\s*(?:\.|->)\s*\w+")
POSTFIX_GROUP = re.compile(r"\s*[(\[]")
TOKEN = re.compile(r"\s*[\w.]+")


def _group_end(code, start):
    depth = 0
    for index in range(start, len(code)):
        depth += 1 if code[index] in "([" else -1 if code[index] in ")]" else 0
        if depth == 0:
            return index + 1
    return len(code)


def _operand_end(code, position):
    """End of the unary expression a pointer cast applies to."""
    while prefix := CAST_OR_UNARY.match(code, position):
        position = prefix.end()
    position = len(code) - len(code[position:].lstrip())
    if code.startswith("(", position):
        position = _group_end(code, position)
    elif token := TOKEN.match(code, position):
        position = token.end()
    while True:
        if member := POSTFIX_MEMBER.match(code, position):
            position = member.end()
        elif bracket := POSTFIX_GROUP.match(code, position):
            position = _group_end(code, bracket.end() - 1)
        else:
            return position


def strip_preview_blocks(code):
    """Remove FOCAL_PREVIEWS-only code from firmware address analysis."""
    lines = code.splitlines(keepends=True)
    depth = 0
    for index, line in enumerate(lines):
        directive = PREPROCESSOR_CONDITIONAL.match(line)
        if depth:
            if directive:
                if directive.group(1) in ("if", "ifdef", "ifndef"):
                    depth += 1
                elif directive.group(1) == "endif":
                    depth -= 1
            lines[index] = "\n" if line.endswith("\n") else ""
        elif PREVIEW_BLOCK.match(line):
            depth = 1
            lines[index] = "\n" if line.endswith("\n") else ""
    return "".join(lines)


def lint_shared_library(item):
    """Address literals and Ghidra automatic names in a shared library's or shared mod's files."""
    sources = {}
    for path in shared_library_files(item):
        code = strip_preview_blocks(strip_comments(path.read_text(), assembly=path.suffix == ".S"))
        code = native_metadata_addresses(code)
        sources[path] = HOOK_ARGS.sub(lambda m: re.sub(r"0[xX][0-9a-fA-F]+[uUlL]*", lambda h: " " * len(h.group(0)),
                                                       m.group(0)), code)
    definitions, used, flagged = {}, set(), []
    for path, code in sources.items():
        for match in DEFINITION.finditer(code):
            name = match.group(1) or match.group(3) or match.group(5)
            body = match.group(2) or match.group(4) or match.group(6) or ""
            start = match.start(2) if match.group(1) else match.start(4) if match.group(3) else match.start(6)
            definitions.setdefault(name, []).append((path, start, body))
        for enum in ENUM_BODY.finditer(code):
            for member in ENUM_MEMBER.finditer(enum.group(1)):
                definitions.setdefault(member.group(1), []).append(
                    (path, enum.start(1) + member.start(2), member.group(2)))
        used.update(name for name in definitions if ADDRESS_NAME.search(name))
        for cast in POINTER_CAST.finditer(code):
            end = _operand_end(code, cast.end())
            operand = code[cast.end():end]
            flagged += [(path, cast.end() + m.start(), m.group(0)) for m in HEX_LITERAL.finditer(operand)]
            used.update(IDENTIFIER.findall(operand))
        if path.suffix == ".S":
            for load in re.finditer(r"=\s*(0[xX][0-9a-fA-F]{6,8}\b|[A-Za-z_]\w*)", code):
                if HEX_LITERAL.fullmatch(load.group(1)):
                    flagged.append((path, load.start(1), load.group(1)))
                else:
                    used.add(load.group(1))
        for comparison in COMPARISON.finditer(code):
            name = comparison.group(1) or comparison.group(4)
            literal = 2 if comparison.group(1) else 3
            if COMPARED_ADDRESS.search(name):
                flagged.append((path, comparison.start(literal), comparison.group(literal)))
    pending = list(used)
    while pending:
        for path, start, body in definitions.get(pending.pop(), ()):
            flagged += [(path, start + m.start(), m.group(0)) for m in HEX_LITERAL.finditer(body)]
            names = set(IDENTIFIER.findall(body)) - used
            used |= names
            pending += names
    for path, code in sources.items():
        flagged += [(path, m.start(), m.group(0)) for m in STOCK_NAME.finditer(code)]
    owner, root = (f"shared library {item['library']}", LIBS) if "library" in item else (f"shared mod {item['name']}", MODS)
    return sorted({f"{path.resolve().relative_to(root.resolve())}:{sources[path].count(chr(10), 0, start) + 1}: firmware address "
                   f"'{literal}' in {owner} (use a stock symbol, a target field, or "
                   f"code selected through target_libs, soc_libs or target_sources)"
                   for path, start, literal in flagged})


def refuse_emulator_only(specs, mode):
    """A mod whose mod.json sets "emulator_only": true builds only in emulator mode; any
    other mode is refused before anything is produced."""
    if mode == "emulator":
        return
    for spec in specs:
        directory = (Path(spec) if "/" in spec else MODS / spec).resolve()
        path = directory / "mod.json"
        meta = strict_json.load(path) if path.is_file() else {}
        flag = meta.get("emulator_only", False)
        name = meta.get("name") or directory.name
        if type(flag) is not bool:
            raise ModError(f"mod {name}: emulator_only must be true or false")
        if flag:
            raise ModError(f"mod {name} is emulator only (\"emulator_only\": true in its mod.json); "
                           f"build mode {mode} is refused")


def _package_manifest(path):
    try:
        return mod_package_layout.read_manifest(path, MODS)
    except (OSError, ValueError) as error:
        raise ModError(str(error)) from error


def _package_sources(directory, architecture, meta, section=None):
    try:
        return mod_package_layout.admitted_sources(directory, architecture, meta, section)
    except ValueError as error:
        raise ModError(str(error)) from error


def load_mod(spec):
    """A mod by name (decomp/mods/NAME) or by directory path."""
    directory = (Path(spec) if "/" in spec else MODS / spec).resolve()
    path = directory / "mod.json"
    if not path.is_file():
        raise ModError(f"unknown mod {spec}: no {path}")
    meta = _package_manifest(path)
    name = meta.get("name") or directory.name
    sources = _package_sources(directory, "arm32", meta)
    for source in sources:
        if source.suffix not in (".c", ".S") or not source.is_file():
            raise ModError(f"mod {name}: source {source} is missing or not .c/.S")
    debug_sources = _debug_sources(meta, name, directory, sources, "mod")
    if meta.get("build", "setup-sram") != "setup-sram" or "build" in meta and not meta.get("targets"):
        raise ModError(f"mod {name}: \"build\" is \"setup-sram\" and only for a mod that lists \"targets\"")
    options = " ".join(f"-D{k}={v}" for k, v in sorted(defines(meta, name).items()))
    item = dict(name=name, directory=directory, meta=meta, sources=sources,
                layout=not mod_package_layout.selection_keys(meta), infer_libs="libs" not in meta,
                debug_sources=debug_sources,
                flags=" ".join(filter(None, [meta.get("flags", ""), options])),
                allow_raw=bool(meta.get("allow_raw")), libs=list(meta.get("libs", [])),
                lib_includes=[], aliases={})
    if item["allow_raw"] and shared_mod(item):
        raise ModError(f"mod {name}: allow_raw is only for mods outside the fujimod.json feature set or "
                       "restricted by \"targets\"; shared mods name firmware through stock symbols and "
                       "target fields")
    return item


OPTION_NAME = re.compile(r"FM_[A-Z0-9_]+")


def configurable(meta, owner):
    """A manifest's "configurable" options, {"FM_NAME": {"values": [int, ...], "default": int}}.
    A selection may set each to one of its values; unset options compile with the default."""
    declared = meta.get("configurable", {})
    if not isinstance(declared, dict):
        raise ModError(f"{owner}: configurable must map option names to declarations")
    if feature_key(meta, owner) is not None:
        if "FM_FEATURE_HIDDEN_DEFAULT" in declared:
            raise ModError(f"{owner}: FM_FEATURE_HIDDEN_DEFAULT belongs to its feature")
        # A profile hides a feature by default (lib/features).
        declared = {**declared, "FM_FEATURE_HIDDEN_DEFAULT": {"values": [0, 1], "default": 0}}
    for name, spec in declared.items():
        values = spec.get("values") if isinstance(spec, dict) else None
        if (not OPTION_NAME.fullmatch(name) or set(spec or ()) != {"values", "default"}
                or not isinstance(values, list) or not values or len(set(values)) != len(values)
                or any(type(value) is not int for value in values) or spec["default"] not in values
                or type(spec["default"]) is not int):
            raise ModError(f"{owner}: configurable {name} needs unique integer values and a default among them")
    return declared


def feature_key(meta, owner):
    """The stable key of a mod's "feature" (lib/features), or None."""
    feature = meta.get("feature")
    if feature is None:
        return None
    key = feature.get("key") if isinstance(feature, dict) else None
    if set(feature or ()) != {"key"} or type(key) is not int or not 0 < key < 1 << 31:
        raise ModError(f"{owner}: feature must be {{\"key\": a positive integer}}")
    if "libs" in meta and "features" not in meta["libs"]:
        raise ModError(f"{owner}: a feature links lib/features")
    return key


def defines(meta, owner):
    """Fixed "options", each configurable option's default and the feature key."""
    fixed = meta.get("options", {})
    key = feature_key(meta, owner)
    if key is not None:
        fixed = {**fixed, "FM_FEATURE_KEY": key}
    defaults = {name: spec["default"] for name, spec in configurable(meta, owner).items()}
    if set(fixed) & set(defaults):
        raise ModError(f"{owner}: {sorted(set(fixed) & set(defaults))} are both options and configurable")
    return {**fixed, **defaults}


def configure(items, options):
    """Apply a selection's (owner, ((name, value), ...)) option values to the loaded items
    they name. Every value must be one the owner's manifest declares."""
    by_name = {item["name"]: item for item in items}
    for owner, values in options:
        if owner not in by_name:
            continue
        item = by_name[owner]
        declared = configurable(item["meta"], owner)
        for name, value in values:
            if name not in declared or type(value) is not int or value not in declared[name]["values"]:
                raise ModError(f"{owner}: {name}={value!r} is not a declared configurable value")
            item["flags"] += f" -U{name} -D{name}={value}"
    return items


def _debug_sources(meta, name, directory, sources, kind):
    """Validate a manifest's debug-only source names against its sources."""
    names = meta.get("debug_sources", [])
    if not isinstance(names, list) or any(not isinstance(n, str) or not n for n in names):
        raise ModError(f"{kind} {name}: debug_sources must be a list of source names")
    if len(set(names)) != len(names):
        raise ModError(f"{kind} {name}: debug_sources lists a source twice")
    debug = [directory / n for n in names]
    for source in debug:
        if source not in sources:
            raise ModError(f"{kind} {name}: debug source {source.name} is not in sources")
    return debug


def _target_sources(item, target_name):
    """Append the sources a mod or library compiles only for this target.

    A manifest's target_sources maps a checked target name to source names,
    like the SD card backend's section entry: code one body compiles and
    another replaces. Without a target name the selection is skipped."""
    mapping = item["meta"].get("target_sources")
    if mapping is None:
        return item
    name = item["name"]
    if not isinstance(mapping, dict) or not mapping:
        raise ModError(f"{name}: target_sources must be a nonempty target-to-sources map")
    for target, sources in mapping.items():
        if not isinstance(target, str) or not target:
            raise ModError(f"{name}: target_sources contains an invalid target name")
        if (not isinstance(sources, list)
                or any(not isinstance(source, str) or not source for source in sources)
                or len(set(sources)) != len(sources)):
            raise ModError(f"{name}: target_sources[{target!r}] must be a list of unique source names")
    if not target_name:
        return item
    for source_name in mapping.get(target_name, ()):
        source = (item["directory"] / source_name).resolve()
        if source.suffix not in (".c", ".S") or not source.is_file():
            raise ModError(f"{name}: target source {source_name} is missing or not .c/.S")
        if source not in item["sources"]:
            item["sources"].append(source)
    return item


def _soc_sources(item, target):
    """Append a library's "soc_sources" for the checked target's processor."""
    if item["meta"].get("soc_sources") is None:
        return item
    if not isinstance(target, dict) or not isinstance(target.get("firmware"), str):
        raise ModError(f"{item['name']}: SoC-selected sources require a checked target firmware")
    try:
        item["sources"] += mod_package_layout.soc_sources(
            item["directory"], item["meta"], _catalog_soc_id(target["firmware"]), selected=item["sources"])
    except ValueError as error:
        raise ModError(f"{item['name']}: {error}") from error
    return item


def select_architecture(item, architecture):
    """Apply a manifest's AArch64 section to a loaded mod or library.

    A manifest whose shared sources hold A32-only code (inline assembly,
    Thumb, coprocessor access) lists the files and library dependencies an
    AArch64 build compiles instead: "aarch64": {"sources": [...], "libs": [...],
    "debug_sources": [...], "include": "path"}; libraries can also replace
    "target_fields". Each key replaces the default. mod_dependencies selects requires_mods
    before expanding the dependency graph.
    A32 builds never read the section. It selects code by instruction set
    only: body- and firmware-specific code stays in target_sources and
    target_libs, and the architecture opt-in stays in "architectures"."""
    if architecture not in mod_package_layout.ARCHITECTURES:
        raise ModError("Unknown compiler architecture: " + str(architecture))
    meta = item["meta"]
    section = meta.get("aarch64") if architecture == "aarch64" else None
    item.pop("architecture_include", None)
    include = item["directory"] / "arch" / architecture / "include"
    if architecture == "aarch64" and include.is_dir():
        item["architecture_include"] = include
    if section is None:
        item["libs"] = list(meta.get("libs", []))
        item["sources"] = _package_sources(item["directory"], architecture, meta)
        item["architecture"] = architecture
        item["infer_libs"] = "libs" not in meta
        return item
    name, kind = item["name"], "library" if "library" in item else "mod"
    keys = mod_package_layout.AARCH64_LIBRARY_KEYS if "library" in item else mod_package_layout.AARCH64_MOD_KEYS
    if not isinstance(section, dict) or not section or set(section) - keys:
        raise ModError(f"{kind} {name}: aarch64 must map supported keys ({', '.join(sorted(keys))}) to values")
    for key, names in section.items():
        if key == "include":
            if not isinstance(names, str) or not names or Path(names).is_absolute():
                raise ModError(f"{kind} {name}: aarch64.include must be a relative directory")
            directory = item["directory"].resolve()
            include = (directory / names).resolve()
            if not include.is_relative_to(directory) or not include.is_dir():
                raise ModError(f"{kind} {name}: aarch64.include must name an existing directory inside the component")
            item["architecture_include"] = include
            continue
        if key == "feature":
            if names is not False or kind != "mod" or not item["meta"].get("feature"):
                raise ModError(f"{kind} {name}: aarch64.feature may only be false, in a mod with a feature key")
            continue
        if (not isinstance(names, list) or any(not isinstance(n, str) or not n for n in names)
                or len(set(names)) != len(names)):
            raise ModError(f"{kind} {name}: aarch64.{key} must be a list of unique names")
    sources = _package_sources(item["directory"], architecture, meta, section)
    for source in sources:
        if source.suffix not in (".c", ".S") or not source.is_file():
            raise ModError(f"{kind} {name}: aarch64 source {source} is missing or not .c/.S")
    item["sources"] = sources
    item["architecture"] = architecture
    item["infer_libs"] = "libs" not in section and "libs" not in meta
    item["debug_sources"] = _debug_sources({**item["meta"], **section}, name, item["directory"],
                                           item["sources"], kind)
    item["libs"] = list(section.get("libs", meta.get("libs", [])))
    return item


def mode_sources(item, build_mode):
    """Sources compiled for a build mode; debug-only sources stay out of release."""
    if item.get("meta", {}).get("debug_only") and build_mode != "debug":
        raise ModError(f"{item['name']} requires --build-mode debug")
    if build_mode in ("release", "inspection"):
        directory = item.get("directory")
        debug = {(directory / source) if isinstance(source, str) and directory else source
                 for source in item.get("debug_sources", ())}
        return [source for source in item["sources"] if source not in debug]
    return list(item["sources"])


def mod_dependencies(meta, name, target_name=None):
    """Resolve the target's base dependencies, then add target-specific requirements."""
    dependencies = meta.get("requires_mods", [])
    section = meta.get("aarch64")
    if target_name and isinstance(section, dict) and "requires_mods" in section and _aarch64_target(target_name):
        dependencies = section["requires_mods"]
    if target_name and any("requires_mods" in meta.get(family, {}) for family in ("xpp", "xp4")):
        from decomp.tools import mod_sd_card_a7
        if _target_backend(target_name) in ("xpp", "xp4"):
            body = mod_sd_card_a7.body_for_target(target_name)
            dependencies = mod_sd_card_a7.mod_specification(body, dict(meta, name=name), target_name).get(
                "requires_mods", dependencies)
    if (not isinstance(dependencies, list)
            or any(not isinstance(dep, str) or not dep for dep in dependencies)
            or len(set(dependencies)) != len(dependencies)):
        raise ModError(f"mod {name}: requires_mods must be a list of unique mod names")
    mapping = meta.get("target_requires_mods")
    if mapping is None:
        return list(dependencies)
    if not isinstance(mapping, dict) or not mapping:
        raise ModError(f"mod {name}: target_requires_mods must be a nonempty target-to-mod-list map")
    for target, names in mapping.items():
        if (not isinstance(target, str) or not target or not isinstance(names, list)
                or any(not isinstance(dep, str) or not dep for dep in names)
                or len(set(names)) != len(names)):
            raise ModError(f"mod {name}: target_requires_mods[{target!r}] must be a list of unique mod names")
    extra = mapping.get(target_name, []) if target_name else []
    return list(dependencies) + [dep for dep in extra if dep not in dependencies]


def resolve_mods(specs, target_name=None):
    """Load selected mods and their requires_mods closure, dependencies first.
    With target_name, a mod's target_requires_mods entry for that target joins the closure."""
    selected = [_target_sources(load_mod(spec), target_name) for spec in specs]
    loaded = {item["name"]: item for item in selected}
    if len(loaded) != len(selected):
        raise ModError("a mod is listed twice")
    ordered, visited = [], set()

    def visit(item, chain=()):
        name = item["name"]
        if name in chain:
            raise ModError("mod dependency cycle: " + " -> ".join((*chain, name)))
        if name in visited:
            return
        dependencies = mod_dependencies(item["meta"], name, target_name)
        for dependency in dependencies:
            if dependency not in loaded:
                implementation = _target_sources(load_mod(dependency), target_name)
                if implementation["name"] != dependency:
                    raise ModError(f"mod {name}: required mod {dependency} has a different name")
                loaded[dependency] = implementation
            visit(loaded[dependency], (*chain, name))
        visited.add(name)
        ordered.append(item)

    for item in selected:
        visit(item)
    return ordered


def refuse_other_firmware(items, target_name):
    """Refuse a diagnostic or candidate mod pinned to a firmware other than this target."""
    for item in items:
        try:
            pinned = pinned_firmware(item["meta"])
        except ValueError as error:
            raise ModError(f"mod {item['name']}: {error}") from error
        if pinned not in (None, target_name):
            raise ModError(f"mod {item['name']} is written for {pinned} only, not {target_name}")


def load_lib(name):
    """A library (decomp/mods/lib/NAME/lib.json) as an internal mod named
    lib-NAME: sources compiled like a mod's, include/ added to the include
    path of every mod that lists it, "aliases" {standard name: stock symbol}
    provided to the link, "libs" its own dependencies. An explicit empty
    "sources" list selects headers/assets only, as it does for a mod."""
    directory = (LIBS / name).resolve()
    path = directory / "lib.json"
    if not path.is_file():
        raise ModError(f"unknown library {name}: no {path}")
    meta = _package_manifest(path)
    if meta.get("allow_raw") and shared_library(dict(library=name)):
        raise ModError(f"library {name}: allow_raw is only for code a target selects (target_libs, "
                       "soc_libs, a firmware-id directory or an implementation a wiring profile selects); "
                       "shared libraries name firmware through stock symbols and target fields")
    sources = _package_sources(directory, "arm32", meta)
    for source in sources:
        if source.suffix not in (".c", ".S") or not source.is_file():
            raise ModError(f"library {name}: source {source} is missing or not .c/.S")
    return dict(name=LIB_PREFIX + name, directory=directory, meta=meta, sources=sources,
                layout=not mod_package_layout.selection_keys(meta), infer_libs="libs" not in meta,
                boot_files=_boot_files(meta, name),
                debug_sources=_debug_sources(meta, name, directory, sources, "library"),
                flags=" ".join(filter(None, [meta.get("flags", ""), *(
                    f"-D{k}={v}" for k, v in sorted(defines(meta, LIB_PREFIX + name).items()))])),
                allow_raw=bool(meta.get("allow_raw")), libs=list(meta.get("libs", [])),
                lib_includes=[], aliases=dict(meta.get("aliases", {})), library=name)


BOOT_FILE_PATH_SIZE = 52  # lib/boot-files: struct fm_boot_file path[]


def _boot_files(meta, name):
    """A library's "boot_files": SD card files the SD boot loader reads before
    stock runs, each {"path": "FUJIMOD/SETTINGS.JSN", "max_bytes": 8192}."""
    files = meta.get("boot_files", [])
    if not isinstance(files, list):
        raise ModError(f"library {name}: boot_files must be a list")
    for item in files:
        path = item.get("path") if isinstance(item, dict) else None
        size = item.get("max_bytes") if isinstance(item, dict) else None
        if (set(item) != {"path", "max_bytes"} or not isinstance(path, str) or not path.isascii()
                or not 0 < len(path) < BOOT_FILE_PATH_SIZE or path.startswith("/")
                or not isinstance(size, int) or not 0 < size <= 0x10000):
            raise ModError(f"library {name}: boot file {item!r} needs a relative ASCII path "
                           f"under {BOOT_FILE_PATH_SIZE} bytes and max_bytes up to 64 KiB")
    return [dict(item) for item in files]


def _target_libraries(item, target, *, required):
    """Select an item's explicit target-specific dependencies."""
    meta = item.get("meta", {})
    if meta.get("target_libs") is not None and (
            not isinstance(target, dict) or not isinstance(target.get("name"), str)):
        raise ModError(f"{item['name']}: target-selected libraries require a checked target")
    try:
        return mod_library_dependencies.selection(
            meta, "target_libs", target.get("name") if isinstance(target, dict) else None,
            required=required)
    except mod_library_dependencies.MissingSelection as error:
        raise TargetLibraryError(item["name"], f"{item['name']}: {error}") from error
    except mod_library_dependencies.SelectionError as error:
        raise ModError(f"{item['name']}: {error}") from error


def _catalog_soc_id(firmware_id):
    """Resolve a target firmware ID through its catalog body to the SoC ID."""
    if not isinstance(firmware_id, str) or not firmware_id:
        raise ModError("SoC-selected libraries require a target firmware ID")
    firmware_records = []
    try:
        for path in sorted((CATALOG / "firmware").glob("*/*/firmware.json")):
            try:
                record = json.loads(path.read_text())
            except (OSError, ValueError) as error:
                raise ModError(f"cannot read firmware catalog record {path}: {error}") from error
            if record.get("id") == firmware_id:
                firmware_records.append((path, record))
    except OSError as error:
        raise ModError(f"cannot read firmware catalog for {firmware_id}: {error}") from error
    if not firmware_records:
        raise ModError(f"firmware catalog has no record for {firmware_id}")
    if len(firmware_records) != 1:
        raise ModError(f"firmware catalog has multiple records for {firmware_id}")
    firmware_path, firmware = firmware_records[0]
    body_id = firmware.get("body_id")
    if not isinstance(body_id, str) or not body_id:
        raise ModError(f"{firmware_path}: missing body_id for {firmware_id}")
    body_path = CATALOG / "bodies" / body_id / "body.json"
    try:
        body = json.loads(body_path.read_text())
    except (OSError, ValueError) as error:
        raise ModError(f"cannot read body catalog record {body_path}: {error}") from error
    if body.get("id") != body_id:
        raise ModError(f"{body_path}: body ID does not match {body_id}")
    soc_id = body.get("soc_id")
    if not isinstance(soc_id, str) or not soc_id:
        raise ModError(f"{body_path}: missing soc_id for {firmware_id}")
    return soc_id


def _wired_libraries(item, wiring, target):
    """The dependencies the body's wiring profile lists for a library, refusing a
    library that its processor takes only from the profile ("wired_socs")."""
    meta = item.get("meta", {})
    generation = None
    if meta.get("wired_socs") is not None:
        if not isinstance(target, dict) or not isinstance(target.get("firmware"), str):
            raise ModError(f"{item['name']}: wired libraries require a checked target firmware")
        generation = _catalog_soc_id(target["firmware"])
    try:
        return mod_library_dependencies.wired_libraries(
            meta, wiring, item.get("library"), generation=generation,
            target_name=target.get("name") if isinstance(target, dict) else None)
    except mod_library_dependencies.MissingSelection as error:
        raise TargetLibraryError(item["name"], f"{item['name']}: {error}") from error
    except mod_library_dependencies.SelectionError as error:
        raise ModError(f"{item['name']}: {error}") from error


def _library_dependencies(item, target, *, library=True):
    """Apply manifest selection using the checked target's catalog SoC."""
    meta = item.get("meta", {})
    target_name = target.get("name") if isinstance(target, dict) else None
    if meta.get("target_libs") is not None and not isinstance(target_name, str):
        raise ModError(f"{item['name']}: target-selected libraries require a checked target")
    generation = None
    if meta.get("soc_libs") is not None:
        if not isinstance(target, dict) or not isinstance(target.get("firmware"), str):
            raise ModError(f"{item['name']}: SoC-selected libraries require a checked target firmware")
        generation = _catalog_soc_id(target["firmware"])
    try:
        return mod_library_dependencies.dependencies(
            meta, generation=generation, target_name=target_name,
            library=library, base_libs=item["libs"], family_sections=False)
    except mod_library_dependencies.MissingSelection as error:
        raise TargetLibraryError(item["name"], f"{item['name']}: {error}") from error
    except mod_library_dependencies.SelectionError as error:
        raise ModError(f"{item['name']}: {error}") from error


def _target_field_values(lib, target):
    """Validate and return the target values a selected library declares."""
    meta = lib["meta"]
    fields = meta.get("target_fields")
    architecture = lib.get("architecture")
    if architecture is None and isinstance(target, dict):
        architecture = target.get("arch")
    if architecture == "aarch64":
        fields = meta.get("aarch64", {}).get("target_fields", fields)
    scoped = meta.get("firmware_target_fields")
    if scoped is not None:
        if (not isinstance(scoped, dict)
                or any(not isinstance(names, list) for names in scoped.values())):
            raise ModError(f"{lib['name']}: firmware_target_fields must map a firmware id to a list of field names")
        firmware = target.get("firmware") if isinstance(target, dict) else None
        fields = [*(fields or []), *scoped.get(firmware, [])]
    if fields is None:
        return {}
    if (not isinstance(fields, list)
            or any(not isinstance(field, str) or not field for field in fields)
            or len(set(fields)) != len(fields)):
        raise ModError(f"{lib['name']}: target_fields must be a list of unique field names")
    if not isinstance(target, dict):
        raise TargetInputError(lib["name"], f"{lib['name']}: target fields require a checked target")
    values = {}
    for field in fields:
        if field not in target:
            raise TargetInputError(lib["name"], f"{lib['name']}: missing target field {field}")
        value = target[field]
        if isinstance(value, list):
            parsed = []
            for element in value:
                try:
                    item = number(element)
                except (TypeError, ValueError):
                    item = None
                if type(item) is not int or not 0 <= item <= 0xFFFFFFFF:
                    raise TargetInputError(lib["name"], f"{lib['name']}: invalid target field {field}")
                parsed.append(item)
            values[field] = parsed
            continue
        try:
            parsed = number(value)
        except (TypeError, ValueError):
            parsed = None
        if type(parsed) is not int or not 0 <= parsed <= 0xFFFFFFFF:
            raise TargetInputError(lib["name"], f"{lib['name']}: invalid target field {field}")
        values[field] = parsed
    return values


def library_target_header(item, target):
    """Return a library's namespaced target header name and contents, if any."""
    if not item.get("library"):
        return None
    values = _target_field_values(item, target)
    if not values:
        return None
    prefix = re.sub(r"\W+", "_", item["library"]).strip("_").upper()
    header_name = prefix.lower() + "_target.generated.h"
    guard = prefix + "_TARGET_GENERATED_H"
    lines = [f"#ifndef {guard}", f"#define {guard}", ""]
    for field, value in values.items():
        macro_field = re.sub(r"\W+", "_", field).strip("_").upper()
        if isinstance(value, list):
            lines.append(f"#define {prefix}_{macro_field}_COUNT {len(value)}u")
            if not value:       # a body with none: the count alone, C has no empty array
                continue
            lines.append("#ifndef __ASSEMBLER__")
            lines.append(f"static const unsigned int {prefix}_{macro_field}[] = {{")
            lines.append("    " + ", ".join(f"0x{item:08x}u" for item in value))
            lines.append("};")
            lines.append("#endif")
        else:
            lines.append(f"#define {prefix}_{macro_field} 0x{value:08x}u")
    lines.extend(["", "#endif", ""])
    return header_name, "\n".join(lines)


def _generate_library_target_headers(mods, work, target):
    """Emit namespaced target constants into each selected library's gen dir."""
    for item in mods:
        header = library_target_header(item, target)
        if header is None:
            continue
        header_name, text = header
        destination = Path(work) / "src-gen" / item["name"] / header_name
        destination.parent.mkdir(parents=True, exist_ok=True)
        build.write_if_changed(destination, text)


def _not_a_feature_here(item, architecture):
    """A mod's AArch64 section may say `"feature": false`: the mod declares no HIDE FEATURES row on
    AArch64 bodies, so it links no lib/features there (the section's own libs then leave it out)."""
    section = item.get("meta", {}).get("aarch64")
    return architecture == "aarch64" and isinstance(section, dict) and section.get("feature") is False


def required_target_libs(target):
    """Platform parts a body needs in every image, whatever is selected: a part that
    keeps stock out of memory the image occupies. Every mod's closure carries them."""
    required = target.get("required_libs", []) if isinstance(target, dict) else []
    if not isinstance(required, list) or any(not isinstance(name, str) for name in required) \
            or len(set(required)) != len(required):
        raise ModError("target required_libs must be a list of unique library names")
    return required


def resolve_libs(mods, *, target=None, compiler_runtime=COMPILER_RUNTIME, architecture="arm32", layout_inputs=None,
                 boot_events=True):
    """Libraries the mods need, dependencies first; sets each mod's and
    library's lib_includes (the include directories it may use).
    The AArch64 backend passes None instead of selecting A32's __aeabi runtime,
    and architecture="aarch64" to apply each library's aarch64 section.
    Target-specific dependencies require the checked target manifest.
    """
    loaded, order = {}, []
    missing = []
    thumb = architecture == "arm32" and thumb_target(target)
    required = required_target_libs(target)
    headers = mod_package_layout.PublicHeaders(LIBS, inputs=layout_inputs)
    try:
        path = mod_library_dependencies.wiring_path(MODS, target) if isinstance(target, dict) else None
        wiring = mod_library_dependencies.read_wiring(path, boot_events=boot_events)
    except (OSError, ValueError) as error:
        raise ModError(str(error)) from error

    def dependencies_for(item, *, library=True):
        wired = _wired_libraries(item, wiring, target) if library else None
        if wired is not None:
            item["libs"] = list(wired)
        elif item.get("infer_libs", item.get("layout", False)):
            try:
                private = mod_package_layout.private_include_dirs(item["directory"], item["meta"])
                item["libs"] = headers.dependencies(item["directory"], item["sources"], architecture,
                                                    stock=bool(item["meta"].get("stock_package")),
                                                    private_includes=private)
            except (OSError, ValueError) as error:
                raise ModError(str(error)) from error
        # A body's wiring list is its selection: the library's target_libs
        # still add an entry for the body, but none is required.
        dependencies = _library_dependencies(item, target, library=library and wired is None)
        if not library and item.get("meta", {}).get("feature") and "features" not in dependencies \
                and not _not_a_feature_here(item, architecture):
            raise ModError(f"{item['name']}: a feature links lib/features")
        return dependencies

    def visit(name, chain=()):
        if name in chain:
            raise ModError("library dependency cycle: " + " -> ".join((*chain, name)))
        if name not in loaded:
            lib = _soc_sources(_target_sources(select_architecture(load_lib(name), architecture),
                                               target.get("name") if isinstance(target, dict) else None),
                               target)
            if name in wiring.sources:
                lib["sources"] = [lib["directory"] / source for source in wiring.sources[name]]
            try:
                dependencies = dependencies_for(lib)
            except TargetLibraryError as error:
                missing.extend(error.reasons)
                dependencies = list(lib["libs"])
            try:
                _target_field_values(lib, target)
            except TargetInputError as error:
                missing.append(dict(kind="resource", owner=error.owner, message=str(error)))
            for dep in dependencies:
                visit(dep, (*chain, name))
            lib["direct_libs"] = [LIB_PREFIX + dep for dep in dependencies]
            if lib["meta"].get("layer") == "interface":
                lib["providers"] = [LIB_PREFIX + dep for dep in dependencies
                                    if dep.startswith(name + "/") and loaded[dep]["meta"].get("layer") == "implementation"]
            else:
                # A wiring package may select an implementation's own provider.
                lib["providers"] = [LIB_PREFIX + dep for dep in dependencies
                                    if dep.startswith(name + "/")
                                    and (dep not in lib["libs"] or
                                         lib["meta"].get("layer") == loaded[dep]["meta"].get("layer") == "implementation")]
            try:
                mod_library_dependencies.check_provider(
                    lib["meta"], lib["providers"], target.get("name") if isinstance(target, dict) else None)
            except mod_library_dependencies.MissingSelection as error:
                missing.append(dict(kind="resource", owner=lib["name"], message=f"{lib['name']}: {error}"))
            lib["lib_includes"] = closure(dependencies) + [lib["name"]]   # own include and selected deps
            loaded[name] = lib
            order.append(lib)
        return loaded[name]

    def closure(names):
        result = []
        for n in names:
            lib = visit(n)
            for inc in [*lib["lib_includes"], lib["name"]]:
                if inc not in result:
                    result.append(inc)
        return result
    for mod in mods:
        if "directory" in mod and architecture != "arm32" and mod.get("architecture") != architecture:
            target_name = target.get("name") if isinstance(target, dict) else None
            _target_sources(select_architecture(mod, architecture), target_name)
        dependencies = dependencies_for(mod, library=False)
        mod["direct_libs"] = [LIB_PREFIX + dep for dep in dependencies]
        mod["lib_includes"] = closure([*([compiler_runtime] if compiler_runtime else []),
                                       *required, *dependencies])
    for item in (*mods, *order):
        item["thumb_target"] = thumb
    if missing:
        error = TargetLibraryError(missing[0]["owner"], missing[0]["message"])
        error.reasons = missing
        error.libraries = order
        raise error
    return order


def required_target_mods(target, selected, mode):
    """Mandatory target policy, resolved independently of the user's mod selection.

    An explicit selection may include the canonical implementation once, but
    a different directory cannot impersonate it by reusing its name.
    """
    requirements = target.get("required_mods", {})
    if not isinstance(requirements, dict):
        raise ModError("target required_mods must map build modes to mod names")
    required = requirements.get(mode, [])
    if not isinstance(required, list) or any(not isinstance(n, str) for n in required) \
            or len(set(required)) != len(required):
        raise ModError("target required_mods must be a list of unique mod names")
    result = []
    by_name = {m["name"]: m for m in selected}
    for name in required:
        implementation = load_mod(name)
        if name != implementation["name"] or implementation["directory"] != (MODS / name).resolve():
            raise ModError(f"target required mod {name} must name its canonical mod directory")
        if name in by_name:
            if by_name[name]["directory"] != implementation["directory"]:
                raise ModError(f"target required mod {name} cannot be replaced by another directory")
        else:
            result.append(implementation)
    closure = resolve_mods([str(item["directory"]) for item in [*selected, *result]], target.get("name"))
    return [item for item in closure if item["name"] not in by_name]


def trusted_stock_choice_sources():
    return {(LIBS / name).resolve() for name in
            ('resources/settings.c', 'resources/include/x70_mod_settings.h')}


def lint_stock_choices(path, text):
    """Persistence declarations are mandatory, including in allow_raw mods."""
    code = strip_comments(text, assembly=path.suffix == '.S')
    patterns = [r'\bx70_stock_choice_override(?:_register)?\b']
    if path.resolve() not in trusted_stock_choice_sources():
        patterns += [r'\bx70_stock_choice_enroll\b',
                     r'\bstruct\s+x70_persistent_stock_choice\s+(?!\s*\*)\w+']
    return [f"{path}:{code.count(chr(10), 0, match.start()) + 1}: "
            "stock-choice registration must use X70_STOCK_CHOICE with a stable settings key and value names"
            for pattern in patterns for match in re.finditer(pattern, code)]


CROSS_CORE_DEFINITION = re.compile(r"\bFM_CROSS_CORE\b(?!_)\s*(?P<next>[^\s])")


def lint_cross_core(path, text):
    """FM_CROSS_CORE objects are zero-initialized: their section holds no bytes,
    and the compiler drops an initializer there without a word."""
    code = strip_comments(text, assembly=path.suffix == '.S')
    if path.name == 'fm_mod_declarations.h':
        return []
    return [f"{path}:{code.count(chr(10), 0, match.start()) + 1}: an FM_CROSS_CORE object is zero-initialized; "
            "set its value at runtime (decomp/mods/CROSS_CORE.md, \"Placement\")"
            for match in CROSS_CORE_DEFINITION.finditer(code) if match['next'] == '=']


@lru_cache(maxsize=8192)
def _lint_file(path, text, raw_path, check_stock):
    problems = lint_stock_choices(path, text) if check_stock else []
    problems += lint_cross_core(path, text)
    if raw_path is not None:
        problems += lint(raw_path, text)
    return tuple(problems)


def lint_source_scopes(item, *, directories=None):
    """Yield each source, its raw-lint display path, and its stock-choice scope."""
    from decomp.tools.mod_source_files import record_directory

    paths = set(item['sources'])
    for directory, subdirs, files in os.walk(item['directory']):
        subdirs[:] = [name for name in subdirs if name not in ('out', 'gen', 'tests', '__pycache__')]
        directory = Path(directory)
        headers = [directory / name for name in sorted(files) if name.endswith('.h')]
        record_directory(directories, directory, headers, root=item['directory'])
        paths.update(headers)
    raw = set() if item['allow_raw'] or shared_code(item) else {
        path for path in item['directory'].iterdir() if path.suffix in ('.c', '.S', '.h')}
    for path in sorted(paths | raw):
        display = path.relative_to(item['directory'].parent) if path in raw else None
        yield path, display, path in paths


def lint_mod(mod):
    problems = []
    for path, display, check_stock in lint_source_scopes(mod):
        problems.extend(_lint_file(path, path.read_text(), display, check_stock))
    if shared_code(mod):
        problems.extend(lint_shared_library(mod))
    return problems


def list_mods():
    for path in sorted(LIBS.glob("*/lib.json")):
        meta = strict_json.load(path)
        print(f"lib {path.parent.name}: {meta.get('description', '')}")
    for path in sorted(MODS.glob("*/mod.json")):
        meta = strict_json.load(path)
        print(f"{meta.get('name', path.parent.name):<20} {meta.get('description', '')}")


def out_dir(spec, mode):
    """Default build output directory: <mod directory>/out/<mode> of the first mod."""
    return load_mod(spec)["directory"] / "out" / mode


def _ninja_cli_output(specs, output_root, *, target, mode, region, in_place, nonce, build_mode, require_all,
                      replace_stock_region_sha256=None, default_flags=None, candidate_region=None):
    """Return the shared target or export a fresh, writable copy."""
    from decomp.tools import mod_ninja

    try:
        generation = mod_ninja.build(mod_ninja.Request(
            tuple(specs), target=target, mode=mode, region=region, in_place=in_place, nonce=nonce,
            build_mode=build_mode, require_all=require_all,
            replace_stock_region_sha256=replace_stock_region_sha256, default_flags=default_flags,
            candidate_region=candidate_region))
        return _ninja_cli_export(generation, output_root)
    except (mod_ninja.mod.ModError, OSError, ValueError, subprocess.CalledProcessError) as error:
        raise ModError(str(error)) from error


def _ninja_cli_export(generation, output_root):
    """Export an immutable target only when a CLI caller requests a writable copy."""
    from decomp.tools.ninja_artifacts import clone_generation

    if output_root is None:
        return generation
    output_root = Path(output_root).absolute()
    output_root.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=f".{output_root.name}-", dir=output_root.parent) as temporary:
        staging = Path(temporary)
        output = staging.with_name(staging.name[1:])
        clone_generation(generation, staging / "build").rename(output)
    return output


def _arm32_cli_request(args):
    if args.mode not in ("image", "runtime") or args.check:
        return False
    from decomp.tools.mod_ninja import arm32_target_policy

    return arm32_target_policy(args.target) is not None


def _aarch64_target(name):
    target = MODS / "targets" / f"{name}.json"
    return target.is_file() and strict_json.load(target).get("arch") == "aarch64"


def _aarch64_cli_request(args):
    if (args.mode not in ("emulator", "runtime", "image", "card", "payload") or args.check
            or args.candidate_region is not None):
        return False
    return _aarch64_target(args.target)


def _card_cli_output(specs, destination, *, target, region, require_all, xpp_defines=()):
    """Return the target's SD card Ninja generation or export to the exact requested path."""
    from decomp.tools import mod_ninja
    from decomp.tools.ninja_artifacts import clone_generation

    try:
        if destination is not None and os.path.lexists(destination):
            raise FileExistsError(f"output already exists: {destination}")
        generation = mod_ninja.build(mod_ninja.Request(
            tuple(specs), target=target, region=region, require_all=require_all,
            xpp_defines=tuple(xpp_defines)))
        return generation if destination is None else clone_generation(generation, destination)
    except (mod_ninja.mod.ModError, OSError, ValueError, subprocess.CalledProcessError) as error:
        raise ModError(str(error)) from error


def test_files(names=()):
    """decomp/mods/<mod>/tests/test_*.py of the named mods ("lib": the framework
    tests), or of every mod and lib."""
    if names:
        directories = []
        for name in names:
            directory = MODS / "lib" if name == "lib" else load_mod(name)["directory"]
            if not sorted((directory / "tests").glob("test_*.py")):
                raise ModError(f"{name} has no tests ({directory / 'tests'}/test_*.py)")
            directories.append(directory)
    else:
        directories = [p.parent for p in sorted(MODS.glob("*/mod.json"))] + [MODS / "lib"]
    return [path for directory in directories for path in sorted((directory / "tests").glob("test_*.py"))]


def test_suite(names=(), loader=None):
    """One unittest suite of test_files(names), each file imported by its qualified name."""
    import importlib
    import unittest
    loader = loader or unittest.defaultTestLoader
    suite = unittest.TestSuite()
    for path in test_files(names):
        parts = path.resolve().relative_to(ROOT.resolve()).with_suffix("").parts
        module = importlib.import_module(".".join(part.replace("-", "_") for part in parts))
        suite.addTests(loader.loadTestsFromModule(module))
    return suite


def run_tests(names=(), verbosity=1):
    import unittest
    result = unittest.TextTestRunner(verbosity=verbosity).run(test_suite(names))
    return result.wasSuccessful()


def load_target(name):
    """Target description and the stock unit binaries, hash-checked against
    the target firmware's registry mapping (tools/firmware_registry.py)."""
    from tools import firmware_registry
    target = strict_json.load(MODS / "targets" / f"{name}.json")
    try:
        firmware = firmware_registry.load(target["firmware"])
        mapped = firmware_registry.mapped_manifest(firmware)
    except firmware_registry.RegistryError as error:
        raise ModError(str(error))
    if target.get('symbol_map') or not firmware["decomp"]["matching"]:
        from decomp.tools import mod_port
        try:
            target, stocks, _, _ = mod_port.load_target(name)
            mod_port.require_region(target)
            return target, stocks
        except (stock_code.SymbolError, firmware_registry.RegistryError) as error:
            raise ModError(str(error)) from error
    if firmware["source"]["sha256"] != target["firmware_sha256"] or \
            mapped["source_sha256"] != target["firmware_sha256"]:
        raise ModError(f"{firmware['paths']['mapped']} is from {mapped['source_sha256']}, target {name} "
                       f"expects {target['firmware_sha256']}")
    entries = {Path(s["file"]).stem: s for s in mapped["sections"]}
    stocks = []
    # The stock unit binaries are the matching build's inputs, which name
    # firmware/mapped files directly. The kernels' are included, as a ported
    # target's stream map includes them, so hooks can verify kernel words.
    target_build = build.resolve_target(target["firmware"], ROOT)
    units = [target["unit"], *(unit.name for unit in target_build.units
                               if unit.name in ("kernel0", "kernel1") and unit.name != target["unit"])]
    binaries = [binary for unit in units for binary in target_build.unit(unit).configuration()["binaries"]]
    for base, path in binaries:
        data = (ROOT / path).read_bytes()
        unit = Path(path).stem
        entry = entries.get(unit)
        if entry is None or entry["address"] != base or entry["sha256"] != sha256(data):
            raise ModError(f"{path} does not match {firmware['paths']['mapped']}/manifest.json")
        stocks.append(dict(name=unit, base=base, data=data, file=Path(path).name,
                           sha256=entry["sha256"]))
    return target, stocks


# ------------------------------------------------------------ compile and link

def target_incompatibilities(item, target):
    reasons=[]
    unported=item.get('meta',{}).get('unported',{})
    if not isinstance(unported,dict):
        raise ModError(f"{item['name']}: unported must map firmware ids to reasons")
    known={}
    if unported:
        from tools import firmware_registry
        known=firmware_registry.entries()
    for firmware_id,reason in unported.items():
        if firmware_id not in known:
            raise ModError(f"{item['name']}: unported names an unknown firmware: {firmware_id}")
        if not isinstance(reason,str) or not reason.strip():
            raise ModError(f"{item['name']}: unported {firmware_id} needs a reason")
    firmware_id=target.get('firmware') if isinstance(target,dict) else target
    if firmware_id in unported:
        reasons.append(dict(kind='port',owner=item['name'],
                            message=f"mod {item['name']} is not ported to {firmware_id}: {unported[firmware_id]}"))
    allowed=item.get('meta',{}).get('architectures')
    if allowed is not None:
        if not isinstance(allowed,list) or not allowed or any(not isinstance(v,str) for v in allowed):
            raise ModError(f"{item['name']}: architectures must be a nonempty list of names")
        if 'arm32' not in allowed:
            reasons.append(dict(kind='architecture',owner=item['name'],
                                message=f"mod {item['name']} does not support the ARM32 compiler"))
    return reasons


def _mod_source_overlay_mods(mods, target=None):
    if any('libs' not in item for item in mods):
        return list(mods)
    try:
        libraries = resolve_libs(copy.deepcopy(mods), target=target)
    except TargetLibraryError as error:
        # Staging also serves diagnostics of an incomplete dependency graph.
        # Availability still refuses the consumer before the executable link.
        libraries = error.libraries
    result = []
    names = set()
    for item in [*libraries, *mods]:
        if item['name'] not in names:
            names.add(item['name'])
            result.append(item)
    return result


@timed
def stage_mod_sources(mods, work, source_filter=None, *, reuse_prepared=False, target=None):
    """Link compiler inputs into this build's owned overlay.

    Nested libraries share their canonical source paths. Generated inputs stay
    in src-gen, outside the overlay. No source-link tree or lock is shared with
    other builds; compiler objects and generated assets have their own verified
    caches.
    """
    from decomp.tools.mod_source_files import EXCLUDED_DIRECTORIES

    work = Path(work).resolve()
    if work == DECOMP.resolve() or work.is_relative_to(DECOMP.resolve()):
        raise ModError('Source overlays belong outside the decomp source tree')
    work.mkdir(parents=True, exist_ok=True)
    work_src = work / 'src'
    generated_root = work / 'src-gen'
    overlay_mods = _mod_source_overlay_mods(mods, target)
    source_keys = {item['name']: dict(directory=str(Path(item['directory']).resolve()),
                                    staging_sources=item.get('staging_sources'))
                   for item in overlay_mods}
    # These ancestry questions repeat for every staged directory. Resolve
    # the selected roots once instead of rebuilding each Path in the walk.
    explicit_ancestors = {parent
                          for item in overlay_mods for source in item.get('sources', ())
                          for parent in (Path(source), *Path(source).parents)}

    def excluded(path):
        if path.name not in EXCLUDED_DIRECTORIES:
            return False
        if path.name in {'gen', 'out', '__pycache__', '.git'}:
            return True
        return path not in explicit_ancestors

    def local_directory(item):
        return _canonical_staged_source(work_src, item, Path())

    selected_directories = {item['name']: local_directory(item) for item in overlay_mods}
    selected_ancestors = {parent for local in selected_directories.values()
                          for parent in (local, *local.parents)}

    checked_parents = set()

    def symlink(source, local):
        expected = os.path.abspath(source)
        if local.is_symlink() and os.path.abspath(local.parent / os.readlink(local)) == expected:
            return
        if local.parent not in checked_parents:
            if not local.parent.resolve().is_relative_to(work):
                raise ModError('Source overlay parent escapes its workspace: ' + str(local))
            local.parent.mkdir(parents=True, exist_ok=True)
            checked_parents.add(local.parent)
        if local.is_dir() and not local.is_symlink():
            raise ModError('Mod source collides with a nested library: ' + str(local))
        local.unlink(missing_ok=True)
        local.symlink_to(expected)

    def reserve(path):
        current = work_src
        for part in path.relative_to(work_src).parts:
            current = current / part
            if current.is_symlink():
                current.unlink()
            if current.exists() and not current.is_dir():
                raise ModError('Mod source collides with a nested library: ' + str(current))
            current.mkdir(exist_ok=True)

    def generated_links():
        for item in overlay_mods:
            local = local_directory(item)
            reserve(local)
            generated = generated_root / local.relative_to(work_src)
            generated.mkdir(parents=True, exist_ok=True)
            symlink(generated, local / 'gen')

    # Only callers using the same owned work directory can contend here.
    with (work / '.mod-source-overlay.lock').open('a+b') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        marker = work / '.mod-source-overlay.json'
        try:
            previous = json.loads(marker.read_text())
        except (OSError, ValueError):
            previous = {}
        prepared = (reuse_prepared and previous.get('version') == 4
                    and all(previous.get('mods', {}).get(name) == key
                            for name, key in source_keys.items())
                    and all(local_directory(item).is_dir()
                            and not local_directory(item).is_symlink() for item in overlay_mods))
        links = {}

        def add(item, source, relative):
            local = _canonical_staged_source(work_src, item, relative)
            if prepared and local.exists() and local.resolve() == source.resolve():
                return
            for parent in local.parents:
                if parent == work_src:
                    break
                if parent in links and links[parent].is_dir():
                    if (links[parent] / local.relative_to(parent)).resolve() != source.resolve():
                        raise ModError(f'Mod sources alias different files: {local}')
                    return
            previous_source = links.get(local)
            if previous_source is not None and previous_source.resolve() != source.resolve():
                raise ModError(f'Mod sources alias different files: {local}')
            if source.is_dir():
                # A string prefix test; pathlib's is_relative_to against every
                # recorded link cost seconds per build.
                prefix = str(local) + os.sep
                for child in list(links):
                    if str(child).startswith(prefix):
                        if (source / child.relative_to(local)).resolve() != links[child].resolve():
                            raise ModError(f'Mod sources alias different files: {child}')
                        del links[child]
            links[local] = source

        def collect(item, source, relative=Path()):
            for path in source.iterdir():
                if excluded(path):
                    continue
                child = relative / path.name
                local = _canonical_staged_source(work_src, item, child)
                if (path.is_dir() and not path.is_symlink()
                        and local in selected_ancestors):
                    collect(item, path, child)
                else:
                    # Keep the physical header directory for sibling-relative
                    # includes, while reserving selected libraries' gen roots.
                    add(item, path, child)

        for item in overlay_mods:
            selected = None if source_filter is None else source_filter.get(item['name'])
            if selected is None and prepared:
                continue
            if selected is None:
                selected = item.get('staging_sources')
            if selected is None:
                collect(item, Path(item['directory']))
            else:
                for name in selected:
                    source = Path(item['directory']) / name
                    if not source.is_file():
                        raise ModError('Selected mod source does not exist: ' + str(source))
                    add(item, source, Path(name))

        owned = (previous.get('version') == 4 and work_src.is_dir() and not work_src.is_symlink())
        if not owned:
            if work_src.is_symlink() or work_src.is_file():
                work_src.unlink()
            elif work_src.exists():
                shutil.rmtree(work_src)
            work_src.mkdir(parents=True)
        elif not prepared:
            for item in overlay_mods:
                name = item['name']
                if name in previous.get('mods', {}) and (not reuse_prepared or previous['mods'][name] != source_keys[name]):
                    local = local_directory(item)
                    if local.is_symlink() or local.is_file():
                        local.unlink()
                    elif local.exists():
                        shutil.rmtree(local)
        # Reserve nested-library and generated directories before adding files.
        generated_links()
        for local, source in links.items():
            symlink(source, local)
        source_keys = {**(previous.get('mods', {}) if owned else {}), **source_keys}
        marker.write_text(json.dumps(dict(version=4, mods=source_keys), sort_keys=True) + '\n')

def prepare_mod_source_staging(mods, work, target=None):
    """Prepare this build's source overlay before discovery."""
    stage_mod_sources(mods, work, reuse_prepared=True, target=target)


@timed
def generate_mod_assets_batch(mods, work, target):
    from decomp.tools import mod_ninja, mod_ninja_assets, modassets

    selection = [item["name"] for item in mods]
    jobs = [(item, Path(work) / "src" / item["name"])
            for item in mods
            if (Path(work) / "src" / item["name"] / "assets.json").is_file()
            and "assets" not in item]
    if not jobs:
        return {}

    firmware = target.get("name", build.TARGET.firmware_id) if target else build.TARGET.firmware_id
    workspace = mod_ninja.arm32_workspace(firmware, driver=sys.modules[__name__])
    with workspace.locked() as run:
        bundles = []
        for item, local in jobs:
            try:
                bundle = mod_ninja_assets.register_assets(run, workspace.directory / "generated", item["directory"],
                                                           target=target, selection=selection)
            except modassets.TargetAssetError as error:
                raise TargetInputError(item["name"], str(error)) from error
            except modassets.AssetError as error:
                raise ModError(f"mod {item['name']}: {error}") from error
            if bundle is not None:
                bundles.append((item, local, bundle))
        if not bundles:
            return {}
        try:
            run.build(*(bundle.report for _, _, bundle in bundles), jobs=build.JOBS, capture_output=True)
            for item, _, bundle in bundles:
                if bundle.refusal is not None:
                    raise TargetInputError(item["name"], bundle.refusal)
            run.build(*(mod_ninja_assets.register_materialization(run, bundle) for _, _, bundle in bundles),
                      jobs=build.JOBS, capture_output=True)
        except subprocess.CalledProcessError as error:
            raise ModError(f"Generated mod assets failed:\n{error.stdout}{error.stderr}") from error
        results = [(item, bundle.stage(local / "gen")) for item, local, bundle in bundles]

    generated_by_name = {}
    for item, generated in results:
        item["assets"] = dict(inputs=generated["inputs"], outputs=generated["outputs"],
                              images=generated["images"], blobs=generated["blobs"],
                              icons=generated["icons"])
        generated_by_name[item["name"]] = generated
        for name in generated["outputs"]:
            print(f"generated {item['name']}/gen/{name}")
    return generated_by_name


def _canonical_staged_source(source_root, item, relative):
    source = Path(os.path.normpath(
        str(Path(source_root) / item['name'] / Path(relative))))
    try:
        source.relative_to(source_root)
    except ValueError as error:
        raise ModError(f"{item['name']}: source escapes the staged source root: {relative}") from error
    return source



def event_sections(libraries):
    """Section names for the events declared by the selected libraries."""
    # Boot events are provided by the runtime, including builds that do not
    # otherwise select the event library.
    names = {"FM_BootSettings", "FM_BootScreenOn", "FM_BootBackground"}
    for library in libraries:
        events = library.get("events", [])
        if not isinstance(events, list) or any(not isinstance(name, str) or not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", name) for name in events):
            raise ModError("library events must be a list of C identifiers")
        names.update(events)
    return ["fm_work", *("fm_ev_" + name for name in sorted(names))]


def event_ranges(libraries):
    """Linker ranges for work and selected events."""
    sections = event_sections(libraries)
    return " ".join(f". = ALIGN(8); __start_{name} = .; KEEP(*({name})) __stop_{name} = .;" for name in sections)


def still_pass_range(objects, facts):
    """Lay out the selected EXR II still-pass records in numeric order."""
    prefix = 'fm_still_pass_'
    by_order = {}
    for (owner, _), item in zip(objects, facts, strict=True):
        for section, size in item['sizes'].items():
            if not section.startswith(prefix):
                continue
            match = re.fullmatch(r'([1-9][0-9]*)u', section[len(prefix):])
            if not match or int(match[1]) > 0xffff or size != 8:
                raise ModError(f'{owner}: invalid EXR II still-pass record {section} ({size} bytes)')
            order = int(match[1])
            if order in by_order:
                raise ModError(f'{owner}: duplicate EXR II still-pass order {order} ({by_order[order]})')
            by_order[order] = owner
    if len(by_order) > 16:
        raise ModError('EXR II still-pass records exceed the timing array capacity')
    inputs = ' '.join(f'KEEP(*({prefix}{order}u))' for order in sorted(by_order))
    align = '. = ALIGN(4); ' if inputs else ''
    return f'{align}__start_fm_still_pass = .; {inputs} __stop_fm_still_pass = .;'


def linker_script(region, size, objects, provides, in_place=(), runtime=False, menu_text=None, menu_settings=None, menu_rows=None, menu_artwork=None,
                  spill_regions=(), spill_sections=None, fit=True, spill_need=None, events=(), *, facts=None,
                  naming=None, image=False):
    """objects: [(mod, path)]; provides: {name: address} for stock names the
    mods do not define, supplied to the linker only when referenced; in_place:
    [(function, stock address, object path)]
    linked at the stock address (pass 2); runtime: the control stub's
    .text.x70mod_runtime goes first, at the region base. fit=False leaves out
    the region and spill size assertions, for declaration passes whose
    provisional layout the final link replaces. spill_regions: separately
    reserved regions, in fill order. spill_sections: the post-GC zero storage
    available to spill, or None to read every object section. spill_need: the
    bytes of zero storage the region must move to spill_regions (None: as
    much as fits).
    facts may supply the compiler's object facts in the same link order.
    naming spells an input's name in the script, so a caller can write names
    relative to the link without changing where objects are read from.
    image: an SD image build, which owns the whole declared region. Only there
    is __x70mod_region_limit nonzero, so a pushed runtime never guards bytes
    another runtime may hold."""
    spell = str if naming is None else naming
    object_paths = [obj for _, obj in objects]
    if facts is None:
        facts = mod_elf.object_facts(object_paths)
    facts_by_path = dict(zip(object_paths, facts, strict=True))

    def summary_for(path):
        return object_summary_from_facts(facts_by_path[path])

    lines = ["ENTRY(__x70mod_region_start)", "SECTIONS {"]
    for name, address, obj in in_place:
        lines.append(f"  .text.{name} 0x{address:08x} : {{ KEEP({json.dumps(Path(spell(obj)).as_posix())}(.text.{name})) }}")
    hooks = " ".join(f"KEEP({json.dumps(Path(spell(obj)).as_posix())}(.x70mod.hooks))" for _, obj in objects)
    def declarations(section):
        # An in-place text section can make ld visit its object first. Keep
        # indexed menu declarations in the original object order in both
        # passes so generated capacities/value tables retain their owners.
        return " ".join(f"KEEP({json.dumps(Path(spell(obj)).as_posix())}({section}))" for _, obj in objects)
    menu_text = menu_text or dict(entries=0, bytes=0)
    menu_settings = menu_settings or dict(children_bytes=0, records_bytes=0, items=[])
    menu_rows = menu_rows or dict(bytes=0, items=[])
    from decomp.tools import mod_qfn_resources
    try:
        qfn_text = mod_qfn_resources.from_objects(objects, summary_for, menu_text.get('items', []))
    except mod_qfn_resources.DeclarationError as error:
        raise ModError(str(error)) from error
    qfn_limit = " __x70_qfn_text_rows = .; " + (f"LONG({qfn_text['rows']});" if qfn_text['enabled'] else "")
    qfn_storage = (" . = ALIGN(4);" if qfn_text['bytes'] else "") + \
        " __x70_qfn_column_ids = .; __start_x70_qfn_column_ids = .; " + \
        f". += {qfn_text['ids_bytes']}; __x70_qfn_text_end = .; __stop_x70_qfn_column_ids = .;"
    text_limits = " __x70_menu_choice_limits = .; " + " ".join(
        f"LONG({item['choice_entries']});" for item in menu_text.get('items', []))
    text_storage = (" . = ALIGN(4);" if menu_text['bytes'] else "") + \
        f" __x70_menu_text_start = .; . += {menu_text['bytes']}; __x70_menu_text_end = .;"
    value_tables = " __x70_menu_value_tables = .; " + " ".join(
        f"LONG({item['children_offset']}); LONG({item['records_offset']}); LONG({item['capacity']});"
        for item in menu_settings['items'])
    value_storage = (" . = ALIGN(4);" if menu_settings['children_bytes'] or menu_settings['records_bytes'] else "") + \
        " __x70_menu_value_children = .; " + \
        f". += {menu_settings['children_bytes']}; __x70_menu_value_records = .; " + \
        f". += {menu_settings['records_bytes']};"
    artwork_headers, artwork_offsets = [], []
    for item in (menu_artwork or {}).get('items', []):
        offsets = item['asset_offsets']
        artwork_headers += [f"LONG({len(artwork_offsets)}); LONG({len(offsets)});"]
        artwork_offsets += offsets
    artwork_tables = " __x70_menu_artwork_index = .; " + " ".join(artwork_headers) + \
        " __x70_menu_artwork_entries = .; " + " ".join(f"LONG({offset});" for offset in artwork_offsets)
    row_tables = " __x70_menu_row_tables = .; " + " ".join(
        f"LONG({item['offset']}); LONG({item['count']});" for item in menu_rows['items'])
    row_storage = (" . = ALIGN(4);" if menu_rows['bytes'] else "") + \
        f" __x70_menu_rows_start = .; . += {menu_rows['bytes']}; __x70_menu_rows_end = .;"
    pools = row_storage + qfn_storage
    pool_bytes = shared_pool_bytes(menu_rows, qfn_text)
    spill_regions = tuple(spill_regions or ())
    # Core 1's claim maintains each spill's BSS from the region's start by whole lines (lib/core1-caches).
    unaligned = [str(region.get("name", region["address"])) for region in spill_regions
                 if number(region["address"]) % LINE_BYTES]
    if unaligned:
        raise ModError(f"spill regions must start on a {LINE_BYTES}-byte line: {', '.join(unaligned)}")
    bss_address = number(spill_regions[0]["address"]) if spill_regions else None
    bss_inputs = object_bss_sections(objects, facts=facts) if spill_regions else []
    # init.S runs every init, including the spill clear, on its own stack:
    # never place that stack in the region the clear zeroes.
    zero_storage = (([section for section in (spill_sections if spill_sections is not None
                                               else object_zero_storage_sections(objects, facts=facts))
                      if section["section"] != INIT_STACK_SECTION])
                    if spill_regions else [])
    # Menu text and the settings value tables are CPU-only storage the runtime
    # clear zeroes, so they share the first spill reservation's fixed bytes.
    value_bytes = menu_settings['children_bytes'] + menu_settings['records_bytes']
    spill_fixed = menu_text['bytes'] + value_bytes
    spill_states = (spill_layout(spill_regions, zero_storage, spill_fixed, spill_need, pool_bytes)
                    if spill_regions else [])
    # The menu rows and Fn text pools are zero until the runtime fills them and
    # stock tasks read them uncached, so a reservation's shared spill holds them.
    pools_spilled = any(state["pools"] for state in spill_states)
    selected_bss = {(item["object"], item["section"])
                    for state in spill_states for item in state["bss"]}
    primary_inputs = [(obj, section) for obj, section, _ in bss_inputs if (obj, section) not in selected_bss]
    primary_bss_selectors = (
        lines_group(" ".join(f"{json.dumps(Path(spell(obj)).as_posix())}({section})" for obj, section in primary_inputs
                             if section.startswith(LINES_PREFIX))) + " " +
        " ".join(f"{json.dumps(Path(spell(obj)).as_posix())}({section})" for obj, section in primary_inputs
                 if not section.startswith(LINES_PREFIX)))
    # The menu text pool is CPU-only cache storage, so the runtime-zeroed
    # reservations can hold it alongside the other spilled BSS caches.
    spill_output, emitted, shared_emitted, spill_ranges = [], [], [], []
    for state in spill_states:
        bss_items = [item for item in state["bss"] if not item["shared"]]
        shared_items = [item for item in state["shared"] if item["shared"]]
        if not (bss_items or state["text"] or shared_items or state["pools"]):
            continue
        index = state["index"]
        suffix = "" if index == 0 else f".{index}"
        symbol = "" if len(spill_states) == 1 else f"_{index}"
        bss_name = ".bss.spill" + suffix
        bss_start = "__x70mod_spill_bss_start" + symbol
        bss_end = "__x70mod_spill_bss_end" + symbol
        selectors = (lines_group(" ".join(f"{json.dumps(Path(spell(item['object'])).as_posix())}({item['section']})"
                                          for item in bss_items if item['section'].startswith(LINES_PREFIX)),
                                 f"_spill{index}") + " " +
                     " ".join(f"{json.dumps(Path(spell(item['object'])).as_posix())}({item['section']})" for item in bss_items
                              if not item['section'].startswith(LINES_PREFIX)))
        text = (text_storage + value_storage) if state["text"] else ""
        spill_output.append(
            f"  {bss_name} 0x{number(state['region']['address']):08x} : {{ {bss_start} = .; "
            f"{selectors} {text} . = ALIGN({LINE_BYTES}); {bss_end} = .; }}")
        spill_ranges.append((bss_start, bss_end))
        if shared_items or state["pools"] or len(spill_states) == 1:
            # Claim zero-filled shared inputs before the primary shared wildcard.
            shared_name = ".x70mod.shared.spill" + suffix
            shared_start = "__x70mod_spill_shared_start" + symbol
            shared_end = "__x70mod_spill_shared_end" + symbol
            selectors = " ".join(f"{json.dumps(Path(spell(item['object'])).as_posix())}({item['section']})"
                                 for item in shared_items)
            spill_output.append(
                f"  {shared_name} (0x{UNCACHED:08x} | ALIGN({bss_end}, 32)) (NOLOAD) : "
                f"AT(ALIGN({bss_end}, 32)) {{ {shared_start} = .; {pools if state['pools'] else ''} "
                f"{selectors} {shared_end} = .; }}")
            spill_ranges.append((shared_start, shared_end))
            shared_emitted.append(state)
        emitted.append(state)

    # Cache maintenance and startup consume the same table. A runtime
    # image with no spill has equal bounds and uses no table storage.
    spill_range_table = " __x70mod_spill_ranges_start = .; __x70mod_spill_ranges_end = .;"
    if spill_ranges:
        spill_range_table = (" . = ALIGN(4); __x70mod_spill_ranges_start = .; "
                             + " ".join(f"LONG({start}); LONG({end});" for start, end in spill_ranges)
                             + " __x70mod_spill_ranges_end = .;")

    spill_aliases = []
    if spill_states:
        if len(spill_states) > 1:
            cached = [state for state in emitted if state["bss"] or state["text"]]
            if cached:
                symbol = f"_{cached[0]['index']}"
                spill_aliases += [f"__x70mod_spill_bss_start = __x70mod_spill_bss_start{symbol};",
                                  f"__x70mod_spill_bss_end = __x70mod_spill_bss_end{symbol};"]
            else:
                spill_aliases += ["__x70mod_spill_bss_start = 0;", "__x70mod_spill_bss_end = 0;"]
            shared = shared_emitted
            if shared:
                symbol = f"_{shared[0]['index']}"
                spill_aliases += [f"__x70mod_spill_shared_start = __x70mod_spill_shared_start{symbol};",
                                  f"__x70mod_spill_shared_end = __x70mod_spill_shared_end{symbol};"]
            else:
                spill_aliases += ["__x70mod_spill_shared_start = 0;", "__x70mod_spill_shared_end = 0;"]
        bss_bytes = " + ".join(
            f"SIZEOF(.bss.spill{'' if state['index'] == 0 else '.' + str(state['index'])})"
            for state in emitted) or "0"
        shared_bytes = " + ".join(
            f"SIZEOF(.x70mod.shared.spill{'' if state['index'] == 0 else '.' + str(state['index'])})"
            for state in shared_emitted) or "0"
        spill_aliases += [f"__x70mod_spill_bss_bytes = {bss_bytes};",
                          f"__x70mod_spill_shared_bytes = {shared_bytes};"]
        if len(spill_states) == 1:
            spill_aliases += [f"__x70mod_spill_start = 0x{bss_address:08x};",
                              "__x70mod_spill_end = ALIGN(__x70mod_spill_bss_end, 32) + SIZEOF(.x70mod.shared.spill);"]
        elif emitted:
            last = emitted[-1]
            symbol = f"_{last['index']}"
            if last in shared_emitted:
                suffix = "" if last["index"] == 0 else f".{last['index']}"
                end = (f"ALIGN(__x70mod_spill_bss_end{symbol}, 32) + "
                       f"SIZEOF(.x70mod.shared.spill{suffix})")
            else:
                end = f"__x70mod_spill_bss_end{symbol}"
            spill_aliases += [f"__x70mod_spill_start = 0x{number(emitted[0]['region']['address']):08x};",
                              f"__x70mod_spill_end = {end};"]
        else:
            spill_aliases += ["__x70mod_spill_start = 0;", "__x70mod_spill_end = 0;"]
    spill_output += spill_aliases

    if spill_regions:
        bss_output = (f"  .bss : {{ {primary_bss_selectors} *(COMMON)" +
                      f" . = ALIGN({LINE_BYTES}); __x70mod_bss_end = .; }}\n" + "\n".join(spill_output))
    else:
        bss_output = ("  .bss : { " + lines_group(f"*({LINES_PREFIX}*)") + " *(.bss .bss.* COMMON)" +
                      text_storage + value_storage + f" . = ALIGN({LINE_BYTES});" +
                      " }\n  __x70mod_bss_end = .;")
    lines += [
        f"  .text 0x{region:08x} : {{ __x70mod_region_start = .; "
        + ("KEEP(*(.text.x70mod_runtime)) " if runtime else "")
        + mod_thumb.script_lines(mod_thumb.reservation(facts), mod_thumb.thumb_code(facts))
        # ld's interworking stubs: a Thumb tail call into ARM code.
        + " *(.text .text.*) *(.glue_7 .glue_7t) }",
        # lib/menu items lead .rodata: aligned there, and absent items add no
        # bytes, so builds without menu rows are unchanged.
        "  .fm_feature_registry : { __fm_feature_registry_start = .; " + declarations('.fm.feature_registry') +
        " __fm_feature_registry_end = .; }\n"
        "  .rodata : { __x70_menu_items_start = .; " + declarations('.x70mod.menu_items') +
        " __x70_menu_items_end = .; __x70_menu_settings_start = .; " + declarations('.x70mod.menu_settings') +
        " __x70_menu_settings_end = .;"
        " __x70_menu_artwork_start = .; " + declarations('.x70mod.menu_artwork') + " __x70_menu_artwork_end = .;"
        " __fm_action_artwork_start = .; " + declarations('.fm.action_artwork') + " __fm_action_artwork_end = .;"
        " __x70_stock_display_filters_start = .; KEEP(*(SORT_BY_NAME(.x70mod.stock_display_filters.*))) __x70_stock_display_filters_end = .;"
        + text_limits + value_tables + row_tables + artwork_tables + qfn_limit + " " + event_ranges(events) +
        " " + still_pass_range(objects, facts) +
        (" . = ALIGN(4); " if any(item.get("picture_tags") for item in facts) else "") +
        " __start_fm_picture_tags = .; KEEP(*(fm_picture_tags)) __stop_fm_picture_tags = .;" +
        # Core 1's claim maintains __x70mod_rodata_end .. __x70mod_bss_end and each spill range by whole lines
        # (lib/caches refuses part of one), so those bounds sit on lines.
        f" *(.rodata .rodata.*) . = ALIGN({LINE_BYTES}); __x70mod_rodata_end = .; }}",
        "  .data : { *(.data .data.*) }",
        bss_output,
        f"  __x70_menu_text_count = {menu_text['entries']};",
        ("  __x70mod_shared_load = ALIGN(__x70mod_bss_end, 32);"
         if spill_regions else "  __x70mod_shared_load = ALIGN(32);"),
        f"  .x70mod.shared (0x{UNCACHED:08x} | __x70mod_shared_load) : AT(__x70mod_shared_load)"
        " { __x70mod_shared_start = .; *(.x70mod.shared .x70mod.shared.*)" + ("" if pools_spilled else pools) + spill_range_table
        # The build writes every planned buffer's address here after the link (mod_memory_plan.places).
        + " . = ALIGN(4); __x70mod_memory_places_start = .; KEEP(*(.x70mod.memory_places)) __x70mod_memory_places_end = .;"
        " __x70mod_shared_end = .; }",
        "  __x70mod_region_end = SIZEOF(.x70mod.shared) ? "
        "__x70mod_shared_load + SIZEOF(.x70mod.shared) : __x70mod_bss_end;",
        f"  .x70mod.hooks 0x{HOOKS_BASE:08x} : {{ {hooks} }}",
        "  .x70mod.strings : { KEEP(*(.x70mod.strings)) }",
        "  .x70mod.word_sites 0 (INFO) : { KEEP(*(.x70mod.word_sites)) }",
        "  .x70mod.hook_phases 0 (INFO) : { KEEP(*(.x70mod.hook_phases)) }",
        "  .x70mod.stock_choices 0 (INFO) : { KEEP(*(.x70mod.stock_choices)) }",
        "  .x70mod.core1_code 0 (INFO) : { KEEP(*(.x70mod.core1_code)) }",
        "  .x70mod.memory_plan 0 (INFO) : { KEEP(*(.x70mod.memory_plan)) }",
        "  .x70mod.core1_storage 0 (INFO) : { KEEP(*(.x70mod.core1_storage)) }",
        "  .x70mod.core1_dispatch 0 (INFO) : { KEEP(*(.x70mod.core1_dispatch)) }",
        "  .x70mod.core1_dispatch_field 0 (INFO) : { KEEP(*(.x70mod.core1_dispatch_field)) }",
        "  .x70mod.cpu0_only 0 (INFO) : { KEEP(*(.x70mod.cpu0_only)) }",
        "  .x70mod.core1_callback 0 (INFO) : { KEEP(*(.x70mod.core1_callback)) }",
        "  .x70mod.menu_text_layout 0 (INFO) : { KEEP(*(.x70mod.menu_text_layout)) }",
        "  .x70mod.menu_settings_layout 0 (INFO) : { KEEP(*(.x70mod.menu_settings_layout)) }",
        "  .x70mod.menu_artwork_layout 0 (INFO) : { KEEP(*(.x70mod.menu_artwork_layout)) }",
        "  .x70mod.menu_rows_layout 0 (INFO) : { KEEP(*(.x70mod.menu_rows_layout)) }",
        "  .x70mod.menu_bindings_layout 0 (INFO) : { KEEP(*(.x70mod.menu_bindings_layout)) }",
        "  .x70mod.menu_binding_refs 0 (INFO) : { KEEP(*(.x70mod.menu_binding_refs)) }",
        "  .x70mod.menu_walkthrough_layout 0 (INFO) : { KEEP(*(.x70mod.menu_walkthrough_layout)) }",
        "  .x70mod.action_layout 0 (INFO) : { KEEP(*(.x70mod.action_layout)) }",
        "  .x70mod.qfn_action_bindings 0 (INFO) : { KEEP(*(.x70mod.qfn_action_bindings)) }",
        "  .x70mod.qfn_action_rows 0 (INFO) : { KEEP(*(.x70mod.qfn_action_rows)) }",
        "  .x70mod.qfn_text_layout 0 (INFO) : { KEEP(*(.x70mod.qfn_text_layout)) }",
        "  .x70mod.qfn_walkthrough_layout 0 (INFO) : { KEEP(*(.x70mod.qfn_walkthrough_layout)) }",
        "  .x70mod.tool_entries 0 (INFO) : { KEEP(*(.x70mod.tool_entries)) }",
        "  .x70mod.walkthrough_actions 0 (INFO) : { KEEP(*(.x70mod.walkthrough_actions)) }",
        "  .x70mod.walkthrough_action_values 0 (INFO) : { KEEP(*(.x70mod.walkthrough_action_values)) }",
        "  .x70mod.walkthrough_binding_choices 0 (INFO) : { KEEP(*(.x70mod.walkthrough_binding_choices)) }",
        "  .x70mod.walkthrough_key_choices 0 (INFO) : { KEEP(*(.x70mod.walkthrough_key_choices)) }",
        "  .x70mod.walkthrough_action_choices 0 (INFO) : { KEEP(*(.x70mod.walkthrough_action_choices)) }",
        "  .x70mod.walkthrough_choice_keys 0 (INFO) : { KEEP(*(.x70mod.walkthrough_choice_keys)) }",
        "  .x70mod.walkthrough_binding_apply 0 (INFO) : { KEEP(*(.x70mod.walkthrough_binding_apply)) }",
        "  .x70mod.walkthrough_never_shown 0 (INFO) : { KEEP(*(.x70mod.walkthrough_never_shown)) }",
        "  .x70mod.walkthrough_linked_choices 0 (INFO) : { KEEP(*(.x70mod.walkthrough_linked_choices)) }",
        "  .x70mod.walkthrough_settings 0 (INFO) : { KEEP(*(.x70mod.walkthrough_settings)) }",
        "  .x70mod.walkthrough_film_sources 0 (INFO) : { KEEP(*(.x70mod.walkthrough_film_sources)) }",
        "  .x70mod.walkthrough_film_icons 0 (INFO) : { KEEP(*(.x70mod.walkthrough_film_icons)) }",
        "  .x70mod.walkthrough_native_layout 0 (INFO) : { KEEP(*(.x70mod.walkthrough_native_layout)) }",
        "  .x70mod.walkthrough_native_choice_ranges 0 (INFO) : { KEEP(*(.x70mod.walkthrough_native_choice_ranges)) }",
        "  .x70mod.walkthrough_native_settings 0 (INFO) : { KEEP(*(.x70mod.walkthrough_native_settings)) }",
        "  .x70mod.walkthrough_menu_binding_layout 0 (INFO) : { KEEP(*(.x70mod.walkthrough_menu_binding_layout)) }",
        "  .x70mod.walkthrough_menu_bindings 0 (INFO) : { KEEP(*(.x70mod.walkthrough_menu_bindings)) }",
        "  .x70mod.walkthrough_qfn_containers 0 (INFO) : { KEEP(*(.x70mod.walkthrough_qfn_containers)) }",
        "  .x70mod.walkthrough_owner_layout 0 (INFO) : { KEEP(*(.x70mod.walkthrough_owner_layout)) }",
        "  .x70mod.walkthrough_binding_layout 0 (INFO) : { KEEP(*(.x70mod.walkthrough_binding_layout)) }",
        "  .x70mod.walkthrough_canvas_hosts 0 (INFO) : { KEEP(*(.x70mod.walkthrough_canvas_hosts)) }",
        "  .x70mod.walkthrough_inline_layout 0 (INFO) : { KEEP(*(.x70mod.walkthrough_inline_layout)) }",
        "  .x70mod.walkthrough_inline_choices 0 (INFO) : { KEEP(*(.x70mod.walkthrough_inline_choices)) }",
        "  .x70mod.walkthrough_canvas_layout 0 (INFO) : { KEEP(*(.x70mod.walkthrough_canvas_layout)) }",
        "  /DISCARD/ : { *(.comment) *(.note.GNU-stack) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*)"
        " *(.x70mod.stack_recursion) *(.x70mod.stack_task) }",
        "}",
    ]
    if fit:
        lines.append(f'ASSERT(__x70mod_region_end <= 0x{region + size:08x}, "mod region overflow: '
                     f'more than 0x{size:x} bytes at 0x{region:08x}");')
    # The declared region's end. Nothing is linked or lent between an image's
    # end and it, so lib/memory keeps its free-memory canary there.
    lines.append(f'__x70mod_region_limit = 0x{region + size if image else 0:08x};')
    if fit and spill_states:
        if len(spill_states) == 1:
            spill_end = bss_address + number(spill_regions[0]["size"])
            lines.append(f'ASSERT(__x70mod_spill_end <= 0x{spill_end:08x}, "mod spill region overflow: '
                         f'{spill_regions[0]["name"]}");')
        else:
            for state in emitted:
                index = state["index"]
                symbol = f"_{index}"
                if state in shared_emitted:
                    suffix = "" if index == 0 else f".{index}"
                    end = (f"ALIGN(__x70mod_spill_bss_end{symbol}, 32) + "
                           f"SIZEOF(.x70mod.shared.spill{suffix})")
                else:
                    end = f"__x70mod_spill_bss_end{symbol}"
                limit = number(state["region"]["address"]) + number(state["region"]["size"])
                lines.append(f'ASSERT({end} <= 0x{limit:08x}, "mod spill region overflow: '
                             f'{state["region"]["name"]}");')
    # Walkthrough contracts are host metadata. Newly declared contracts must
    # never become allocated orphan sections or inflate the guest RAM budget.
    contracts={name for fact in facts for name in fact['sizes']
               if name.startswith('.x70mod.walkthrough_')}
    insertion=next(i for i,line in enumerate(lines) if '/DISCARD/' in line)
    lines[insertion:insertion]=[
        f'  {name} 0 (INFO) : {{ KEEP(*({name})) }}'
        for name in sorted(contracts) if not any(line.startswith(f'  {name} ') for line in lines)]
    return "\n".join(lines) + "\n"



SPILL_MARGIN = 16 * 1024


def spill_need_after(elf, region_limit):
    """Zero storage a declaration pass's region must give up to fit below
    region_limit: its overflow had the pass spilled nothing, plus
    SPILL_MARGIN for the final link's alignment."""
    end = elf["symbols"]["__x70mod_region_end"]["value"]
    spilled = sum(section["size"] for name, section in elf["sections"].items()
                  if name.startswith((".bss.spill", ".x70mod.shared.spill")))
    return max(0, end + spilled - region_limit + SPILL_MARGIN)


def unresolved_provided_symbols(objects, provides):
    """Keep only stock definitions referenced by the relocatable inputs."""
    if not objects or not provides:
        return {}
    referenced = {name for facts in mod_elf.object_facts([path for _, path in objects])
                  for name in facts['undefined']}
    return {name: address for name, address in provides.items() if name in referenced}


# ------------------------------------------------------------ ELF reading

def read_elf(data):
    """{"sections": {name: {address, lma, size, nobits, data}},
    "symbols": {name: {value, size, type, bind, section}}} (globals only)."""
    elf = mod_elf.load_elf(data)
    loads = [s for s in elf.iter_segments() if s["p_type"] == "PT_LOAD"]
    sections, names = {}, {}
    for index, section in enumerate(elf.iter_sections()):
        names[index] = section.name
        if not section["sh_flags"] & 2 or not section["sh_size"]:  # SHF_ALLOC
            continue
        address = lma = section["sh_addr"]
        for segment in loads:
            if segment["p_vaddr"] <= address < segment["p_vaddr"] + segment["p_memsz"]:
                lma = segment["p_paddr"] + address - segment["p_vaddr"]
                break
        nobits = section["sh_type"] == "SHT_NOBITS"
        sections[section.name] = dict(address=address, lma=lma, size=section["sh_size"],
                                      nobits=nobits, data=b"" if nobits else section.data(),
                                      alignment=section["sh_addralign"], executable=bool(section["sh_flags"] & 4),
                                      writable=bool(section["sh_flags"] & 1))
    symbols = {}
    for symbol in elf.iter_symbols():
        bind = symbol["st_info"]["bind"]
        shndx = symbol["st_shndx"]
        if bind == "STB_LOCAL" or not symbol.name or shndx in ("SHN_UNDEF", "SHN_COMMON"):
            continue
        symbols[symbol.name] = dict(value=symbol["st_value"], size=symbol["st_size"],
                                    type=symbol["st_info"]["type"], bind=bind,
                                    section=names.get(shndx) if isinstance(shndx, int) else shndx)
    return dict(sections=sections, symbols=symbols)


def check_stock_choice_persistence(elf_bytes, *, linked=None):
    """Validate the compiler-emitted declarations, including every value name."""
    from elftools.elf.elffile import ELFFile
    metadata = ELFFile(io.BytesIO(elf_bytes)).get_section_by_name('.x70mod.stock_choices')
    if metadata is None:
        return []
    raw = metadata.data()
    if len(raw) % 8:
        raise ModError('Invalid stock-choice persistence metadata')
    sections = (read_elf(elf_bytes) if linked is None else linked)['sections'].values()

    def read(address, size):
        for section in sections:
            offset = address - section['address']
            if not section['nobits'] and 0 <= offset <= len(section['data']) - size:
                return section['data'][offset:offset + size]
        raise ModError('Stock-choice persistence declaration points outside linked data')

    def name(address):
        if not address:
            raise ModError('Stock-choice persistence requires nonempty stable names')
        value = bytearray()
        for index in range(64):
            byte, = read(address + index, 1)
            if not byte:
                if value:
                    return value.decode('ascii')
                break
            if not 0x20 <= byte <= 0x7e:
                break
            value.append(byte)
        raise ModError('Stock-choice persistence requires stable ASCII names of 1–63 bytes')

    declarations, settings, keys = [], set(), set()
    for offset in range(0, len(raw), 8):
        pointer, size = struct.unpack_from('<2I', raw, offset)
        if size != 56:
            raise ModError('Unsupported stock-choice persistence declaration layout')
        setting, first, count, key, values, context, current, apply, clear, status, remembered, profile_value, artwork, artwork_height = struct.unpack('<14I', read(pointer, size))
        if not 0 < setting < 0x7000 or not count or count > 65536 or first + count > 2**32 or not all((current, apply, clear)):
            raise ModError('Incomplete stock-choice persistence declaration')
        key = name(key)
        names = [name(struct.unpack('<I', read(values + 4 * index, 4))[0]) for index in range(count)]
        if setting in settings or key in keys or len(set(names)) != len(names):
            raise ModError('Duplicate stock-choice setting or persistent name')
        settings.add(setting)
        keys.add(key)
        declarations.append(dict(setting=setting, first_key=first, settings_key=key, values=names,
                                 maps_values=bool(profile_value)))
    capacity = json.loads((LIBS / 'settings/schemas/stock_choices.schema.json').read_text())['properties']['values']['maxItems']
    if len(declarations) > capacity:
        raise ModError(f'Stock-choice persistence supports at most {capacity} registered settings')
    return declarations


def clear_object_summary_cache():
    mod_elf.clear_object_facts_cache()


def object_summary_from_facts(facts):
    return dict(sizes=facts["sizes"], defined=facts["defined"], kinds=facts["kinds"],
                references=facts["references"],
                **{name: facts[name] for name in ('undefined', 'bss_sections', 'zero_storage_sections')})


def object_summaries(paths):
    """Section sizes and defined global symbols for a batch of objects."""
    return [object_summary_from_facts(facts) for facts in mod_elf.object_facts(paths)]


def summarize_objects(objects):
    objects = list(objects)
    summaries = object_summaries([path for _, path in objects])
    return [(owner, path, summary)
            for (owner, path), summary in zip(objects, summaries)]


def object_summary(path):
    """Section sizes and defined global symbols of one relocatable object."""
    return object_summaries([path])[0]


def stock_owners():
    """{stock symbol: owning library mod names} from every lib.json "owns_stock":
    primitives that start something TEARDOWN must stop, callable only by the
    libraries that register what they start (lib/lifetime and its task helpers,
    and timer-clock's providers, whose callers own their one-shot timers)."""
    owners = {}
    from decomp.tools.mod_source_files import source_files
    for path in sorted(source_files(LIBS, "lib.json")):
        for name in strict_json.load(path).get("owns_stock", []):
            owners.setdefault(name, set()).add(LIB_PREFIX + path.parent.relative_to(LIBS).as_posix())
    return owners


def check_lifetime_ownership(summaries):
    """A mod or library that calls a stock start/stop primitive directly would
    start something TEARDOWN cannot stop: fail the build and name the helper."""
    owners = stock_owners()
    failures = sorted(f"{owner} ({Path(path).name}) references {name}"
                      for owner, path, summary in summaries
                      if owner not in (RUNTIME_MOD, INIT_MOD)
                      for name in summary.get("references", ())
                      if owners.get(name) is not None and owner not in owners[name])
    if failures:
        raise ModError("stock start/stop primitives outside their lib/lifetime owner (use x70_timer_start, "
                       "x70_task_create, FM_Tasks_start and x70_stock_store, which TEARDOWN stops): "
                       + "; ".join(failures))


def check_replaced_stock(summaries, libraries):
    """Refuse a reference to a stock routine that a linked library replaces.

    A provider's "replaces_stock" maps a stock routine that gives wrong results
    on its processors to the function to call instead. Only builds that link
    the provider are checked, so the routine stays usable where it is right."""
    replaced = {stock: (LIB_PREFIX + lib["library"], function) for lib in libraries
                for stock, function in lib["meta"].get("replaces_stock", {}).items()}
    failures = sorted({f"{owner} ({Path(path).name}) calls {name}: use {replaced[name][1]} from {replaced[name][0]}"
                       for owner, path, summary in summaries
                       for name in summary.get("references", ())
                       if name in replaced and owner != replaced[name][0]})
    if failures:
        raise ModError("stock routines that give wrong results on this processor: " + "; ".join(failures))


def read_elf_symbols(elf):
    names = {i: s.name for i, s in enumerate(elf.iter_sections())}
    table = elf.get_section_by_name(".symtab")
    defined = {}
    for symbol in table.iter_symbols() if table else ():
        shndx = symbol["st_shndx"]
        if symbol["st_info"]["bind"] == "STB_LOCAL" or (not isinstance(shndx, int) and shndx != "SHN_ABS") or not symbol.name:
            continue
        defined[symbol.name] = dict(type=symbol["st_info"]["type"], section=names[shndx] if isinstance(shndx,int) else shndx,
                                    weak=symbol["st_info"]["bind"] == "STB_WEAK")
    return defined


def parse_records(hooks, strings, owners=()):
    """Records from .x70mod.hooks bytes. hooks/strings: (address, bytes);
    owners: [(mod, byte count)] per object in link order, attributing records
    to mods; "object" is the owner index (None without owners)."""
    (_, data), (strings_at, text) = hooks, strings
    if len(data) % RECORD.size:
        raise ModError(f".x70mod.hooks is {len(data)} bytes, not a multiple of {RECORD.size}")
    spans, start = [], 0
    for index, (mod, count) in enumerate(owners):
        spans.append((start, start + count, mod, index))
        start += count
    if owners and start != len(data):
        raise ModError(f".x70mod.hooks holds {len(data)} bytes, objects {start}")
    records = []
    for offset in range(0, len(data), RECORD.size):
        kind, address, value, expected, pointer = RECORD.unpack_from(data, offset)
        at = pointer - strings_at
        if not 0 <= at < len(text) or b"\0" not in text[at:]:
            raise ModError(f"hook record +0x{offset:x}: name pointer 0x{pointer:08x} outside .x70mod.strings")
        if kind not in KINDS:
            raise ModError(f"hook record +0x{offset:x}: unknown kind {kind}")
        mod, index = next(((m, i) for lo, hi, m, i in spans if lo <= offset < hi), (None, None))
        records.append(dict(kind=kind, address=address, value=value, expected=expected,
                            name=text[at:text.index(b"\0", at)].decode(), mod=mod, object=index))
    return records


# ------------------------------------------------------------ planning

def word_reader(stocks):
    def read(address):
        if address % 4:
            raise ModError(f"0x{address:08x} is not word aligned")
        for stock in stocks:
            if stock["base"] <= address and address + 4 <= stock["base"] + len(stock["data"]):
                return struct.unpack_from("<I", stock["data"], address - stock["base"])[0]
        raise ModError(f"0x{address:08x} is outside the app unit binaries")
    return read


def canonical_symbols_by_address(symbols):
    """Select one preferred name for each address in a symbol table."""
    best = {}
    for name, address in symbols.items():
        if name.startswith("@") or ":" in name:
            continue
        rank = (name.startswith(("FUN_", "DAT_", "g_", "LAB_")), name)
        if address not in best or rank < best[address][0]:
            best[address] = (rank, name)
    return {address: row[1] for address, row in best.items()}


def symbolizer(symbols, stocks):
    """address -> "name" or "name+0xOFF" within one unit binary; descriptive
    names win over FUN_/DAT_/g_ seeds at the same address."""
    best = canonical_symbols_by_address(symbols)
    addresses = sorted(best)

    def symbolize(address):
        unit = next((s for s in stocks if s["base"] <= address < s["base"] + len(s["data"])), None)
        i = bisect.bisect_right(addresses, address) - 1
        if unit is None or i < 0 or addresses[i] < unit["base"]:
            return f"0x{address:08x}"
        at, name = addresses[i], best[addresses[i]]
        return name if at == address else f"{name}+0x{address - at:x}"
    return symbolize


def defined_symbols(summaries):
    """{name: {mod, object, type, section, weak}} for global symbols the mods
    define. A strong definition replaces a weak one, as the linker resolves it;
    two strong definitions are an error."""
    defined = {}
    for mod, obj, summary in summaries:
        for name, info in summary["defined"].items():
            previous = defined.get(name)
            if previous is not None:
                if info["weak"]:
                    continue
                if not previous["weak"]:
                    raise ModError(f"{name} is defined by both {previous['mod']} and {mod}")
            defined[name] = dict(info, mod=mod, object=obj)
    return defined


def local_definitions(items):
    """Explicit library/mod definitions used by mod code without patching stock."""
    owners={}
    for item in items:
        names=item['meta'].get('local_symbols',[])
        if (not isinstance(names,list) or
                any(not isinstance(n,str) or not re.fullmatch(r'[A-Za-z_]\w*',n) for n in names) or
                len(set(names))!=len(names)):
            raise ModError(f"{item['name']}: local_symbols must be unique symbol names")
        for name in names:
            if name in owners:raise ModError('Multiple local symbol owners: '+name)
            owners[name]=item['name']
    return owners


def check_stock_names(defined, symbols, overrides, local_owners):
    for name in sorted(defined):
        if name in local_owners:
            if defined[name]['mod']!=local_owners[name] or name in overrides:
                raise ModError('Local symbol ownership/override conflict: '+name)
            continue
        if name in symbols and name not in overrides:
            raise ModError(f"mod {defined[name]['mod']} defines stock symbol {name} without FM_OVERRIDE")


def plan_overrides(records, defined, symbols, ends, sizes, mode, in_place):
    """One entry per FM_OVERRIDE: stock address, extent and placement.
    sizes: {function: size of its .text.<function> input section}."""
    overrides = []
    for record in (r for r in records if r["kind"] == 4):
        name = record["name"]
        if name not in symbols:
            raise ModError(f"FM_OVERRIDE({name}): no stock symbol of that name")
        if any(o["name"] == name for o in overrides):
            raise ModError(f"FM_OVERRIDE({name}) appears twice")
        info = defined.get(name)
        if info is None or info["mod"] != record["mod"]:
            raise ModError(f"FM_OVERRIDE({name}) in {record['mod']}: the mod does not define {name}")
        stock = symbols[name]
        extent = ends.get(stock, stock) - stock
        size = sizes.get(name)
        if mode != "image":
            placement, reason = "region", "runtime mode"
        elif not in_place:
            placement, reason = "region", "--no-in-place"
        elif size is None or info["section"] != f".text.{name}":
            placement, reason = "region", "not in its own .text section"
        elif size > extent:
            placement, reason = "region", f"{size} bytes exceed the stock extent {extent}"
        else:
            placement, reason = "in-place", None
        overrides.append(dict(mod=record["mod"], name=name, stock=stock, extent=extent,
                              placement=placement, reason=reason, size=size,
                              object=info["object"]))
    return overrides


def canonical_call_patches(elf, records):
    """Replace the verified declaration fields, retaining each record's name."""
    section = elf["sections"].get(".x70mod.hooks")
    patches = []
    for index, record in enumerate(records):
        if "semantic_site" not in record:
            continue
        payload = struct.pack("<4I", record["kind"], record["address"], record["value"], record["expected"])
        offset = index * RECORD.size
        if section is None or section["nobits"] or offset + len(payload) > section["size"]:
            raise ModError("canonical hook record extends beyond .x70mod.hooks")
        patches.append((section["address"] + offset, payload))
    return patches


def canonical_call_records(elf_bytes, records):
    """Resolve declaration metadata without adding any loaded payload bytes."""
    if not any("semantic_site" in r for r in records):
        return elf_bytes
    return patch_elf_many(elf_bytes, canonical_call_patches(read_elf(elf_bytes), records))


def plan_words(records, overrides, read_word, symbolize, arm_entries=None):
    """Every word write, verified against stock; conflicts fail.

    arm_entries: mod_thumb.ArmEntries of the link. A Thumb target is called
    with BLX imm by an unconditional BL hook; every other stock reference
    gets its ARM entry."""
    words = []
    by_name = {o["name"]: o for o in overrides}

    def stock_address(value):
        if not value & 1:
            return value
        if arm_entries is None:
            raise ModError(f"Thumb target 0x{value:08x} has no ARM entry in this link")
        try:
            return arm_entries.stock_address(value)
        except ValueError as error:
            raise ModError(str(error)) from error

    for record in records:
        kind, address, value = record["kind"], record["address"], record["value"]
        if kind in TABLE_KINDS:
            continue                     # X70_FINI: a table entry, no word write
        if kind == 8:
            raise ModError("unresolved semantic call selector")
        label = KINDS[kind]
        if kind == 4:
            override = by_name[record["name"]]
            if override["placement"] == "in-place":
                if value != override["stock"]:
                    raise ModError(f"{record['name']} linked at 0x{value:08x}, not its stock "
                                   f"address 0x{override['stock']:08x}")
                continue
            address, label = override["stock"], "override-entry"
        old = read_word(address)
        where = f"{label} {record['name']} at 0x{address:08x} ({symbolize(address)})"
        if kind in (1, 2):
            decoded = decode_branch(old, address)
            if decoded is None or decoded["link"] != (kind == 1):
                raise ModError(f"{where}: stock word 0x{old:08x} is not a {label}")
            if record["expected"] and record["expected"] != old:
                raise ModError(f"{where}: stock word 0x{old:08x}, expected 0x{record['expected']:08x}")
            if value & 1 and not (kind == 1 and decoded["cond"] == 0xE):
                value = stock_address(value)
            new = encode_branch(address, value, link=kind == 1, cond=decoded["cond"])
        elif kind == 11:
            # A call-returning instruction hook: the site holds a data
            # instruction, the patched word is a BL and the thunk returns
            # through its own link register.
            if record["expected"] != old:
                raise ModError(f"{where}: stock word 0x{old:08x}, expected 0x{record['expected']:08x}")
            new = encode_branch(address, value, link=True)
        elif kind in (3, 5, 12):
            if record["expected"] != old:
                raise ModError(f"{where}: stock word 0x{old:08x}, expected 0x{record['expected']:08x}")
            # A word is a Thumb function pointer only when it names one; any
            # other odd word (a constant, an instruction) is written as is.
            if kind != 3:
                value = stock_address(value)
            elif arm_entries is not None:
                value = arm_entries.entries.get(value, value)
            new = {3: lambda: value, 5: lambda: encode_branch(address, value),
                   12: lambda: LONG_BRANCH_WORD}[kind]()
        else:
            new = encode_branch(address, stock_address(value))
        if new == old:
            # One half of a relocated MOVW/MOVT pointer pair can land on the stock half by layout alone
            # (the new address shares its low or high 16 bits); the other half still changes the pointer.
            if kind == 3 and old & 0x0FB00000 == 0x03000000:
                continue
            raise ModError(f"{where}: replacement equals the stock word 0x{old:08x}")
        words.append(dict(address=address, old=old, new=new, kind=label, mod=record["mod"],
                          name=record["name"], symbol=symbolize(address),
                          **({"semantic_site": record["semantic_site"]} if "semantic_site" in record else {})))
    seen = {}
    for word in words:
        if word["address"] in seen:
            other = seen[word["address"]]
            raise ModError(f"conflict at 0x{word['address']:08x}: {other['mod']} {other['kind']} "
                           f"{other['name']} and {word['mod']} {word['kind']} {word['name']}")
        seen[word["address"]] = word
        for override in overrides:
            if override["placement"] == "in-place" and \
                    override["stock"] <= word["address"] < override["stock"] + override["size"]:
                raise ModError(f"conflict: {word['kind']} {word['name']} at 0x{word['address']:08x} "
                               f"is inside the in-place override {override['name']}")
    return sorted(words, key=lambda w: w["address"])


DISPLACED_WORD_WINDOW = 0x10000


def displaced_word_targets(words, read_word, window=DISPLACED_WORD_WINDOW):
    """Stock words that reach a long-branch hook's displaced second word.

    A long-branch hook writes `ldr pc, [pc, #-4]` at its site and the thunk address in the next
    word, so a stock branch to that next word would execute the address as an instruction. Every
    A32 b/bl and every word holding the address, within `window` bytes of the site, is reported as
    (site, displaced word, referencing address). Branches inside a function are local, so the window
    keeps unrelated data words that merely decode as branches out of the scan."""
    found = []
    for word in words:
        if word["kind"] != "long-branch":
            continue
        site = word["address"]
        displaced = site + 4
        for at in range(max(0, site - window), site + window, 4):
            if at in (site, displaced):
                continue
            try:
                value = read_word(at)
            except ValueError:
                continue
            decoded = decode_branch(value, at)
            if value == displaced or (decoded is not None and decoded["target"] == displaced):
                found.append((site, displaced, at))
    return found


def check_displaced_words(words, read_word):
    """Refuse long-branch hooks whose displaced second word a stock branch reaches; such a site
    needs a form that displaces the word before it (FM_HOOK_BL_SITE_AFTER)."""
    found = displaced_word_targets(words, read_word)
    if found:
        raise ModError("long-branch hook words that stock code reaches: " + "; ".join(
            f"0x{site:08x}: 0x{displaced:08x} is reached from 0x{at:08x}" for site, displaced, at in found))


def region_image(elf, region, size, in_place=()):
    """Materialized region bytes (zeroed .bss, the shared section's load
    image) and the section names it holds; every other allocated section
    must be an in-place override or a hook/string table."""
    placed, image = [], bytearray()
    for name, section in sorted(elf["sections"].items(), key=lambda kv: kv[1]["lma"]):
        if name in (".x70mod.hooks", ".x70mod.strings"):
            continue
        if name in {f".text.{n}" for n in in_place}:
            continue
        lma = section["lma"]
        if not region <= lma <= lma + section["size"] <= region + size:
            raise ModError(f"section {name} at 0x{lma:08x}+0x{section['size']:x} is outside the region "
                           f"0x{region:08x}+0x{size:x}")
        if not region_section(name):
            raise ModError(f"unexpected section {name} in the region (orphan input section)")
        end = lma - region + section["size"]
        image.extend(bytes(max(0, end - len(image))))
        if not section["nobits"]:
            image[lma - region:end] = section["data"]
        placed.append(dict(name=name, offset=lma - region, size=section["size"]))
    return bytes(image), placed


def region_images(elf, regions, in_place=()):
    """Materialize allocated sections into their separately reserved regions."""
    result = [dict(address=address, size=size, entry=entry, image=bytearray(), contents=[])
              for address, size, entry in regions]
    skipped = {f".text.{name}" for name in in_place}
    for name, section in sorted(elf["sections"].items(), key=lambda item: item[1]["lma"]):
        if name in (".x70mod.hooks", ".x70mod.strings") or name in skipped:
            continue
        lma = section["lma"]
        destination = next((item for item in result
                            if item["address"] <= lma <= lma + section["size"] <=
                            item["address"] + item["size"]), None)
        if destination is None:
            raise ModError(f"section {name} at 0x{lma:08x}+0x{section['size']:x} is outside every reserved region")
        if not region_section(name):
            raise ModError(f"unexpected section {name} in the region (orphan input section)")
        end = lma - destination["address"] + section["size"]
        destination["image"].extend(bytes(max(0, end - len(destination["image"]))))
        if not section["nobits"]:
            destination["image"][lma - destination["address"]:end] = section["data"]
        destination["contents"].append(dict(name=name, offset=lma - destination["address"],
                                             size=section["size"]))
    return [(item["address"], item["size"], bytes(item["image"]), item["contents"], item["entry"])
            for item in result if item["image"]]


def manifest(target, mode, mods, region, size, used, region_file, contents, words, overrides,
             sections, symbols, link_info, *, alignment, status=None, runtime=None, inits=None, libs=(),
             finis=None,
             region_name=None, extra_regions=()):
    if alignment < 32 or alignment & (alignment-1):
        raise ModError("invalid region alignment")
    in_place = [o for o in overrides if o["placement"] == "in-place"]
    reasons = ([] if mode == "runtime" else [f"mode {mode}"]) + \
        [f"override {o['name']} placed in place" for o in in_place]
    return {
        "target": target["name"],
        "firmware_sha256": target["firmware_sha256"],
        "mode": mode,
        "mods": mods,
        "libs": list(libs),
        "region": dict(address=f"0x{region:08x}", size=f"0x{size:x}", used=f"0x{used:x}", alignment=alignment,
                       **({"name": region_name} if region_name else {}),
                       **({"status": status} if status else {})),
        "regions": ([dict(address=f"0x{region:08x}", size=used, file=region_file["file"],
                          sha256=region_file["sha256"], contents=[c["name"] for c in contents],
                          sections=contents)] if used else []) + list(extra_regions),
        "words": [dict(address=f"0x{w['address']:08x}", old=f"0x{w['old']:08x}",
                       new=f"0x{w['new']:08x}", kind=w["kind"], mod=w["mod"], name=w["name"],
                       symbol=w["symbol"],
                       **({"phase": w["phase"], "site_kind": w["site_kind"]} if "phase" in w else {}),
                       **({"semantic_site": w["semantic_site"]} if "semantic_site" in w else {})) for w in words],
        "overrides": [dict(mod=o["mod"], name=o["name"], stock=f"0x{o['stock']:08x}",
                           extent=o["extent"], placement=o["placement"],
                           address=f"0x{o['address']:08x}", size=o["size"],
                           **({"phase": o["phase"]} if "phase" in o else {}),
                           **({"reason": o["reason"]} if o["reason"] else {}))
                      for o in overrides],
        "sections": sections,
        "symbols": symbols,
        "link": link_info,
        "live_safe": not reasons,
        "live_safe_reasons": reasons,
        **({"inits": [dict(mod=i["mod"], name=i["name"], address=f"0x{i['address']:08x}",
                           stage=i.get("stage", "early"),
                           **({"phase": i["phase"]} if "phase" in i else {}),
                           **({"event": i["event"], "subscriber": f"0x{i['subscriber']:08x}"}
                              if "event" in i else {})) for i in inits]} if inits is not None else {}),
        **({"finis": [dict(mod=f["mod"], name=f["name"], address=f"0x{f['address']:08x}")
                      for f in finis]} if finis is not None else {}),
        **({"runtime": runtime} if runtime is not None else {}),
        "tool_sha256": {"mod.py": sha256(Path(__file__).read_bytes()),
                        **{name: sha256((DECOMP/'tools'/name).read_bytes()) for name in
                           ('mod_availability.py','mod_port.py','mod_symbols.py','stock_code.py', 'stock_symbols.py','mod_layout.py','mod_catalog.py','mod_phase.py')},
                        "native_ui.py": sha256((LIBS/"native_ui.py").read_bytes()),
                        "catalog/hooks.json": sha256((LIBS/"resources/catalog/hooks.json").read_bytes()),
                        "x70mod.h": sha256(HEADER.read_bytes()),
                        "x70_walkthrough_native.h": sha256((HEADER.parent/'x70_walkthrough_native.h').read_bytes()),
                        **({"runtime.S": sha256(RUNTIME_SOURCE.read_bytes())} if runtime is not None else {}),
                        **({"init.S": sha256(INIT_SOURCE.read_bytes())} if inits is not None else {})},
        "built_utc": build_timestamp(),
    }


def build_timestamp():
    """The image's build time, or the reproducible build's fixed time.

    SOURCE_DATE_EPOCH fixes the date a build records, as the generated build
    info already reads it, so one source builds the same manifest twice."""
    epoch = os.environ.get("SOURCE_DATE_EPOCH")
    moment = (datetime.fromtimestamp(int(epoch), timezone.utc) if epoch
              else datetime.now(timezone.utc))
    return moment.isoformat(timespec="seconds")


def build_date():
    """The image's build date, or the reproducible build's fixed date."""
    return build_timestamp()[:10]


# ------------------------------------------------------------ runtime mode

def runtime_mod(nonce, words_capacity=WORDS_CAPACITY):
    """The control stub as an internal mod (no hooks; raw constants allowed)."""
    return dict(name=RUNTIME_MOD, directory=RUNTIME_SOURCE.parent, meta={}, sources=[RUNTIME_SOURCE],
                staging_sources=[RUNTIME_SOURCE.name],
                flags=f"-DLEASE_NONCE=0x{nonce:08x} -DX70MOD_WORDS_CAPACITY={words_capacity}",
                allow_raw=True, libs=[], lib_includes=[], aliases={})


def init_mod(mode, early=True, late=False, capacity=FINIS_CAPACITY, clear_spill_bss=False):
    """The guarded boot-event runner; image mode adds the stock boot hooks."""
    hooks = " -DX70MOD_TEARDOWN=1" if mode == "runtime" else ""
    if mode == "image":
        hooks = (" -DX70MOD_INIT_BOOT_HOOK=1" if early else "") + \
                (" -DX70MOD_INIT_LATE_HOOK=1" if late else "") + \
                (" -DX70MOD_INIT_CLEAR_SPILL_BSS=1" if clear_spill_bss else "")
    return dict(name=INIT_MOD, directory=INIT_SOURCE.parent, meta={}, sources=[INIT_SOURCE],
                staging_sources=[INIT_SOURCE.name],
                flags=f"-DX70MOD_FINIS_CAPACITY={capacity}" + hooks, allow_raw=True,
                libs=[], lib_includes=[], aliases={})


def boot_subscriptions(elf_bytes, summaries, pointer_size):
    """Describe linked boot subscribers in event and object link order."""
    image = mod_elf.load_elf(elf_bytes)
    bounds = {symbol.name: symbol['st_value'] for symbol in image.iter_symbols()
              if symbol.name.startswith(('__start_fm_ev_FM_Boot', '__stop_fm_ev_FM_Boot'))}
    width = 4 * pointer_size
    fmt = '<4I' if pointer_size == 4 else '<3QI4x'
    result = []
    for event, stage in (('FM_BootSettings', 'early'), ('FM_BootScreenOn', 'late'), ('FM_BootBackground', 'overlays')):
        start, stop = (bounds[f'__{side}_fm_ev_{event}'] for side in ('start', 'stop'))
        at = start
        for owner, _, summary in summaries:
            size = summary['sizes'].get('fm_ev_' + event, 0)
            if size % width:
                raise ModError(f'{owner}: invalid {event} subscriber section')
            for _ in range(size // width):
                raw = image.read(at, width)
                if raw is None or at + width > stop:
                    raise ModError(f'{event}: subscriber outside its linked range')
                handler, counters, label, phase = struct.unpack(fmt, raw)
                if phase not in (1, 2, 3):
                    raise ModError(f'{event}: invalid subscriber phase {phase}')
                try:
                    name = mod_elf.read_subscriber_label(image, label, event)
                except ValueError as error:
                    raise ModError(str(error)) from error
                if not handler or not counters:
                    raise ModError(f'{event}: invalid subscriber record')
                result.append(dict(mod=owner, name=name, address=handler, stage=stage,
                                   event=event, subscriber=at, phase=('startup', 'main', 'overlays')[phase - 1]))
                at += width
        if at != stop:
            raise ModError(f'{event}: linked subscriber range differs from its objects')
    return result


def teardown_version(mods, inits):
    """RUNTIME_TEARDOWN_VERSION when every mod with an initializer declares
    "runtime_teardown": "complete" in its mod.json (its TEARDOWN stops all it
    started: lib/lifetime helpers, an X70_FINI or a lifetime hold for the rest);
    otherwise 1, and the installer will not reuse its region without a restart."""
    started = {init["mod"] for init in inits}
    complete = all(item["meta"].get("runtime_teardown") == "complete"
                   for item in mods if item["name"] in started and not item["name"].startswith(LIB_PREFIX))
    return RUNTIME_TEARDOWN_VERSION if complete else 1


def plan_finis(records, inits):
    """X70_FINI records in declaration order as [{mod, name, address}], with
    ordered by object and declaration; TEARDOWN calls them in reverse. A
    function listed twice, or one that is also an initializer, fails."""
    finis = []
    found = [r for r in records if r["kind"] == FINI_KIND]
    for record in sorted(found, key=lambda r: (r.get("object") or 0, r["expected"])):
        where = f"X70_FINI({record['name']}) in {record['mod']}"
        if record["value"] == 0 or record["value"] % 4:
            raise ModError(f"{where}: address 0x{record['value']:08x} is not an aligned function")
        if any(f["address"] == record["value"] for f in finis):
            raise ModError(f"{where} appears twice")
        if any(i["address"] == record["value"] for i in inits):
            raise ModError(f"{where} is also an initializer")
        finis.append(dict(mod=record["mod"], name=record["name"], address=record["value"]))
    return finis


def fini_layout(elf, address, data, finis):
    """Fill the runtime fini table and return image bytes, ELF patches and offsets."""
    symbols = elf["symbols"]
    for name in ("x70mod_finis", "x70mod_finis_count", "x70mod_run_finis"):
        if name not in symbols:
            raise ModError(f"fini table: {name} missing from the link")
    capacity = symbols["x70mod_finis"]["size"] // 4
    if len(finis) > capacity:
        raise ModError(f"{len(finis)} X70_FINI functions exceed the table capacity {capacity}")
    table = b"".join(struct.pack("<I", f["address"]) for f in finis)
    table += bytes(4 * capacity - len(table))
    count = struct.pack("<I", len(finis))
    table_at, count_at = symbols["x70mod_finis"]["value"], symbols["x70mod_finis_count"]["value"]
    if count_at != table_at + len(table):
        raise ModError("fini table: x70mod_finis layout differs from the capacity")
    image = bytearray(data)
    image[table_at - address:table_at - address + len(table)] = table
    image[count_at - address:count_at - address + 4] = count
    return bytes(image), [(table_at, table), (count_at, count)], dict(
        finis_offset=table_at - address, finis_count_offset=count_at - address)


def default_nonce(specs, address):
    """Deterministic nonzero lease nonce for builds that do not choose one
    (the runtime placer passes a fresh random nonce)."""
    value = int(sha256(f"{sorted(specs)}:{address:08x}".encode())[:8], 16)
    return value or 1


def words_table(words, capacity=WORDS_CAPACITY):
    """x70mod_words bytes ({address, old, new} per entry, zero-padded to the
    capacity) and the count word."""
    if len(words) > capacity:
        raise ModError(f"runtime mode: {len(words)} word writes exceed the stub's capacity {capacity}")
    table = b"".join(struct.pack("<3I", w["address"], w["old"], w["new"]) for w in words)
    return table + bytes(12 * capacity - len(table)), struct.pack("<I", len(words))


def patch_elf_many(elf_bytes, patches):
    """Apply ordered (link address, bytes) writes within loaded PROGBITS sections."""
    if not patches:
        return elf_bytes
    from elftools.elf.elffile import ELFFile

    elf = ELFFile(io.BytesIO(elf_bytes))
    sections = [(section["sh_addr"], section["sh_size"], section["sh_offset"])
                for section in elf.iter_sections()
                if section["sh_flags"] & 2 and section["sh_type"] == "SHT_PROGBITS"]
    result = bytearray(elf_bytes)
    for address, payload in patches:
        size = len(payload)
        for start, extent, file_offset in sections:
            if start <= address and address + size <= start + extent:
                offset = file_offset + address - start
                if not 0 <= offset <= len(result) - size:
                    raise ModError(f"ELF patch 0x{address:08x}+{size} lies outside the file")
                result[offset:offset + size] = payload
                break
        else:
            raise ModError(f"no loaded section holds 0x{address:08x}+{size}")
    return bytes(result)


def patch_elf(elf_bytes, address, payload):
    """Write a single payload at its link address."""
    return patch_elf_many(elf_bytes, ((address, payload),))


def runtime_layout(elf, address, data, words, nonce, inits=(), init_offsets=None,
                   words_capacity=WORDS_CAPACITY, finis=(), profile=None):
    """Fill the words table in the region bytes; return (data, elf patches,
    manifest runtime block). inits/init_offsets: the filled init table.
    profile: optional target runtime facts ({source, read_alias, core,
    page_size}) for a stub that links its state at its own low cached address
    (X-Processor Pro runtime_armv7a.S); absent keeps the Cortex-R4 block and
    source hash unchanged."""
    symbols = elf["symbols"]
    for name in ("x70mod_control", "x70mod_worker_cache", "x70mod_words", "x70mod_words_count",
                 "x70mod_state"):
        if name not in symbols:
            raise ModError(f"runtime mode: {name} missing from the link")
    if symbols["x70mod_control"]["value"] != address:
        raise ModError(f"runtime mode: x70mod_control at 0x{symbols['x70mod_control']['value']:08x}, "
                       f"not the region base 0x{address:08x}")
    table, count = words_table(words, words_capacity)
    table_at, count_at = symbols["x70mod_words"]["value"], symbols["x70mod_words_count"]["value"]
    if symbols["x70mod_words"]["size"] != len(table) or count_at != table_at + len(table):
        raise ModError("runtime mode: x70mod_words layout differs from the capacity")
    image = bytearray(data)
    image[table_at - address:table_at - address + len(table)] = table
    image[count_at - address:count_at - address + 4] = count
    state = symbols["x70mod_state"]["value"]
    read_alias = UNCACHED if profile is None else int(profile["read_alias"])
    state_load = state & ~read_alias if read_alias else state
    if symbols["x70mod_state"]["section"] != ".x70mod.shared":
        raise ModError("runtime mode: x70mod_state is not in .x70mod.shared")
    if profile is None:
        if state & UNCACHED != UNCACHED:
            raise ModError("runtime mode: x70mod_state is not at the uncached alias")
    else:
        if state_load != state or not 0 < state < UNCACHED:
            raise ModError("runtime profile: x70mod_state must be linked at its low read address")
        shared = elf["sections"][".x70mod.shared"]
        if shared["address"] != state:
            raise ModError("runtime profile: x70mod_state is not first in .x70mod.shared")
        if shared["address"] < address + int(profile["page_size"]):
            raise ModError("runtime profile: shared state is inside the immutable page")
    if struct.unpack_from("<2I", image, state_load - address) != (RUNTIME_MAGIC, nonce):
        raise ModError("runtime mode: lease cookie in the region bytes differs")
    rodata = elf["sections"].get(".rodata")
    code_end = rodata["lma"] + rodata["size"] if rodata else \
        elf["sections"][".text"]["lma"] + elf["sections"][".text"]["size"]
    if profile is None:
        code_size = code_end - address
        source, source_path, core, read_alias = "decomp/mods/lib/runtime.S", RUNTIME_SOURCE, 0x4003, UNCACHED
    else:
        page = int(profile["page_size"])
        code_size = state_load - address
        if code_size % page or code_end - address > code_size:
            raise ModError("runtime profile: code and tables do not fit the immutable page")
        for name in (".data", ".bss"):
            section = elf["sections"].get(name)
            if section is not None and section["address"] < state_load:
                raise ModError(f"runtime profile: {name} is inside the immutable page")
        source, source_path = str(profile["source"]), ROOT / str(profile["source"])
        core, read_alias = int(profile["core"]), int(profile["read_alias"])
    block = dict(
        control_offset=0,
        worker_offset=symbols["x70mod_worker_cache"]["value"] - address,
        state_offset=state_load - address,
        state_address=f"0x{state:08x}",
        state_layout=RUNTIME_STATE,
        words_offset=table_at - address,
        words_count_offset=count_at - address,
        words_count=len(words),
        words_capacity=words_capacity,
        inits_count=len(inits),
        inits_early_count=sum(1 for i in inits if i.get("stage", "early") == "early"),
        finis_offset=init_offsets["finis_offset"] if init_offsets else None,
        finis_count_offset=init_offsets["finis_count_offset"] if init_offsets else None,
        finis_count=len(finis),
        code_size=code_size,
        magic=f"0x{RUNTIME_MAGIC:08x}",
        nonce=f"0x{nonce:08x}",
        operations=RUNTIME_OPERATIONS,
        source=source,
        source_sha256=sha256(source_path.read_bytes()),
    )
    if profile is not None:
        block["core"] = core
        block["read_alias"] = read_alias
    return bytes(image), [(table_at, table), (count_at, count)], block


def manifest_symbols(elf, defined):
    """Global functions and variables the mods define, with link and load
    addresses (the runtime placer pokes option variables through these)."""
    out = []
    for name, symbol in sorted(elf["symbols"].items(), key=lambda kv: kv[1]["value"]):
        if name not in defined or symbol["section"] not in elf["sections"]:
            continue
        section = elf["sections"][symbol["section"]]
        entry = dict(name=name, mod=defined[name]["mod"], address=f"0x{symbol['value']:08x}")
        if symbol["type"] == "STT_FUNC" or (symbol["type"] == "STT_NOTYPE" and section["executable"]):
            out.append(dict(entry, size=symbol["size"]))
        elif symbol["type"] == "STT_OBJECT":
            load = section["lma"] + symbol["value"] - section["address"]
            out.append(dict(entry, load_address=f"0x{load:08x}", size=symbol["size"],
                            section=symbol["section"]))
    return out


# ------------------------------------------------------------ build

def parse_region(text):
    address, size = (int(part, 0) for part in text.split(":"))
    return address, size


OVERFLOW = "mod region overflow"


def target_regions(target):
    """[(address, size, entry)] of the target's mod regions, in the order a
    build tries them ("regions"; an older single "region" is one entry)."""
    entries = target.get("regions") or ([target['region']] if target.get('region') else [])
    if not entries:
        raise ModError('No qualified mod RAM region for '+target['name'])
    return [(number(e["address"]), number(e["size"]), e) for e in entries]


def target_spill_regions(target):
    """Separately reserved image-mode BSS spill regions, in priority order."""
    entries = target.get("spill_regions", [])
    if not isinstance(entries, list):
        raise ModError("target spill_regions must be a list")
    result = []
    for entry in entries:
        initialization = entry.get("initialization")
        if initialization not in ("runtime-zero", "mod-clear") or not entry.get("io_policy"):
            raise ModError("spill region requires runtime-zero or mod-clear initialization and an I/O policy")
        address, size = number(entry["address"]), number(entry["size"])
        if initialization == "mod-clear" and not any(
                address == region_address and size == region_size
                for region_address, region_size, _ in target_regions(target)[1:]):
            raise ModError("mod-clear spill region must exactly match a non-primary target region")
        result.append(dict(entry, address=address, size=size))
    return result


def candidate_policy(specs, target_name, name, target=None):
    """Resolve the explicit mod-owned candidate policy before stock admission."""
    if len(specs) != 1:
        raise ModError('candidate region requires exactly one mod')
    item = load_mod(specs[0])
    entry = item['meta'].get('candidate_regions', {}).get(target_name, {}).get(name)
    try:
        pinned = pinned_firmware(item['meta'])
    except ValueError as error:
        raise ModError(f'candidate region: {error}') from error
    if not entry or pinned != target_name or item['libs']:
        raise ModError('candidate region requires a reviewed single-target mod without libraries')
    from decomp.tools import mod_port
    target = (strict_json.load(MODS / 'targets' / f'{target_name}.json')
              if target is None else dict(target))
    if entry.get('firmware_sha256') != target['firmware_sha256'] or not entry.get('evidence'):
        raise ModError('candidate region requires pinned firmware and evidence')
    # Candidate-only mods are outside the public bundle used to select imports
    # in facts.json. Resolve their names against the complete reviewed target map.
    firmware = mod_port.maps.registry.load(target['firmware'])
    symbol_ledger = mod_port.maps.registry.path(firmware, 'ledger') / 'mod-symbols.tsv'
    if not symbol_ledger.is_file():
        raise ModError('candidate region requires a reviewed target symbol ledger')
    target['symbol_map'] = str(symbol_ledger.relative_to(ROOT))
    candidate = dict(entry, name=name, status='candidate, pending emulator confirmation')
    target = dict(target, bss_clears=entry['declared_bss_clears'], candidate_region=candidate)
    return target, candidate


def candidate_target(specs, target_name, name):
    """Admit an explicit mod-scoped candidate against the checked target bytes."""
    from decomp.tools import mod_port

    candidate_policy(specs, target_name, name)
    # The target's located inputs remain a qualification requirement before
    # the candidate's broader reviewed import ledger is selected.
    target, stocks, _, _ = mod_port.load_target(target_name)
    target, candidate = candidate_policy(specs, target_name, name, target)
    return target, stocks, candidate


def _target_backend(name):
    """The target JSON's declared builder backend ("xpp", "xp4"), or None for the default paths."""
    path = MODS / "targets" / f"{name}.json"
    if not path.is_file():
        return None
    return strict_json.load(path).get("backend")


def _arm32_emulator_target(target_name, mode):
    if _target_backend(target_name) != "arm32-emulator":
        return None
    target = strict_json.load(MODS / "targets" / f"{target_name}.json")
    from decomp.tools.mod_arm32 import select_backend
    try:
        select_backend(target, mode)
    except ValueError as error:
        raise ModError(str(error)) from error
    return target


def xpp_availability(raws, manifest, target_name, blocked):
    """Availability rows for an X-Processor Pro build, in spec order, as the arm32 path writes
    them: a mod in `blocked` ({mod name: [reasons]}) is unavailable for those reasons, whether or
    not the build compiled it, every other mod is available, and each library unit the card build
    compiled is available."""
    rows, named = [], set()
    for raw in raws:
        name = raw["name"]
        named.add(name)
        if name in blocked:
            rows.append(dict(name=name, available=False, status="unavailable", reasons=list(blocked[name])))
        else:
            rows.append(dict(name=name, available=True, status="available", reasons=[]))
    rows += [dict(name=name, available=False, status="unavailable", reasons=list(reasons))
             for name, reasons in blocked.items() if name not in named]
    rows += [dict(name=name, available=True, status="available", reasons=[])
             for name in (row["name"] for row in manifest["mods"]) if name not in named]
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("list", help="list mods in decomp/mods")
    b = commands.add_parser("build", help="build mods into an output directory")
    b.add_argument("--mod", action="append", required=True, help="mod name or directory (repeatable)")
    b.add_argument("--require-all", action="store_true",
                   help="the default: fail if a selected mod or its required mods are unavailable")
    b.add_argument("--allow-unavailable", action="store_true",
                   help="leave out selected mods that cannot build instead of failing")
    b.add_argument("--out", type=Path,
                   help="output prefix; the command prints the completed sibling directory")
    b.add_argument("--mode", choices=("image", "runtime", "emulator", "card", "payload", "diagnostic",
                                      "recovery-diagnostic"), default="image")
    b.add_argument('--toolchain-bin', type=Path, help='diagnostic mode: explicit GCC 7.3.1 bin directory')
    b.add_argument('--replace-stock-region-sha256')
    b.add_argument("--region", type=parse_region, help="ADDR:SIZE (default: the target's)")
    b.add_argument("--candidate-region", help="explicit mod-scoped static candidate; pending emulator confirmation")
    b.add_argument("--no-in-place", action="store_true", help="never copy overrides over stock code")
    b.add_argument("--target", default="x70-110")
    b.add_argument('--build-mode',choices=('release','debug','inspection'),default='release')
    b.add_argument('--default-flags', help="replace the processor profile's default compiler flags for mod "
                   "objects (a mod's or library's own flags still apply after them)")
    b.add_argument('--xpp-define', action='append', default=[],
                   help='define an uppercase compile-time macro for an XPP/XP4 release card image (repeatable)')
    b.add_argument("--check", action="store_true", help="link and check a symbol-map target; no installable output")
    b.add_argument("--nonce", type=lambda v: int(v, 0), help="runtime mode: lease nonce (default: derived)")
    tests = commands.add_parser("test", help="run the tests of mods (default: every mod and lib)")
    tests.add_argument("names", nargs="*", metavar="MOD", help='mod name or directory, or "lib"')
    tests.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()
    if args.command == "list":
        list_mods()
        return
    try:
        if args.command == "test":
            sys.exit(0 if run_tests(args.names, 2 if args.verbose else 1) else 1)
        refuse_emulator_only(args.mod, args.mode)
        if args.xpp_define and (
                args.mode != "image" or _target_backend(args.target) not in ("xpp", "xp4")):
            raise ModError('--xpp-define is supported only for XPP/XP4 release card images')
        if args.replace_stock_region_sha256 is not None and (
                not _aarch64_cli_request(args) or args.default_flags is not None):
            raise ModError('Stock-region replacement requires an AArch64 emulator/runtime request')
        if args.mode == 'recovery-diagnostic':
            if (args.toolchain_bin or args.check or args.region or args.candidate_region
                    or args.nonce is not None or args.no_in_place or args.build_mode != 'release'
                    or args.require_all):
                raise ModError('recovery-diagnostic uses only its checked stock routine reservation')
            from decomp.tools import mod_ninja_diagnostic
            try:
                generation = mod_ninja_diagnostic.build(mod_ninja_diagnostic.Request(
                    tuple(args.mod), args.target, mode=args.mode))
                output = _ninja_cli_export(generation, args.out)
            except (ValueError, OSError) as error:
                raise ModError(str(error)) from error
            print(f"Diagnostic card: {output / 'card'}; manifest: {output / 'manifest.json'}")
            return
        if args.mode == 'diagnostic':
            if (args.toolchain_bin is None or args.check or args.region or args.candidate_region
                    or args.nonce is not None or args.no_in_place or args.build_mode != 'release'):
                raise ModError('diagnostic mode requires --toolchain-bin and refuses image/runtime options')
            from decomp.tools import mod_ninja_diagnostic
            try:
                generation = mod_ninja_diagnostic.build(mod_ninja_diagnostic.Request(
                    tuple(args.mod), args.target, mode=args.mode, toolchain_bin=str(args.toolchain_bin)))
                output = _ninja_cli_export(generation, args.out)
            except (ValueError, OSError) as error:
                raise ModError(str(error)) from error
            print(f"Diagnostic ELF only: {output / 'diagnostic.elf'}; no camera installation")
            return
        if args.toolchain_bin is not None:
            raise ModError('--toolchain-bin is supported only in diagnostic mode')
        if args.candidate_region is not None and (
                args.check or args.mode != 'image' or args.region is not None or args.nonce is not None):
            raise ModError('candidate region is separate from check/runtime/explicit-region builds')
        arm32 = _arm32_cli_request(args)
        if args.candidate_region is not None and not arm32:
            raise ModError('Candidate regions require a checked Cortex-R4 target')
        default_flags = None
        if args.default_flags is not None and (arm32 or args.check):
            try:
                default_flags = tuple(shlex.split(args.default_flags))
            except ValueError as error:
                raise ModError(str(error)) from error
        if args.check:
            from decomp.tools import mod_ninja_check, mod_port

            context = mod_ninja_check.CompileContext(mode=args.mode, word_relocations=args.mode == 'runtime',
                                                    menu_item_count=1 if args.mode == 'runtime' else 28)
            try:
                generation = mod_ninja_check.build(mod_ninja_check.Request(tuple(args.mod), target=args.target,
                    mode=args.mode, build_mode=args.build_mode, default_flags=default_flags,
                    select_available=True, compile_context=context))
                output = _ninja_cli_export(generation, args.out)
            except (OSError, ValueError, subprocess.CalledProcessError) as error:
                raise ModError(str(error)) from error
            result = json.loads((output / 'check.json').read_text())
            print(f"published {output}")
            mod_port.print_report(result)
            if not result['ok']:
                sys.exit(1)
            return
        arm32_emulator = (args.mode == 'emulator' and _target_backend(args.target) == 'arm32-emulator'
                          and args.candidate_region is None)
        if arm32 or _aarch64_cli_request(args) or arm32_emulator:
            export = args.out or (out_dir(args.mod[0], 'runtime') if args.mode == 'runtime' else None)
            output = _ninja_cli_output(
                args.mod, export, target=args.target, mode=args.mode, region=args.region,
                in_place=not args.no_in_place, nonce=args.nonce,
                build_mode=args.build_mode, require_all=not args.allow_unavailable,
                replace_stock_region_sha256=args.replace_stock_region_sha256,
                default_flags=default_flags, candidate_region=args.candidate_region)
            if args.candidate_region is not None:
                print(json.loads((output / 'candidate-manifest.json').read_text())['status'])
            print(f"published {output}")
            return
        if (args.mode == "image" and not args.check and args.candidate_region is None
                and _target_backend(args.target) in ("xpp", "xp4")):
            if args.nonce is not None or args.build_mode != 'release':
                raise ModError('the SD card backend builds image mode only, without candidate, nonce or build-mode options')
            output = _card_cli_output(args.mod, args.out, target=args.target,
                                     region=args.region, require_all=not args.allow_unavailable,
                                     xpp_defines=tuple(args.xpp_define))
            print(f"published {output}")
            return
        if _target_backend(args.target) in ('xpp', 'xp4'):
            raise ModError('the SD card backend builds image mode only, without candidate, nonce or build-mode options')
        if _target_backend(args.target) == 'arm32-emulator':
            _arm32_emulator_target(args.target, args.mode)
        raise ModError(f'Unsupported mod build mode {args.mode} for target {args.target}')
    except ModError as error:
        sys.exit(f"mod.py: {error}")


if __name__ == "__main__":
    from tools.build_guard import install_cli

    install_cli()
    if sys.argv[1:2] == ["build"]:
        from decomp.tools.build_progress import session

        with session(ROOT, "mod build"):
            main()
    else:
        main()
