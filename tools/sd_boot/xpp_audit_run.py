"""Dynamic half of the X-Processor Pro mod audit: one card on the strict graph board.

The static half (`tools.sd_boot.xpp_audit`) reads a build manifest. This module runs the
composed card (`ffsys.bin` + `ffboot.bin` from `tools.sd_boot.xpp_mods`) and a card built without
mods through the same key script on the strict XPP graph board, then decides the dynamic checks
from what the run observed:

- `entry-modes`: every watched region entry (hook branch targets and ELF function symbols) is
  attributed to the UI mode of the segment it first occurred in (`watch_pcs`, one record per
  (core, PC)). A region function that is not a hook target is stopped at its first entry per
  core and its return address read: called from mod `.text`, it is a callee of mod code and is
  covered by a declared exception for that mode whose hook was entered first; called from stock
  code (a mod function pointer stored for stock code), it must be inside a declared mode itself;
- `persistent-writes`: store watches on the target's persistent ranges stop the run at each
  write; the stopped PCs and the call-return words on the stack name the writer (a direct mod
  write, or a stock routine the mod called). Each stop records the differing bytes as runs of
  offsets with their old and new values, each core's thread name from the target's current-thread
  cell, the link registers and the physical input that preceded it, so a failing write explains
  itself in the report without a debugger. A stack word counts only when it is in the mod's
  code and follows a BL/BLX, so mod data pointers on the stack are not callers. An open region
  entry counts for the stopped core when its sp is within `ACTIVE_SPAN` below the entry sp and,
  with the target's `current_thread` cell, the core runs the ThreadX thread that entered the
  region: a thread that preempted it inside the hook is stock code. Known limit: a write that
  mod code defers to another thread (a message, an event) is not attributed to the mod; the
  stack test never caught it either, except by chance when the two stacks are adjacent. The passive
  `memory_watch_*` records the mod's own data ranges for `stock-reads` and stays inside its
  bounded record budget;
- `persistent-diff`: final persistent RAM and flash overlay of the mod card against the stock card;
- `stock-reads`: CPU reads of the mod region's data ranges by stock code, allowed only inside the
  declared reader functions;
- `stock-equivalence`: same mode trajectory, REC reached and no board failure, gated by a
  stock-vs-stock determinism control;
- `region-survival`: the mod region bytes at the end of the scenario equal the composed region;
- `stack-alignment`: every entry from stock into the mod region is classified once by its code
  (`aligns`: it aligns sp to 8 before its first call, as every xpp-hook thunk and
  FM_ALIGNED_CALLBACK does; `no-call`: it never calls; `calls`: anything else, C functions
  included). An entry fails when sp is not 8-byte aligned at a `calls` point, or when it runs on a
  stack outside the current ThreadX thread's (an interrupt or system stack) at a `calls` point:
  stock enters some interrupt paths at sp 4 mod 8, and GCC's `[sp :64]` NEON accesses then take
  an alignment fault whatever SCTLR.A says, which parks the core (X-T20 Focal freezes, 2026-11-25).
- `device-order`: from power-on through the initial REC display or SETUP_REC settle, the first
  CPU access to each 4 KiB device page must come from stock. PCs in any mod region count as mod
  code (A32 or Thumb). A stock routine called by a mod still counts as stock. The XPP GICv2
  distributor and CPU interface pages are excluded because the interrupt controller is clocked
  from reset. Access order and virtual ticks come from the bus. ThreadX tick and thread are
  sampled at the next audit stop, so the sampled context may have advanced since the access.

`run_report(..., quick=True)` is the quick pre-check: the REC group runs `quick_scenario`, the REC
and menu prefix of `scenario` only (no still, no playback), and the set-up, updater and JIG runs
are skipped.

`updater` runs the mod card's F+D start with DISP/BACK held on the ADC ladder (the target's
`audit.updater`) and the registered update on the same card under its own file name, answers the dialogs and compares progress steps and flash change ranges with the
stock card's run. `jig` starts both cards with USB power and the data link connected from the first
instruction (the service-mode start) and holds JIG: no mod entry at all, no mod-caused persistent
write, and the stock card's trajectory, persistent RAM and flash. `loader`
passes only when the card files differ from the stock card inside the declared regions and words;
loader cards stay `unchecked`.

An undecided check is `unchecked` with the reason; it never passes by default. Keys are physical
inputs only: GPIO lines and ADC bands, no guest memory writes.

    python -m tools.sd_boot.xpp_audit --run decomp/mods/xpp-hook-witness --out OUT
    python -m tools.sd_boot.xpp_audit --card CARD_DIR --out OUT

No camera I/O.
"""
from __future__ import annotations

from functools import cached_property
import bisect
import json
from pathlib import Path
import re
import struct
import time
from types import SimpleNamespace

from tools import stock_facts
from tools import firmware_registry as registry
from . import xpp_mods

FIRMWARE = 'xt20-211'
# Keys by debug-key name; each body's control catalog names the button or pad direction that sends it.
MENU, DOWN, BACK = 'EXE_M', 'DOWN', 'DISP_B'
OK, UP = 'EXE_M', 'UP'
SETUP_SETTLE = 200_000_000   # the START MENU is drawn by ~250M instructions after power-on
STEP = 1_000_000
REC_BUDGET = 900_000_000
SHOT_STEPS = 400
STEP_BUDGET = 300_000_000
PLAY_BUDGET = 800_000_000
PLAY_SETTLE = 300_000_000
PRESS, SETTLE = 30_000_000, 60_000_000
# Stock boot on the graph board: REC at about 27-41M instructions, the REC screen drawn at about
# 193M (audit card start) to 253M (walkthrough boot); keys pressed before it is drawn are ignored.
DRAW_BUDGET = 600_000_000
LCD = 0                    # the LCD output in the board's frames
# A tap is one step of a key with stock auto-repeat. Measured on the set-up date screen (UP and
# DOWN on the stock card and on aspect's card, #105 per-write log of bank0 +0x91, store 0xbbe514):
# the first step lands 0.40M-0.97M instructions after the key goes down, the first repeat no
# earlier than 9.75M after it (then about every 1-6M). A 30M hold gave about 11 steps whose last
# one fell before or after the release depending on alignment; a 4M tap gives exactly one.
TAP = 4_000_000
FIRST_STEP_MAX, FIRST_REPEAT_MIN = 970_000, 9_750_000
# The memory watch is drained after each instruction window. Its per-window cap and
# compact retained evidence bound host memory without limiting the total reads audited.
RECORD_LIMIT = 500_000
MEMORY_WATCH_WINDOW = STEP
COMPACT_READ_LIMIT = 100_000
DEVICE_TRANSACTION_LIMIT = 100_000  # records between existing STEP/instruction stops
DEVICE_PAGE = 0x1000
BANK_STRIDE = 0x1728      # settings bank stride (docs/research/firmware/settings-api.md)
CUSTOM_SLOTS = 'settings_bank_slots'   # banks 1..8: written by stock with volatile data, not compared
STACK_SCAN = 0x2000        # bytes of the near stack scanned for mod return addresses
STACK_HITS = 16            # return addresses kept per core and stop (heuristic hint only)
ACTIVE_SPAN = 0x10000      # an open activity covers sp up to this far below its entry sp
WRAPPER_SPAN = 0x100       # a hook's return address this far past a caller wrapper's entry is inside it
WRAPPER_STACK = 0x400      # the hook entry's sp is at most this far below the wrapper entry's sp
WRAPPER_FRAMES = 32        # open wrapper entries kept per core
# Owner decision 2026-11-05: mod code before the start-mode decision needs no exception when the
# audit proves it harmless (these checks all pass); mod code in the updater or JIG always fails.
# POWON_LENSDET is not here: start_mode_decide (0xbfc0e8) selects it, so it follows the decision.
PRE_DECISION_MODES = ('NONE', 'POWON')
FORBIDDEN_MODES = ('UPDATE', 'PCUPDATE', 'JIG')
PRE_DECISION_PROOF = ('persistent-writes', 'persistent-diff', 'stock-equivalence', 'updater', 'jig')
# Updater and JIG relaxation (owner decision 2026-11-05): mod code may run in these modes when
# (1) every hook entry passes through (stock runs with the caller's arguments and the caller gets
# the stock card's result), (2) mod code writes nothing there, and (3) the scenario equals the
# stock card. `updater` and `jig` report the three as conditions.
RELAXED_MODES = FORBIDDEN_MODES
TRACE_OPEN = 64            # open traced calls kept per core (older ones are dropped and counted)
TRACE_RETURNS = 16         # distinct results kept per traced call key
TRACE_STACK = 8            # caller stack words (stack arguments) compared at a decline
STACK_BELOW = 0x100       # a push/stmdb/vpush stores this far below the current sp at most
WRITE_ROWS = 64            # rows of mod stores / calls kept in a check's evidence
READ_ROWS = 256            # (range, PC, mode) rows of stock reads kept in `stock-reads`
CPSR_JSON = json.dumps({'Arm32': 'Cpsr'})
REGS = [json.dumps({'Arm32': {'R': number}}) for number in range(16)]
REG_NUMBERS = dict({f'r{number}': number for number in range(13)},
                   sb=9, sl=10, fp=11, ip=12, sp=13, lr=14, pc=15)
INPUT_ROWS = 512            # physical inputs kept in the input log (older ones are dropped and counted)
CHANGE_RUNS = 8             # runs of differing bytes named per persistent range and stop
CHANGE_BYTES = 32           # bytes named per run
THREAD_NAME_OFFSET = 0x28   # ThreadX TCB + 0x28: pointer to the copied thread name
THREAD_NAME_BYTES = 32      # bytes read at that pointer, up to the first NUL
THREAD_NAME_MIN, THREAD_NAME_MAX = 0x40000, 0x10000000   # where a name pointer may point
DIFFERING = re.compile(rb'[^\x00]+')   # runs of nonzero bytes in a difference mask
EXPLAIN_LINES = 5           # explanation lines kept per failing check
# Service mode: USB VBUS (GPIO bank 1 pin 14, high with a cable) posts KEY_JIGBOOT (0x3040) through
# 0xcfdcc4; with the configured USB PID 0xff80 (config 0x102/0x103, held by the board's profile
# flash) the start-mode decision 0xbfc0e8 requests JIG. Without the data link the ff80 session
# powers the body off after ~200M instructions, so the link is connected from power-on too.
VBUS = (1, 14)
JIG_MODE = 12
JIG_HOLD = 400_000_000
UPDATE_MODE_NAME = 'UPDATE'


def updater_final(firmware_id):
    """The last progress step of a complete install on this body (`audit.updater.final`)."""
    return xpp_mods.target_audit(xpp_mods.load_target(firmware_id))['updater']['final']


def updater_declared(firmware_id):
    """Whether the target declares `audit.updater`; without it the updater scenario is not run
    and the `updater` check stays unchecked."""
    return bool((xpp_mods.target_audit(xpp_mods.load_target(firmware_id)) or {}).get('updater'))


def update_file(firmware_id):
    """{name: bytes} of the firmware's registered update, under the file name its updater reads."""
    source = registry.source_path(registry.load(firmware_id))
    return {source.name: source.read_bytes()}

# The body's updater (progress and error reporters, final step, DISP/BACK sample) is the target's
# `audit.updater`. On the X-T20 2.11 the stock card start reaches progress 0 at 0.63G instructions
# and 4 at 6.69G (1054 s): step 0 -> 1 re-reads the whole DAT, step 3 is called once per 64 KiB
# block (819 calls).
UPDATER_WALL = 3000
UPDATER_BUDGET = 8_000_000_000   # instructions after the dialogs before the install counts as stalled
DIALOG = (OK, OK, UP, OK, OK)
R0 = json.dumps({'Arm32': {'R': 0}})
PC_JSON = json.dumps({'Arm32': {'R': 15}})
FP_JSON = json.dumps({'Arm32': {'R': 11}})
SP_JSON = json.dumps({'Arm32': {'R': 13}})
LR_JSON = json.dumps({'Arm32': {'R': 14}})


# ----------------------------------------------------------------- card subjects

def sha256(data):
    import hashlib
    return hashlib.sha256(data).hexdigest()


def number(value):
    return int(value, 0) if isinstance(value, str) else int(value)


def flash_completion_records(records):
    """Decode the pinned native completion records, retaining order and timestamps."""
    pattern = re.compile(r'Record \{ name: "X-Processor Pro flash (program|erase) complete", '
        r'fields: \[\("chip_select", Int\((\d+)\)\), '
        r'\("offset", Int\((\d+)\)\), \("size", Int\((\d+)\)\), '
        r'\("tick", Int\((\d+)\)\)'
        r'(?:, \("payload_sha256", Str\("([a-f0-9]{64})"\)\))?\] \}')
    output = []
    for record in records:
        if 'flash program' not in record.lower() and 'flash erase' not in record.lower():
            continue
        match = pattern.fullmatch(record)
        if match is None:
            raise ValueError('unrecognized native flash completion record: '+record)
        kind, chip, offset, size, tick, payload = match.groups()
        row = dict(kind=kind, chip_select=int(chip), offset=int(offset), size=int(size), tick=int(tick))
        if payload is not None:
            if kind != 'program':
                raise ValueError('flash erase completion must not carry a program payload')
            row['payload_sha256'] = payload
        output.append(row)
    return output


def flash_overlay(states):
    """{granule index: hex} of the `xpp-flash` device state; JSON carries a granule as byte values."""
    overlay = states[0]['aperture_contents']['overlay'] if states else {}
    return {str(key): bytes(value).hex() for key, value in overlay.items()}


def difference_mask(old: bytes, new: bytes) -> bytes:
    """The XOR of two equal-length prefixes: a nonzero byte wherever they differ. Computed on
    whole integers, so a stop over a 47 KiB range costs no per-byte Python loop."""
    size = min(len(old), len(new))
    return (int.from_bytes(old[:size], 'little') ^ int.from_bytes(new[:size], 'little')
            ).to_bytes(size, 'little')


def byte_runs(old: bytes, new: bytes, mask: bytes | None = None) -> list[tuple[int, str, str]]:
    """Runs of consecutive differing byte offsets: (offset, old hex, new hex).

    At most CHANGE_RUNS runs of at most CHANGE_BYTES bytes each; bytes beyond that are counted
    by the caller but not named. `mask` is their `difference_mask` when the caller has it."""
    runs = []
    for match in DIFFERING.finditer(difference_mask(old, new) if mask is None else mask):
        if len(runs) >= CHANGE_RUNS:
            break
        low = match.start()
        high = min(match.end(), low + CHANGE_BYTES)
        runs.append((low, bytes(old[low:high]).hex(), bytes(new[low:high]).hex()))
    return runs


def change_runs(bounds, base, current, names):
    """Differing bytes of the named ranges as runs, with the total changed bytes per range.

    `bounds` maps a range name to (start, end), `base` and `current` are snapshots of the same
    names. Each run is dict(range, offset, address, old, new)."""
    runs, totals = [], {}
    for name in names:
        low, _ = bounds[name]
        old, new = (base or {}).get(name), (current or {}).get(name)
        if old is None or new is None:
            continue
        mask = difference_mask(old, new)
        totals[name] = len(mask) - mask.count(0)
        runs += [dict(range=name, offset=offset, address=hex(low + offset), old=before, new=after)
                 for offset, before, after in byte_runs(old, new, mask)]
    return runs, totals


def thread_name(read_memory, tcb):
    """The ThreadX thread name behind a TCB, or None.

    TCB + THREAD_NAME_OFFSET points at the copied name; the pointer is dereferenced only inside
    the thread-name address window, and the name is printable ASCII up to the first NUL."""
    if tcb is None:
        return None
    try:
        pointer = struct.unpack('<I', read_memory(tcb + THREAD_NAME_OFFSET, 4))[0]
    except Exception:  # noqa: BLE001 - an unreadable TCB names nothing
        return None
    if not THREAD_NAME_MIN <= pointer < THREAD_NAME_MAX:
        return None
    try:
        data = read_memory(pointer, THREAD_NAME_BYTES)
    except Exception:  # noqa: BLE001 - so does an unreadable name
        return None
    text = bytes(data).split(b'\0', 1)[0]
    if not text or any(byte < 0x20 or byte > 0x7e for byte in text):
        return None
    return text.decode('ascii').rstrip() or None


class Subject:
    """One composed card and the declarations the audit resolves against it."""

    def __init__(self, name, ffboot, ffsys, *, audit=None, regions=None, words=None,
                 entries=None, data=None, code=None, instruction_spans=None,
                 symbols=None, source='', ram_image=None):
        self.name, self.ffboot, self.ffsys = name, ffboot, ffsys
        self.ram_image = ffboot if ram_image is None else ram_image
        self.audit = audit or dict(target=None, mods=[])
        self.regions = regions or []
        self.words = words or []
        self.entries = sorted(set(entries or ()))
        self.entry_pcs = sorted({entry & ~1 for entry in self.entries})
        self.thumb_entries = {entry & ~1 for entry in self.entries if entry & 1}
        self.instruction_spans = instruction_spans
        self.thumb_code = Spans((low, high) for low, high, thumb in (instruction_spans or ()) if thumb)
        self.data = sorted(([int(row[0]), int(row[1])] for row in (data or ())),
                           key=lambda row: row[0])
        # The region bytes a run must not change (.text and .rodata).
        self.code = sorted(([int(row[0]), int(row[1])] for row in (code or ())),
                           key=lambda row: row[0])
        self.symbols = {name: number(value) for name, value in (symbols or {}).items()}
        self.stock_ffboot = None
        self.source = source

    @property
    def region(self):
        for row in self.regions:
            low = number(row['address'])
            if low:
                return low, low + number(row['size'])
        return None

    @property
    def region_ranges(self):
        """Every manifest region (code, executable data text, extension), as (low, high)."""
        rows = []
        for row in self.regions:
            low = number(row['address'])
            size = number(row['size'])
            if low and size:
                rows.append((low, low + size))
        return rows

    def in_region(self, address):
        """Whether `address` lies in any owned card region, data text included."""
        return any(low <= address < high for low, high in self.region_ranges)

    @property
    def device_order_regions(self):
        return self.regions

    def code_bytes(self):
        """The composed bytes of the region's immutable .text/.rodata ranges."""
        if not self.code or self.code[-1][1] > len(self.ram_image):
            return None
        return b''.join(self.ram_image[low:high] for low, high in self.code)

    def declared_modes(self):
        return {mode for mod in self.audit.get('mods', []) for mode in mod.get('modes', [])}

    def declared_writes(self):
        """The persistent ranges the card's mods and its linked libraries declare."""
        return {row['name'] for owner in [*self.audit.get('mods', []), *self.audit.get('libs', [])]
                for row in owner.get('persistent_writes', [])}

    def writer_calls(self):
        """The stock persistent writers the mods and their libraries reference (from the build)."""
        return ([dict(row, mod=mod['name']) for mod in self.audit.get('mods', [])
                 for row in mod.get('writer_calls', [])]
                + [dict(row, library=lib['name']) for lib in self.audit.get('libs', [])
                   for row in lib.get('writer_calls', [])])

    def declared_reads(self):
        return [row for mod in self.audit.get('mods', []) for row in mod.get('stock_reads', [])]

    def exception_entries(self):
        """{region entry: set(modes)} of the declared exceptions, by their hook branch targets."""
        allowed = {}
        by_symbol = {}
        for word in self.words:
            by_symbol[word.get('symbol') or word.get('name')] = word
        for mod in self.audit.get('mods', []):
            for exception in mod.get('exceptions', []):
                for hook in exception['hooks']:
                    word = by_symbol.get(hook['name'])
                    if word is None:
                        continue
                    target = branch_target(int(word['new'], 16), int(word['address'], 16))
                    if target is not None:
                        allowed.setdefault(target, set()).update(exception['modes'])
                        if callee := self.thumb_veneer_target(target):
                            allowed.setdefault(callee, set()).update(exception['modes'])
        return allowed

    def thumb_veneer_target(self, address):
        if 0 <= address <= len(self.ram_image) - 8 and self.in_code(address):
            instruction, target = struct.unpack_from('<II', self.ram_image, address)
            if instruction == 0xe51ff004 and target & 1 and target & ~1 in self.thumb_entries:
                return target & ~1
        return None

    def hook_targets(self):
        """Region addresses stock code branches to through the card's hook words."""
        return set(self.hook_sites().values())

    def hook_branches(self):
        """Yield stock hook site, mod target, and native continuation details."""
        low_high = self.region
        words = {number(word['address']): word for word in self.words}
        for address, word in words.items():
            if word.get('kind') == 'card-word':
                continue
            new = number(word['new'])
            if word.get('kind') == 'long-branch':
                literal = words.get(address + 4, {})
                if (new != 0xe51ff004 or literal.get('kind') != 'word' or
                        not word.get('name') or literal.get('name') != word['name']):
                    continue
                target = number(literal['new'])
                if target & 3:
                    continue
                first, second = number(word['old']), number(literal['old'])
                mask = first & 0xffff
                # The long trampoline replays a native PUSH and an ADD fp,sp,#imm.
                # Keep unsupported prologues attributed until their caller returns.
                frame = None
                if (first & 0xffffa000 == 0xe92d0000 and mask and
                        second & 0xfffff000 == 0xe28db000):
                    amount, rotate = second & 0xff, 2 * ((second >> 8) & 0xf)
                    frame = (4 * mask.bit_count(),
                             ((amount >> rotate) | (amount << (32 - rotate))) & 0xffffffff)
                continuation = address + 8 if frame else None
            else:
                target = branch_target(new, address)
                continuation = None if is_call(new) else address + 4
                frame = None
            if target is not None and (low_high is None or self.in_region(target)):
                yield address, target, continuation, frame

    def hook_sites(self):
        """{stock hook address: region target} of the card's hook words."""
        return {site: target for site, target, _, _ in self.hook_branches()}

    def hook_fallthroughs(self):
        """Native continuations of branches without link into the region."""
        return {continuation: (site, target, frame)
                for site, target, continuation, frame in self.hook_branches()
                if continuation is not None}

    def handoff_instructions(self):
        """Only uniquely sourced instruction thunks have an exact displaced word."""
        sources = {}
        words = {number(word['address']): word for word in self.words}
        for site, target in self.hook_sites().items():
            sources.setdefault(target, []).append(site)
        return {target: (sites[0], number(words[sites[0]]['old']))
                for target, sites in sources.items()
                if len(sites) == 1 and words[sites[0]].get('kind') == 'insn'}

    def in_code(self, address):
        """Whether `address` is inside the region's immutable code (.text/.rodata) ranges."""
        spans = getattr(self, '_code_spans', None)
        if spans is None:
            spans = self._code_spans = Spans(self.code)
        return address in spans

    @property
    def mod_read_pc_ranges(self):
        # The primary region also covers legacy cards without ELF ranges.
        # Composed cards may have executable text in a separate extent.
        spans = [tuple(row) for row in self.code]
        if self.region is not None:
            spans.append(self.region)
        return _coalesce_watch_ranges(sorted(spans)) or None

    def call_returns(self):
        """Tagged return addresses after decoded calls in executable spans."""
        returns = getattr(self, '_call_returns', None)
        if returns is None:
            _, calls = region_instructions(self)
            returns = self._call_returns = {
                (pc + insn.size) | int(pc in self.thumb_code) for pc, insn in calls.items()
            }
        return returns


def _coalesce_watch_ranges(ranges):
    """Union valid adjacent/overlapping watch ranges without filling gaps.

    The native watcher caps its input at 256 ranges before doing its own union.
    A separately compiled mod can have more than that many adjacent ELF object
    symbols, though the exact covered bytes are compact. Keep malformed ranges
    separate so normalization cannot hide a declaration error from native.
    """
    valid, invalid = [], []
    for low, high in ranges:
        if low < 0 or low >= high or high > 1 << 32:
            invalid.append((low, high))
        else:
            valid.append((low, high))
    merged = []
    for low, high in sorted(valid):
        if merged and low <= merged[-1][1]:
            merged[-1][1] = max(merged[-1][1], high)
        else:
            merged.append([low, high])
    return sorted([tuple(row) for row in merged] + invalid)


class Spans:
    """Union membership over half-open address spans in O(log n).

    A composed card's data ranges arrive as one row per ELF symbol (thousands of adjacent
    ranges); the memory watch drains millions of records, so a linear `any(low <= address <
    high ...)` over the raw rows costs most of a run's time. This keeps the exact union of the
    rows: overlapping and adjacent rows merge, and a malformed row stays a plain span whose
    membership is the same test as before.
    """

    def __init__(self, ranges):
        rows = _coalesce_watch_ranges(ranges)
        self._bisect = bisect.bisect_right
        self.starts = [low for low, _ in rows]
        self.ends = []
        highest = None
        for _, high in rows:
            highest = high if highest is None else max(highest, high)
            self.ends.append(highest)

    def __bool__(self):
        return bool(self.starts)

    def __contains__(self, address):
        index = self._bisect(self.starts, address) - 1
        return index >= 0 and address < self.ends[index]


def is_call(word):
    """Whether an A32 word is BL imm, BLX imm or BLX register (a return address follows it)."""
    if word >> 25 == 0b1111101:                       # BLX imm (unconditional space)
        return True
    if word >> 28 == 0xF:
        return False
    return (word & 0x0F000000) == 0x0B000000 or (word & 0x0FFFFFF0) == 0x012FFF30


def handoff_word_may_apply(word):
    """Whether `arm32_audit_handoffs.stock_handoff` can return a Handoff for this displaced word."""
    return (word & 0xfe000000 == 0xea000000 or
            (word & 0xffff0000 == 0xe8bd0000 and word & 0x8000 and not word & 0x2000))


def branch_target(word, pc):
    """A32 B/BL target of `word` at `pc`, or None when it is not a branch."""
    if (word >> 25) & 7 != 0b101 or (word >> 28) == 0xF:
        return None
    delta = (word & 0xFFFFFF) << 2
    if delta & 0x2000000:
        delta -= 0x4000000
    return (pc + 8 + delta) & 0xFFFFFFFF


def stock_tailcall_points(subject):
    """Resolve and check each declared stock handoff against the composed image."""
    rows = (subject.audit.get('target') or {}).get('stock_tailcalls', [])
    if not rows:
        return {}
    words = {number(word['address']): word for word in subject.words}
    hook_sites = subject.hook_sites()
    points = {}
    for row in rows:
        symbol = row['symbol']
        address = subject.symbols.get(symbol)
        if address is None or not subject.in_code(address):
            raise ValueError(f"{symbol}: stock tailcall symbol is missing from mod code")
        if subject.ram_image[address:address + 4] != (0xE12FFF1C).to_bytes(4, 'little'):
            raise ValueError(f"{symbol}: stock tailcall is not `bx r12`")
        site = row['hook_site']
        hook = words.get(site)
        if hook is None:
            raise ValueError(f"{symbol}: stock hook is missing from the card")
        original = number(hook['old'])
        if original & 0x01000000 == 0 or branch_target(original, site) != row['target']:
            raise ValueError(f"{symbol}: stock hook is not the expected BL")
        hook_entry = hook_sites.get(site)
        if hook_entry is None:
            raise ValueError(f"{symbol}: stock hook does not branch into this card")
        point = dict(row, address=address, hook_entry=hook_entry)
        long_branch = hook.get('kind') == 'long-branch'
        if long_branch != ('continuation_symbol' in row):
            raise ValueError(f"{symbol}: only a two-word long branch requires a continuation symbol")
        if long_branch:
            resume = subject.symbols.get(row['continuation_symbol'])
            if resume is None or resume & 3 or not subject.in_code(resume):
                raise ValueError(f"{symbol}: continuation symbol is missing from ARM mod code")
            displaced = number(words[site + 4]['old'])
            if subject.ram_image[resume:resume + 4] != displaced.to_bytes(4, 'little'):
                raise ValueError(f"{symbol}: continuation does not replay the second displaced word")
            point['continuation'] = resume
        points[address] = point
    return points


def stock_card(firmware_id=FIRMWARE):
    """The same card built without mods (no region, no card words)."""
    base, files, _ = xpp_mods.base_image(firmware_id)
    return Subject('stock', base.data, files['ffsys.bin'], source='fujimod.recovery.build')


def built_card(firmware_id, mod_directories, root, *, thumb=False, arm_size_policy=False):
    """Build one mod card; return (subject, build manifest, card directory)."""
    root = Path(root)
    build = xpp_mods.request_build(firmware_id, mod_directories, root / 'build', thumb=thumb,
                                   arm_size_policy=arm_size_policy)
    manifest = json.loads((build / 'manifest.json').read_text())
    card = xpp_mods.compose_card(firmware_id, build, root / 'card')
    return (Subject('mod', (root / 'card' / 'ffboot.bin').read_bytes(),
                    (root / 'card' / 'ffsys.bin').read_bytes(),
                    audit=card.get('audit'), regions=manifest.get('regions'),
                    words=manifest.get('words'), symbols=manifest.get('symbols'),
                    entries=card.get('region_entries'),
                    instruction_spans=card.get('instruction_spans'),
                    data=card.get('region_data'), code=card.get('region_code'), source='built'),
            manifest, root / 'card')


def existing_card(directory):
    """A composed card directory: ffsys.bin, ffboot.bin and the manifest the audit reads."""
    directory = Path(directory)
    ffboot = (directory / 'ffboot.bin').read_bytes()
    path = directory / 'ffsys.bin'
    manifest = json.loads((directory / 'manifest.json').read_text())
    witness = manifest.get('witness')
    if witness and not manifest.get('region_entries'):
        # The loader-witness card names its entry thunk, counter routine and state extents.
        symbols = witness['symbols']
        entries = sorted(row['address'] for name, row in symbols.items()
                         if name.endswith(('_entry', '_note')))
        data = [[row['address'], row['address'] + max(row['size'], 4)]
                for name, row in symbols.items() if name.endswith('_state')]
        card = Subject(manifest.get('kind', 'loader-witness'), ffboot,
                       path.read_bytes() if path.is_file() else None,
                       regions=[dict(name='witness', address=hex(witness['code'][0]),
                                     size=hex(max(witness['data'][1], witness['code'][1])
                                              - witness['code'][0]),
                                     sha256=sha256(ffboot[witness['code'][0]:
                                                          max(witness['data'][1],
                                                              witness['code'][1])]))],
                       entries=entries, data=data,
                       code=[[witness['code'][0], witness['code'][1]]], source=str(directory))
        stock = directory / 'stock-ffboot.bin'
        card.stock_ffboot = stock.read_bytes() if stock.is_file() else None
        return card
    return Subject(manifest.get('kind', 'card'), ffboot,
                   path.read_bytes() if path.is_file() else None,
                   audit=manifest.get('audit'), regions=manifest.get('regions'),
                   words=manifest.get('words'), entries=manifest.get('region_entries'),
                   data=manifest.get('region_data'), code=manifest.get('region_code'),
                   instruction_spans=manifest.get('instruction_spans'),
                   symbols=manifest.get('symbols'),
                   source=str(directory))


# ----------------------------------------------------------------- run session

def body_lines(firmware_id, entry):
    """The body's GPIO key lines ({'S1', 'S2', 'PLAY'}: (bank, bit), low when pressed) and focus
    selector rows, as its walkthrough catalog declares them."""
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xpp.walkthrough import gpio_lines
    lines, focus = gpio_lines(CameraCatalog.load(firmware_id, entry=entry).data['inputs'])
    return dict(S1=lines['shutter_half'], S2=lines['shutter_full'], PLAY=lines['playback']), focus


def key_control(controls, key):
    """(control ID, direction or None) of the one button or pad direction whose press sends the
    debug key: the X-T20 has a button per selector direction, the X-H1 one selector pad."""
    matches = []
    for control_id, control in controls.items():
        behavior = control.get('behavior') or {}
        if behavior.get('kind') == 'button' and behavior.get('press') == dict(kind='debug_key', name=key):
            matches.append((control_id, None))
        if behavior.get('kind') == 'pad':
            matches += [(control_id, direction) for direction, binding in (behavior.get('directions') or {}).items()
                        if binding == dict(kind='debug_key', name=key)]
    if len(matches) != 1:
        raise ValueError(f'{key}: the control catalog names {len(matches)} buttons or pad directions for it')
    return matches[0]


class LoggedInputs:
    """An ADC input set whose presses and releases also enter the session's input log. A press
    names a debug key (`MENU`, `DOWN`, ...), resolved through the body's control catalog."""

    def __init__(self, session: 'Session', inputs) -> None:
        self.session, self.inputs, self.last_press = session, inputs, None

    def press(self, key):
        control, direction = key_control(self.inputs.controls, key)
        self.session.record_input('adc', f'press {key}')
        self.last_press = key
        return self.inputs.press(control, direction)

    def release(self):
        self.session.record_input('adc', f'release {self.last_press}' if self.last_press else 'release')
        self.last_press = None
        return self.inputs.release()

    def __getattr__(self, name):
        return getattr(object.__getattribute__(self, 'inputs'), name)


class DeviceOrder:
    """Retain the earliest device accesses needed to decide the order of each page."""

    def __init__(self, ranges, gic, regions):
        self.ranges = sorted(set(ranges))
        self.regions = Spans((number(row['address']), number(row['address']) + number(row['size']))
                             for row in regions)
        self.excluded = {gic[name]: 'GICv2 cluster interrupt controller clocked from reset'
                         for name in ('distributor', 'cpu_interface') if name in gic}
        self.records = 0
        self.mod = {}
        self.stock = {}
        self.error = None
        self.active = False
        self.complete = False

    def begin(self, native):
        try:
            native.transaction_watch_begin(self.ranges, DEVICE_TRANSACTION_LIMIT)
            self.active = True
        except (AttributeError, RuntimeError, ValueError) as error:
            self.error = str(error)

    def flush(self, native, sample, *, rearm):
        if not self.active:
            return
        self.active = False
        try:
            batch = json.loads(native.transaction_watch_end())
            if batch['omitted']:
                raise ValueError(f"bus transaction watch omitted {batch['omitted']} accesses")
        except (AttributeError, RuntimeError, ValueError) as error:
            self.error = str(error)
            return
        self.observe(batch['transactions'], sample)
        if rearm:
            self.begin(native)

    def observe(self, rows, sample):
        """Consume a batch in bus dispatch order, including ties in virtual time."""
        self.records += len(rows)
        context = {}
        for row in rows:
            address = row['address']
            first = address & -DEVICE_PAGE
            last = (address + row['size'] - 1) & -DEVICE_PAGE
            for block in range(first, last + 1, DEVICE_PAGE):
                if block in self.excluded or block in self.stock:
                    continue
                pc = row['pc'] & ~1
                first_accesses = self.mod if pc in self.regions else self.stock
                if block in first_accesses:
                    continue
                core = row['cpu']
                if core not in context:
                    context[core] = sample(core)
                first_accesses[block] = dict(pc=pc, address=address, kind=row['operation'],
                                            core=core, virtual_tick=row['tick'], **context[core])

    def evidence(self):
        return dict(
            records=self.records, complete=self.complete, error=self.error,
            has_regions=bool(self.regions), watched_ranges=self.ranges,
            excluded=[dict(block=hex(block), reason=reason)
                      for block, reason in sorted(self.excluded.items())],
            unobserved=[dict(start=hex(low), end=hex(high), reason=self.error or 'no accesses recorded')
                        for low, high in self.ranges] if self.error or not self.records else [],
            violations=[dict(block=hex(block), mod=mod, stock=self.stock.get(block))
                        for block, mod in sorted(self.mod.items())])


class Session:
    """One strict card start with the mode timeline, region entry watches and persistent checks."""

    def __init__(self, subject, firmware_id=FIRMWARE, *, card_files=None, disp_back=False,
                 persistent=True, profile=True, usb=False, caller_wrappers=None, trace_sites=None,
                 mod_writes=False, region_shard=None, board_factory=None, flash_operations=False,
                 observe_device_order=False):
        from fujimod.emulator.board import make_board
        from emulator.boards.boot_profile import resolve_boot
        from tools.emulator.prepare.xpp import card_definition
        self._flash_operations = flash_operations
        self._wall_start = time.monotonic()
        self.mode_walls = []
        self.subject = subject
        self.entry = registry.load(firmware_id)
        self.facts = json.loads(stock_facts.firmware_file(self.entry, 'facts.json').read_text())['facts']
        self.keys, self.focus = body_lines(firmware_id, self.entry)
        self.gpio_names = {**{line: name for name, line in self.keys.items()}, VBUS: 'VBUS'}
        self.modes = self.facts['ui_modes']['value']
        self.ui_mode = self.facts['ui_mode']['value']
        target = xpp_mods.target_audit(xpp_mods.load_target(firmware_id)) or {}
        self.names = {value: name for name, value in (target.get('modes') or {}).items()}
        self.updater = target.get('updater')
        if disp_back and self.updater is None:
            raise ValueError(f'{firmware_id}: the updater scenario needs the target\'s audit.updater')
        self.writers = {row['address']: dict(name=name, ranges=row['ranges'])
                        for name, row in (target.get('persistent_writers') or {}).items()}
        self.stock_tailcall_points = stock_tailcall_points(subject)
        # The per-core current ThreadX TCB cell: an activity belongs to the thread that entered
        # the region, so a preempted thread's open activity does not count on the next thread.
        self.thread_cell = (target.get('current_thread') or {}).get('address')
        # The software-timer dispatcher runs every callback on its own stack below the literal at
        # this symbol (lib/lifetime moves it so callbacks start 8-byte aligned; the stack gate
        # checks that word): a fixed entry depth, not an interrupt stack.
        symbols = xpp_mods.load_target(firmware_id).get('symbols') or {}
        literal = symbols.get('software_timer_dispatch_stack_top')
        self.timer_stack_literal = int(str(literal), 0) if literal else None
        tick = symbols.get('kernel_tick_count')
        self.kernel_tick = number(tick) if tick is not None else None
        self.input_reads = target.get('emulator_input_reads') or []
        self._declared_read_ranges = {}
        for row in subject.declared_reads():
            pc = number(row['reader_address'])
            self._declared_read_ranges.setdefault(pc, []).append(
                (number(row['data_start']), number(row['data_end'])))
        self.writer_hits = []
        self.input_log = []
        self.inputs_dropped = 0
        self.points = set()
        self._pointed = set()
        self.ranges = {name: (row['start'], row['start'] + row['size'])
                       for name, row in (target.get('persistent') or {}).items()}
        definition, assets, options = card_definition(
            resolve_boot(firmware_id), subject.ffboot,
            storage_profile='profile' if profile else None,
            camera_settings=xpp_mods.ui_settings(firmware_id) if profile else None, card_files=card_files)
        self.device_order_definition = definition
        self.board = board = (board_factory or make_board)(definition, assets)
        board.set_execution_policy('exact')
        self.adc_samples = list(options['xpp_adc']['samples'])
        if disp_back:
            self.adc(self.updater['disp_back']['channel'], self.updater['disp_back']['value'])
        # The focus selector at MF is set before power-on.
        for bank, pin, high in self.focus['mf']:
            self.gpio((bank, pin), high)
        self.timeline = [(0, self.read_mode())]
        self.failure = None
        self.entries = []
        self.stops = []
        self.calls = []
        self._persistent = persistent
        self._watching = False
        self._watch_start = None
        self._watch_ranges = []
        self._snapshot = None
        self.scenario_error = None
        self.phases = []
        # The stock menu reader, built lazily on the first observed screen. A session whose
        # contract or menu state cannot be read keeps that error for every phase.
        self._menu = None
        self._menu_error = None
        self._memory_active = False
        self._memory_watch_violation = None
        self._memory_raw_records = 0
        self._memory_reads = 0
        self._memory_on_mod_stack = 0
        self._memory_read_records = {}
        self._memory_window_start = None
        # Half-open union of the mod's data ranges, tested once per drained watch record.
        self._data_spans = Spans(subject.data)
        # While `poll_calls` drains one stopped batch, the board does not execute: the
        # instruction count, UI mode and each core's ThreadX TCB are constant, so the event
        # handlers read them once instead of once per event.
        self._batch = None
        self._frames = 0
        self._lcd_lit = False
        # Region functions that are not hook targets: stop each at its first entry per core and
        # keep the return address, which tells a callee of mod code from an entry by stock code.
        callees = (set(subject.entry_pcs) - subject.hook_targets()
                   if subject.region is not None else set())
        self.callee_points = {core: set(callees) for core in range(2)}
        self.callers = []
        # Live mod activity: every entry into the region from stock code (hook targets, and region
        # functions first entered from stock code) opens an activity on that core with the
        # caller's lr and sp; it closes when that lr is reached with the same sp, or when the
        # hook's trampoline falls through to the stock original (hook address + 4).
        self.hook_points = set(subject.hook_targets()) if subject.region is not None else set()
        self.stock_tailcall_runs = []
        self.stock_tailcall_errors = []
        # A BL's next instruction is a native return address. The normal
        # return observer matches its caller frame, including SP. Treating
        # it as a trampoline exit can close a preempted invocation instead.
        self.fallthrough = subject.hook_fallthroughs() if subject.region is not None else {}
        self.activity = {core: [] for core in range(2)}
        self.return_points = {core: set() for core in range(2)}
        self.activity_count = 0
        # Exact native exits of observational mid-function instruction hooks.
        # The old LR is not a caller return at a displaced POP/B/BL site.
        self.handoff_words = subject.handoff_instructions()
        self.handoff_points = {core: set() for core in range(2)}
        self.stock_handoffs = []
        self.region_calls = {}
        # sp at each stock -> region entry (`stack-alignment`): {pc: row}, entry code kinds and
        # thread stack bounds {tcb: (start, end) or None}.
        self.stack_entries = {}
        self._entry_kinds = {}
        self._thread_stacks = {}
        # Callers of region entries from stock code: (pc, mode, core, lr, lr2) with the count and
        # the first r0. `caller_wrappers` {name: address} are thin stock wrappers (a generic getter
        # that only calls the hooked body): their entries are observed too, and a region entry whose
        # lr lies in a wrapper gets the wrapper's own caller as lr2 (method `wrapper-entry`).
        self.caller_wrappers = ({int(str(address), 0): name for name, address in caller_wrappers.items()}
                                if caller_wrappers and subject.region is not None else {})
        self.wrapper_frames = {core: [] for core in range(2)}
        self.region_callers = {}
        self.points |= set(self.caller_wrappers)
        # Calls of the hooked stock functions, observed at their stock entries on every card alike:
        # r0-r3, the caller's lr and sp, and r0 when the caller resumes. On the mod card the hook's
        # fall-through tells a decline (the stock body runs for the caller) from an answer.
        self.trace_sites = ({int(str(address), 0): name for name, address in trace_sites.items()}
                            if trace_sites else {})
        self.trace_open = {core: [] for core in range(2)}
        self.trace_returns = {core: set() for core in range(2)}
        self.traced = {}
        self.trace_lost = 0
        self.points |= set(self.trace_sites)
        self.points |= set(self.stock_tailcall_points)
        # Stores and calls by mod code: points on every store and BL/BLX instruction of the
        # region, evaluated in the relaxed modes only (mod card, updater and JIG scenarios).
        self.store_points, self.call_points, self.instruction_error = {}, {}, None
        self.mod_writes, self.mod_calls, self.scratch_writes = {}, {}, {}
        self._mod_writes = bool(mod_writes and subject.region is not None)
        if self._mod_writes:
            try:
                self.store_points, self.call_points = region_instructions(subject)
                if region_shard is not None:
                    self.store_points, self.call_points = shard_points(
                        self.store_points, self.call_points, *region_shard)
            except Exception as error:  # noqa: BLE001 - no decoder is reported, never a pass
                self.instruction_error = f'{type(error).__name__}: {error}'
            self.points |= set(self.store_points) | set(self.call_points)
        self._early_snapshot = None
        if usb:
            # USB power and the data link from the first instruction (the service-mode start).
            self.gpio(VBUS, True)
            board.native.xpp_usb_link('usb', True)
        if subject.entries:
            board.native.watch_pcs(subject.entry_pcs)
        if subject.region is not None and self.writers:
            # A stock persistent writer entered with mod code on the stack is a mod-caused write,
            # even when the store itself is deferred past the mod frame.
            self.points |= set(self.writers)
        self._apply_points()
        # Stock reads of the mod's data ranges are recorded from power-on, before the start-mode
        # decision too (the persistent store watches still start with the first UI mode). The
        # mod's own accesses are not recorded: `read_check` skips them, and the busiest mods
        # would otherwise fill the record bound with them.
        if persistent and subject.data:
            self._watch_ranges = _coalesce_watch_ranges(subject.data)
            excluded = subject.mod_read_pc_ranges
            board.native.memory_watch_begin(self._watch_ranges, limit=RECORD_LIMIT,
                                            exclude_pcs=excluded)
            self._memory_active = True
            self._read_start = 0
            self._memory_window_start = board.instructions
        else:
            self._read_start = None
        self.device_order = None
        if observe_device_order:
            definition = self.device_order_definition
            ranges = [(row['physical'], row['physical'] + row['size'])
                      for row in definition.execution['peripherals']]
            self.device_order = DeviceOrder(ranges, definition.devices.get('gic') or {},
                                            subject.device_order_regions)
            self.device_order.begin(board.native)

    def add_points(self, addresses):
        """Stop both cores at these entry PCs (in addition to the points already set)."""
        self.points |= set(addresses)
        self._apply_points()

    def _apply_points(self, cores=(0, 1)):
        for core in cores:
            merged = (self.points | self.callee_points[core] | self.hook_points
                      | set(self.fallthrough) | self.return_points[core] | self.trace_returns[core]
                      | self.handoff_points[core])
            if merged or core in self._pointed:
                self.board.native.instruction_points(core, sorted(merged))
                self._pointed.add(core)

    # -- inputs and state

    def record_input(self, source, action):
        """Record one physical input at the current instruction count (bounded)."""
        if len(self.input_log) >= INPUT_ROWS:
            self.inputs_dropped += 1
            return
        self.input_log.append(dict(instructions=self.clock(), input=source, action=action))

    def gpio(self, line, high):
        """Drive a GPIO line and record it in the input log."""
        self.record_input(self.gpio_names.get(line, f'gpio {line[0]}/{line[1]}'),
                          'high' if high else 'low')
        self.board.native.xpp_gpio_input('gpio', *line, high)

    def adc(self, channel, value):
        """Set an ADC ladder sample and record it in the input log."""
        self.record_input('adc', f'adc {channel}={value}')
        self.board.native.xpp_adc_input('adc', channel, value)

    def after_input(self, instructions):
        """The latest recorded input at or before a point, with the instructions since it."""
        for row in reversed(self.input_log):
            if row['instructions'] <= instructions:
                return dict(row, delta=instructions - row['instructions'])
        return None

    def link_registers(self):
        """Each core's link register."""
        return [self.board.native.reg_read(core, LR_JSON) for core in range(2)]

    def threads(self):
        """Each core's running thread as (core, tcb, name), or None without the current-thread
        cell; an unreadable or unnamed TCB gives a None name."""
        if self.thread_cell is None:
            return None
        rows = []
        for core in range(2):
            tcb = self.current_thread(core)
            rows.append(dict(
                core=core, tcb=None if tcb is None else hex(tcb),
                name=None if tcb is None else thread_name(
                    lambda address, size: bytes(self.board.read_memory(address, size, 0)), tcb)))
        return rows

    def read_mode(self):
        batch = getattr(self, '_batch', None)
        if batch is not None:
            if batch['mode'] < 0:
                batch['mode'] = self.board.read_memory(self.ui_mode, 1, 0)[0]
            return batch['mode']
        return self.board.read_memory(self.ui_mode, 1, 0)[0]

    def drain(self):
        frames = self.board.native.take_frames()
        self._frames += len(frames)
        for output, _sequence, _width, _height, rgba in frames:
            if output == LCD:
                self._lcd_lit = any(bytes(rgba)[0::4])

    def drawn(self):
        """The latest LCD frame is lit and the display's OSD layer group is on."""
        if not self._lcd_lit:
            return False
        states = json.loads(self.board.native.device_states('xpp-display-output'))
        # The first declared output is the rear LCD (output 1 of the controller); a board may
        # declare more outputs after it.
        return bool(states) and bool(dict(states[0]['words']).get(0, 0) & 1 << 2)

    @cached_property
    def _stock_screens(self):
        from emulator.viewer.camera_catalog import CameraCatalog
        from emulator.viewer.xpp.stock_screens import StockScreens
        return StockScreens(CameraCatalog.load(self.entry['id'], entry=self.entry))

    def rec_ready(self):
        """Require stock's requested REC sub-screen as well as a lit display."""
        return self._stock_screens.rec_ready(self.board, self.drawn())

    def flush_memory_watch(self, *, rearm=True):
        """Compact one bounded memory-watch window and optionally begin the next one.

        `stock-reads` needs the access address, width, PC, SP, core, and mode. It does not use
        the native observer's before/after bytes, sampled pointers, or per-access timing, so
        repeated reads with the same audit meaning can be counted together here.
        """
        if not self._memory_active:
            return
        board = self.board
        state = board.native.memory_watch_state()
        self._memory_raw_records += len(state.get('records', []))
        if state.get('violation') and self._memory_watch_violation is None:
            self._memory_watch_violation = state['violation']
        for record in state.get('records', []):
            if record.get('source') != 'cpu-read':
                continue
            address = record.get('address')
            if type(address) is not int or address not in self._data_spans:
                continue
            size, pc = record.get('size'), record.get('pc')
            sp, core = record.get('sp'), record.get('core')
            self._memory_reads += 1
            if pc is not None and (self.subject.in_code(pc) or self.subject.in_region(pc)):
                continue
            if sp is not None and sp in self._data_spans:
                self._memory_on_mod_stack += 1
                continue
            if type(size) is int and size > 0 and any(
                    low <= address and address + size <= high
                    for low, high in self._declared_read_ranges.get(pc, ())):
                continue
            mode = mode_of(record, self.timeline)
            key = (address, size, pc, mode)
            row = self._memory_read_records.get(key)
            if row is not None:
                row['count'] += 1
                continue
            if len(self._memory_read_records) >= COMPACT_READ_LIMIT:
                if self._memory_watch_violation is None:
                    self._memory_watch_violation = (
                        f'Audit compact memory-watch evidence exceeded its '
                        f'{COMPACT_READ_LIMIT} unique read bound'
                    )
                continue
            self._memory_read_records[key] = dict(
                source='cpu-read', address=address, size=size, pc=pc,
                core=core, instructions=record.get('instructions'), mode=mode, count=1)
        board.native.memory_watch_end()
        self._memory_active = False
        if rearm and self._memory_watch_violation is None:
            excluded = self.subject.mod_read_pc_ranges
            board.native.memory_watch_begin(self._watch_ranges, limit=RECORD_LIMIT,
                                            exclude_pcs=excluded)
            self._memory_active = True
            self._memory_window_start = board.instructions

    def inputs(self):
        from emulator.viewer.xpp.inputs import XppAdcInputs
        from tools.bringup.reference_inputs import _catalog_controls
        selected = _catalog_controls(self.entry, root=registry.ROOT)
        return LoggedInputs(self, XppAdcInputs(
            self.board, selected['physical_controls'], selected['control_ids'],
            self.facts['cfgdata_location'], self.adc_samples,
            firmware_id=self.entry['id'], body_id=selected['body']['id'],
            connections=selected['body']['connections']))

    # -- execution

    def watch_begin(self):
        if self._watching or not self._persistent:
            return
        # The passive watch covers the mod's data ranges (stock reads of them); the persistent
        # ranges are watched with store watches, which stop the run and cost no record budget.
        self._watching = True
        self._watch_start = self.clock()
        self._snapshot = self.snapshot()

    @property
    def frames(self):
        return self._frames

    def clock(self):
        batch = getattr(self, '_batch', None)
        if batch is not None:
            if batch['clock'] is None:
                batch['clock'] = self.board.instructions
            return batch['clock']
        return self.board.instructions

    def run(self, limit, *, persistent=False, until=None):
        """Run up to `limit` instructions; stop on mode changes and (when asked) persistent stores."""
        board = self.board
        native = board.native
        request = getattr(native, 'request_scanouts', None)
        now = sum(native.instructions)
        target = now + limit
        while now < target and self.failure is None:
            if self._persistent and not self._watching and self.read_mode() not in (0, 1, 2):
                self.watch_begin()
            watches = [(self.ui_mode, self.ui_mode + 1)]
            # Before the start-mode decision stock code loads the persistent ranges, so they are
            # watched only while mod code is active (no mod write may happen there either).
            early = (self._persistent and not self._watching
                     and any(self.activity[core] for core in range(2)))
            if (persistent and self._watching) or early:
                watches += list(self.ranges.values())
            if request is not None:
                request()
            stopped = board.run(min(STEP, target - now), store_watches=watches)
            if self.device_order is not None and self.device_order.active:
                self.device_order.flush(native, self.device_order_context, rearm=True)
            self.drain()
            now = sum(native.instructions)
            failure = self._board_failure(native)
            if failure is not None:
                self.failure = dict(stop=f'board failure at {now} instructions',
                                    failure=failure)
                break
            self.poll_calls()
            mode = self.read_mode()
            if mode != self.timeline[-1][1]:
                self.timeline.append((now, mode))
                self.mode_walls.append(dict(instructions=now,
                                            mode=self.names.get(mode, mode), wall=self.wall()))
                self.stops.append(dict(kind='mode', mode=self.names.get(mode, mode),
                                       instructions=now, busy=self.frame_busy()))
            elif stopped and self._watching:
                self.on_persistent_stop()
            elif stopped and early:
                self.on_persistent_stop(early=True)
            if (self._memory_active and self._memory_window_start is not None
                    and now - self._memory_window_start >= MEMORY_WATCH_WINDOW):
                self.flush_memory_watch()
            if until is not None and until():
                return True
        return until is None or bool(until())

    @staticmethod
    def _board_failure(native):
        """`Board.failure` without its JSON parse on the common no-failure result."""
        raw = native.failure()
        if raw is None or raw.strip() == 'null':
            return None
        failure = json.loads(raw)
        return {'message': failure} if isinstance(failure, str) else failure

    def poll_calls(self):
        if not self._pointed:
            return
        native = self.board.native
        self._batch = dict(clock=None, mode=-1, threads={})
        try:
            while (event := native.instruction_event()) is not None:
                core, pc = event
                if not self.on_instruction(core, pc):
                    native.instruction_resume(core, pc)
        finally:
            self._batch = None

    def on_instruction(self, core, pc):
        """Dispatch one consumed native event; True means the handler resumed it."""
        if pc in self.trace_returns[core]:
            self.on_trace_return(core, pc)
        if pc in self.trace_sites:
            self.on_trace_entry(core, pc)
        if pc in self.handoff_points[core]:
            self.on_stock_handoff(core, pc)
        if pc in self.return_points[core]:
            self.on_return(core, pc)
        if pc in self.fallthrough:
            self.on_fallthrough(core, pc)
        if pc in self.callee_points[core]:
            self.on_callee(core, pc)
        if pc in self.caller_wrappers:
            self.on_wrapper(core, pc)
        if pc in self.hook_points:
            self.on_region_entry(core, pc)
        if pc in self.stock_tailcall_points:
            self.on_stock_tailcall(core, pc)
        if pc in self.writers:
            self.on_writer(core, pc)
        elif self.updater and pc == self.updater['progress']:
            self.calls.append(('progress', self.board.native.reg_read(core, R0), self.clock()))
        elif self.updater and pc == self.updater['error']:
            self.calls.append(('error', self.board.native.reg_read(core, R0), self.clock()))
        if pc in self.store_points:          # after the region entry, which opens the frame
            self.on_store(core, pc)
        if pc in self.call_points:
            self.on_mod_call(core, pc)
        return False

    def on_callee(self, core, pc):
        """First entry of a non-hook region function on this core: keep its return address and
        drop the point (later entries cost nothing)."""
        lr = self.board.native.reg_read(core, LR_JSON)
        mod_caller = self.is_return(lr)
        self.callers.append(dict(core=core, pc=pc, lr=lr, instructions=self.clock(),
                                 mod_caller=mod_caller))
        self.callee_points[core].discard(pc)
        if not mod_caller and pc not in self.hook_points:
            # Stock code calls into the region here (a stored function pointer): track every
            # later entry as a region entry too.
            self.hook_points.add(pc)
            self._apply_points()
            self.on_region_entry(core, pc)
        else:
            self._apply_points((core,))

    def on_region_entry(self, core, pc):
        """Stock code entered the region at `pc`: open an activity until the caller's lr."""
        lr = self.board.native.reg_read(core, LR_JSON)
        if self.subject.in_code(lr & ~1):
            return        # mod code calling one of its own entry functions: already active
        sp = self.board.native.reg_read(core, SP_JSON)
        self.note_stack(core, pc, sp)
        if (self._persistent and not self._watching
                and not any(self.activity[other] for other in range(2))):
            self._early_snapshot = self.snapshot()     # baseline for the early store watches
        self.activity[core].append(dict(entry=pc, lr=lr & ~1, sp=sp, instructions=self.clock(),
                                        args=[self.board.native.reg_read(core, REGS[index])
                                              for index in range(4)],
                                        thread=self.current_thread(core)))
        self.activity_count += 1
        if pc in self.handoff_words:
            site, original = self.handoff_words[pc]
            # `stock_handoff` returns None for every displaced shape but a B/BL or
            # LDMIA sp!,{...,pc}; the others never need its sixteen register reads.
            if handoff_word_may_apply(original):
                from tools.sd_boot.arm32_audit_handoffs import stock_handoff
                native = self.board.native
                handoff = stock_handoff(site, original,
                    [native.reg_read(core, REGS[n]) for n in range(15)],
                    native.reg_read(core, CPSR_JSON),
                    lambda address, size: bytes(self.board.read_memory(address, size, core)))
                if handoff is not None:
                    self.activity[core][-1]['handoff'] = handoff
                    if handoff.pc not in self.handoff_points[core]:
                        self.handoff_points[core].add(handoff.pc)
                        self._apply_points((core,))
        mode = self.read_mode()
        key = (pc, self.names.get(mode, mode), core)
        row = self.region_calls.get(key)
        if row is None:
            self.region_calls[key] = dict(pc=pc, mode=key[1], core=core, count=1, first=self.clock())
        else:
            row['count'] += 1
        lr2, method = (wrapper_caller(self.caller_wrappers, self.wrapper_frames[core], lr & ~1, sp)
                       if self.caller_wrappers else (None, None))
        count_caller(self.region_callers, pc=pc, mode=key[1], core=core, lr=lr & ~1, lr2=lr2,
                     method=method, r0=self.board.native.reg_read(core, R0), at=self.clock())
        if (lr & ~1) not in self.return_points[core]:
            self.return_points[core].add(lr & ~1)
            self._apply_points((core,))

    def _word(self, address):
        return struct.unpack('<I', bytes(self.board.read_memory(address, 4, 0)))[0]

    def entry_kind(self, pc):
        """`aligns`, `no-call` or `calls` for the region code at `pc` (cached)."""
        kinds = self.__dict__.setdefault('_entry_kinds', {})
        kind = kinds.get(pc)
        if kind is None:
            try:
                entry = pc | int(pc in self.subject.thumb_code or pc in self.subject.thumb_entries)
                kind = entry_kind(self._word, entry, self.subject.in_code)
            except Exception:  # noqa: BLE001 - unreadable code counts as a call
                kind = 'calls'
            kinds[pc] = kind
        return kind

    def thread_stack(self, core):
        """(start, end) of the stack of the ThreadX thread the core runs, or None."""
        tcb = self.current_thread(core)
        if not tcb:
            return None
        stacks = self.__dict__.setdefault('_thread_stacks', {})
        if tcb not in stacks:
            bounds = None
            try:
                start, end = struct.unpack('<2I', bytes(self.board.read_memory(tcb + 12, 8, 0)))
                if 0x10000 <= start < end and end - start <= 0x100000:
                    bounds = (start, end)
            except Exception:  # noqa: BLE001 - unknown: the entry is not called an interrupt
                pass
            stacks[tcb] = bounds
        return stacks[tcb]

    def note_stack(self, core, pc, sp):
        """Record sp alignment and stack context of one stock -> region entry."""
        bounds = self.thread_stack(core)
        interrupt = None if bounds is None else not (bounds[0] <= sp <= bounds[1])
        timer = interrupt and self.on_timer_stack(sp)
        if timer:
            interrupt = False
        entries = self.__dict__.setdefault('stack_entries', {})
        row = entries.get(pc)
        if row is None:
            row = entries[pc] = dict(pc=pc, kind=self.entry_kind(pc), count=0,
                                                misaligned=0, interrupt=0, unknown=0)
        row['count'] += 1
        witness = dict(core=core, sp=sp, instructions=self.clock())
        if sp & 7:
            row['misaligned'] += 1
            row.setdefault('first_misaligned', witness)
        if interrupt:
            row['interrupt'] += 1
            row.setdefault('first_interrupt', witness)
        elif interrupt is None:
            row['unknown'] += 1
        if timer:
            row['timer'] = row.get('timer', 0) + 1

    def on_timer_stack(self, sp):
        """sp lies on the software-timer dispatcher's callback stack (the page below its top)."""
        literal = self.__dict__.get('timer_stack_literal')
        if literal is None:
            return False
        try:
            top = self._word(literal)
        except Exception:  # noqa: BLE001 - unreadable: not the timer stack
            return False
        return top - 0x1000 <= sp < top

    def on_wrapper(self, core, pc):
        """A caller wrapper was entered: keep its caller for the region entry it leads to."""
        frames = self.wrapper_frames[core]
        frames.append(dict(wrapper=pc, lr=self.board.native.reg_read(core, LR_JSON) & ~1,
                           sp=self.board.native.reg_read(core, SP_JSON)))
        del frames[:-WRAPPER_FRAMES]

    def _close(self, core, keep):
        self.activity[core] = [row for row in self.activity[core] if keep(row)]
        # Return points stay set after their activity closes: a stop without an open activity is a
        # no-op in on_return, and resending the whole point list on every close cost more than the
        # stops on hot hooks.

    def on_stock_handoff(self, core, pc):
        """A native instruction's exact output state, not an arbitrary close point.

        Changed arguments, flags, native frame values or stack depth keep the
        activity open; normal persistent-write attribution still applies.
        """
        native = self.board.native
        thread = self.current_thread(core)
        candidates = [row for row in self.activity[core]
                      if row.get('handoff') is not None and row['handoff'].pc == pc
                      and row.get('thread') == thread]
        if not candidates:
            return
        registers = [native.reg_read(core, REGS[n]) for n in range(15)]
        cpsr = native.reg_read(core, CPSR_JSON)
        for row in candidates:
            if row['handoff'].matches(pc, registers, cpsr):
                self.stock_handoffs.append(dict(core=core, entry=hex(row['entry']),
                    pc=hex(pc), sp=hex(registers[13]), instructions=self.clock(),
                    verified=True))
                self._close(core, lambda opened: opened is not row)

    def on_return(self, core, pc):
        """The caller's return address was reached: the activity ends when sp is back."""
        sp = self.board.native.reg_read(core, SP_JSON)
        self._close(core, lambda row: not (row.get('handoff') is None
                    and row['lr'] == pc and row['sp'] == sp))

    def on_fallthrough(self, core, pc):
        """A hook trampoline continued into the stock original. With the caller's lr restored the
        hook declined and the mod part is over; with lr in mod code the handler called the stock
        function itself (`FM_ENTRY_ARGS_STOCK`) and stays active."""
        site, target, frame = self.fallthrough[pc]
        native = self.board.native
        lr = native.reg_read(core, LR_JSON) & ~1
        self.mark_decline(core, site, lr)
        open_rows = [row for row in self.activity[core] if row['entry'] == target and row['lr'] == lr and row.get('handoff') is None]
        if open_rows:
            last = open_rows[-1]
            if frame is not None:
                stack_bytes, fp_offset = frame
                sp = native.reg_read(core, SP_JSON)
                args = [native.reg_read(core, REGS[n]) for n in range(4)]
                if (sp != last['sp'] - stack_bytes or
                        native.reg_read(core, REGS[11]) != (sp + fp_offset) & 0xffffffff or
                        args != last['args'] or self.current_thread(core) != last['thread']):
                    return
            self._close(core, lambda row: row is not last)

    def on_stock_tailcall(self, core, pc):
        """Close the exact hook activity after its wrapper verifies a stock tail handoff."""
        target = self.stock_tailcall_points[pc]
        long_branch = 'continuation_symbol' in target
        native = self.board.native
        sp = native.reg_read(core, SP_JSON)
        lr = native.reg_read(core, LR_JSON)
        if not long_branch:
            lr &= ~1
        stock_target = native.reg_read(core, REGS[12])
        args = [native.reg_read(core, REGS[index]) for index in range(4)]
        thread = self.current_thread(core)
        rows = [(entry_core, row) for entry_core, activities in self.activity.items()
                for row in activities
                if row['entry'] == target['hook_entry'] and row['sp'] == sp
                and (long_branch or row['lr'] == target['continuation'])
                and row.get('thread') == thread
                and (entry_core == core or thread)]
        errors = []
        if stock_target != target['target']:
            errors.append(f"r12 is {stock_target:#x}, expected {target['target']:#x}")
        if lr != target['continuation']:
            errors.append(f"lr is {lr:#x}, expected {target['continuation']:#x}")
        if len(rows) != 1:
            errors.append(f"found {len(rows)} matching hook activities at sp {sp:#x}")
        elif args != rows[0][1]['args']:
            errors.append('r0-r3 differ from the original hook arguments')
        event = dict(symbol=target['symbol'], address=hex(pc), mode=self.mode_name(),
                     hook_site=hex(target['hook_site']), stock_target=hex(stock_target),
                     continuation=hex(lr), sp=hex(sp), verified=not errors,
                     core=core, thread=thread, instructions=self.clock())
        if errors:
            event['errors'] = errors
            self.stock_tailcall_errors.append(event)
        else:
            entry_core, row = rows[0]
            event['entry_core'] = entry_core
            self._close(entry_core, lambda active: active is not row)
            self.stock_tailcall_runs.append(event)

    # -- traced stock calls (updater and JIG relaxation, condition 1)

    def mode_name(self):
        mode = self.read_mode()
        return self.names.get(mode, mode)

    def stack_words(self, sp):
        try:
            return bytes(self.board.read_memory(sp, 4 * TRACE_STACK, 0)).hex()
        except Exception:  # noqa: BLE001 - an unreadable stack compares unequal below
            return None

    def _trace_points(self, core):
        # Sticky like the activity return points: only a new caller lr pushes the point list, and
        # a stop without an open traced call is a no-op in on_trace_return.
        wanted = {row['lr'] for row in self.trace_open[core]}
        if not wanted <= self.trace_returns[core]:
            self.trace_returns[core] |= wanted
            self._apply_points((core,))

    def on_trace_entry(self, core, pc):
        """A traced stock function was called: keep its arguments until the caller resumes."""
        native = self.board.native
        sp = native.reg_read(core, SP_JSON)
        opened = self.trace_open[core]
        opened.append(dict(site=pc, mode=self.mode_name(), lr=native.reg_read(core, LR_JSON) & ~1,
                           sp=sp, args=[native.reg_read(core, REGS[n]) for n in range(4)],
                           stack=self.stack_words(sp),
                           hooked=any(self.fallthrough.get(pc + width, (None,))[0] == pc
                                      for width in (4, 8)),
                           declined=None, changed=False, callthrough=False))
        if len(opened) > TRACE_OPEN:
            del opened[0]
            self.trace_lost += 1
        self._trace_points(core)

    def mark_decline(self, core, site, lr):
        """At the hook's fall-through: the open call of `site` declined when lr is the caller's."""
        native = self.board.native
        for row in reversed(self.trace_open[core]):
            if row['site'] != site or row['declined'] is not None or row['callthrough']:
                continue
            if row['lr'] == lr:
                row['declined'] = True
                row['changed'] = ([native.reg_read(core, REGS[n]) for n in range(4)] != row['args']
                                  or self.stack_words(row['sp']) != row['stack'])
            else:
                row['callthrough'] = True
            return

    def on_trace_return(self, core, pc):
        """The caller of a traced call resumed (same lr and sp): count the call with its r0."""
        native = self.board.native
        sp = native.reg_read(core, SP_JSON)
        opened = self.trace_open[core]
        for index in range(len(opened) - 1, -1, -1):
            if opened[index]['lr'] == pc and opened[index]['sp'] == sp:
                row = opened.pop(index)
                break
        else:
            return
        count_trace(self.traced, row, native.reg_read(core, R0), self.clock())
        self._trace_points(core)

    # -- stores and calls by mod code (condition 2)

    def on_store(self, core, pc):
        """A store instruction of the region: in a relaxed mode, anything outside the live stack of
        the open hook frames on this core, [sp - STACK_BELOW, outermost entry sp), is a mod write."""
        mode = self.mode_name()
        if mode not in RELAXED_MODES:
            return
        native = self.board.native
        insn = self.store_points[pc]
        if not condition_passes(insn, lambda: native.reg_read(core, CPSR_JSON),
                                thumb=pc in self.subject.thumb_code):
            return
        span = store_span(insn, lambda number: native.reg_read(core, REGS[number]))
        top = max((row['sp'] for row in self.active(core)), default=None)
        floor = native.reg_read(core, SP_JSON) - STACK_BELOW
        if span is not None and top is not None and floor <= span[0] and span[1] <= top:
            self.scratch_writes[mode] = self.scratch_writes.get(mode, 0) + 1
            return
        row = self.mod_writes.get((pc, mode))
        if row is None:
            row = self.mod_writes[(pc, mode)] = dict(
                pc=pc, mode=mode, core=core, count=0, first=self.clock(),
                address=None if span is None else span[0],
                size=None if span is None else span[1] - span[0],
                frame=top is not None, instruction=f'{insn.mnemonic} {insn.op_str}')
        row['count'] += 1

    def on_mod_call(self, core, pc):
        """A BL/BLX of the region: in a relaxed mode, a call out of the region runs stock code
        for the mod, whose stores these points do not see."""
        mode = self.mode_name()
        if mode not in RELAXED_MODES:
            return
        native = self.board.native
        insn = self.call_points[pc]
        if not condition_passes(insn, lambda: native.reg_read(core, CPSR_JSON),
                                thumb=pc in self.subject.thumb_code):
            return
        target = call_target(insn, lambda number: native.reg_read(core, REGS[number]))
        if target is not None and (self.subject.in_code(target) or self.subject.in_region(target)):
            return
        row = self.mod_calls.get((pc, target, mode))
        if row is None:
            row = self.mod_calls[(pc, target, mode)] = dict(pc=pc, target=target, mode=mode,
                                                            count=0, first=self.clock())
        row['count'] += 1

    def current_thread(self, core):
        """The ThreadX TCB the core runs (None without the target's cell or when unreadable)."""
        if self.thread_cell is None:
            return None
        batch = getattr(self, '_batch', None)
        if batch is not None and core in batch['threads']:
            return batch['threads'][core]
        try:
            value = struct.unpack('<I', bytes(self.board.read_memory(self.thread_cell + 4 * core, 4, 0)))[0]
        except Exception:  # noqa: BLE001 - unknown thread: the stack test alone decides
            value = None
        if batch is not None:
            batch['threads'][core] = value
        return value

    def active(self, core):
        """Open activities whose stack the core is running on: sp at or below the entry sp, on
        the thread that entered the region. Another thread whose stack lies just below (the
        entering thread preempted inside the hook) is not running mod code."""
        sp = self.board.native.reg_read(core, SP_JSON)
        rows = [row for row in self.activity[core] if 0 <= row['sp'] - sp < ACTIVE_SPAN]
        if not rows:
            return rows
        thread = self.current_thread(core)
        return [row for row in rows
                if thread is None or row.get('thread') is None or row['thread'] == thread]

    def is_return(self, address):
        """Whether `address` is a return address into mod code: in the region's code, after a
        BL/BLX. Mod data pointers (.data/.bss) and other region words are not callers."""
        pc = address & ~1
        image = self.subject.ram_image
        if pc < 4 or pc > len(image) or not self.subject.in_code(pc):
            return False
        if self.subject.instruction_spans is not None:
            return address in self.subject.call_returns()
        if address & 1:
            first, second = struct.unpack_from('<HH', image, pc - 4)
            return (second & 0xff87 == 0x4780
                    or (first & 0xf800 == 0xf000 and second & 0xd000 in (0xc000, 0xd000)))
        return pc % 4 == 0 and is_call(struct.unpack_from('<I', image, pc - 4)[0])

    def on_writer(self, core, pc):
        """A stock persistent writer was entered: attribute it to mod code through the caller's
        return address or an open mod activity on the calling core's stack."""
        lr = self.board.native.reg_read(core, LR_JSON)
        found = ([dict(core=core, at='lr', address=lr)] if self.subject.in_code(lr & ~1)
                 else self.frame_busy(cores=(core,)))
        if found:
            writer = self.writers[pc]
            at = self.clock()
            self.writer_hits.append(dict(writer=writer['name'], address=hex(pc), ranges=writer['ranges'],
                                         core=core, lr=hex(lr), instructions=at,
                                         mode=self.names.get(self.read_mode()),
                                         busy=[dict(item, address=hex(item['address'])) for item in found],
                                         stack_hint=self.stack_hint(cores=(core,)),
                                         args=[hex(self.board.native.reg_read(core, REGS[number]))
                                               for number in range(4)],
                                         threads=self.threads(),
                                         after_input=self.after_input(at)))

    def on_persistent_stop(self, early=False):
        """A watched byte changed between two steps: name the range and the live mod code."""
        current = self.snapshot()
        base = self._early_snapshot if early else self._snapshot
        changed = [name for name, data in current.items()
                   if base is not None and data != base[name]]
        if early:
            self._early_snapshot = current
        else:
            self._snapshot = current
        if not changed:      # the stop was another watched word (the mode byte), not a range
            return
        at = self.clock()
        changes, totals = change_runs(self.ranges, base, current, changed)
        event = self.board.native.continuation_stop()
        core = event.get('core') if event and event.get('kind') == 'store' else None
        if type(core) is not int or not 0 <= core < 2:
            core = None
        activity = self.frame_busy()
        self.stops.append(dict(kind='persistent', store_core=core, ranges=changed, early=early,
                               mode=self.names.get(self.read_mode()),
                               instructions=at, pc=self.pcs(),
                               lr=[hex(lr) for lr in self.link_registers()],
                               busy=[item for item in activity if item['core'] == core],
                               activity_context=activity, stack_hint=self.stack_hint(),
                               threads=self.threads(), after_input=self.after_input(at),
                               changes=changes, changed_bytes=totals))

    def resolve_input_reads(self):
        """Resolve emulator-only read declarations against the end-of-run input bytes."""
        rows = []
        for row in self.input_reads:
            try:
                base = struct.unpack('<I', bytes(self.board.read_memory(row['base_pointer'], 4, 0)))[0]
                held = bytes(self.board.read_memory(base + row['condition']['offset'], 1, 0))[0]
            except Exception as error:  # noqa: BLE001 - an unreadable condition cannot excuse a read
                rows.append(dict(row, error=f'{type(error).__name__}: {error}'))
                continue
            rows.append(dict(row, base=base, start=base + row['offsets'][0],
                             end=base + row['offsets'][1], held=held,
                             active=held == row['condition']['value']))
        return rows

    def snapshot(self):
        return {name: bytes(self.board.read_memory(low, high - low, 0))
                for name, (low, high) in self.ranges.items()}

    def pcs(self):
        return [self.board.native.reg_read(core, PC_JSON) for core in range(2)]

    def frame_busy(self, cores=(0, 1)):
        """Live mod code on the cores: a PC in the mod's code, or an open mod activity (a region
        entry from stock code that has not returned) on the stack the core runs on."""
        if self.subject.region is None:
            return []
        found = []
        for core in cores:
            pc = self.board.native.reg_read(core, PC_JSON)
            if self.subject.in_code(pc & ~1):
                found.append(dict(core=core, at='pc', address=pc))
            for row in self.active(core):
                found.append(dict(core=core, at='activity', address=row['entry'], lr=row['lr'],
                                  since=row['instructions']))
        return found

    def stack_hint(self, cores=(0, 1)):
        """Heuristic evidence only: call-return words into mod code on the near stack. Stale
        words in live stock frames match too, so no check decides on them."""
        spans = getattr(self, '_code_spans', None)
        if spans is None:
            spans = self._code_spans = Spans(self.subject.code)
        if self.subject.region is None or not spans:
            return []
        image = self.subject.ram_image
        hints = []
        for core in cores:
            sp = self.board.native.reg_read(core, SP_JSON)
            try:
                stack = bytes(self.board.read_memory(sp, STACK_SCAN, 0))
            except Exception:  # noqa: BLE001 - an unmapped stack is not a finding
                continue
            count = 0
            offset = 0
            for word in struct.unpack_from(f'<{len(stack) // 4}I', stack):
                address = word & ~1
                if address in spans and self.is_return(word):
                    hints.append(dict(core=core, address=hex(word), sp=hex(sp + offset)))
                    count += 1
                    if count >= STACK_HITS:
                        break
                offset += 4
        return hints

    def _menu_graph(self):
        """The lazily built menu reader for this card: the checked facts plus the card's own
        declared word patches and owned data extents. A construction failure is kept for every
        phase."""
        if self._menu_error is not None:
            raise self._menu_error
        if self._menu is None:
            try:
                from emulator.viewer.xpp.menus import XPPMenuGraph
                self._menu = XPPMenuGraph(self.board, self.facts, words=self.subject.words,
                                          data=self.subject.data)
            except Exception as error:  # noqa: BLE001 - a refused contract is the screen's finding
                self._menu_error = error
                raise
        return self._menu

    def screen(self):
        """The observed screen as JSON-safe data: menu state, or the reader's error.

        `dict(menu=None)` when the stock menu is closed, `dict(menu=dict(table=hex(address),
        cursor=index, label=...))` when it is open, with the Focal cursor when available.
        A screen that cannot be read produces `dict(error=str(exc))` for the phase to judge."""
        try:
            state = self._menu_graph().current()
            if state is None:
                return dict(menu=None)
            screen = dict(menu=dict(table=hex(state['table']['address']), cursor=state['cursor'],
                                    label=state['selected_label']))
            address = self.subject.symbols.get('FM_XppFocal_menuState')
            if address is not None:
                # FM_XppFocalMenuState starts with tab, row, top, rail and rows.
                # Focal moves its own cursor while stock's menu is open underneath.
                tab, row, _, rail, rows = struct.unpack('<5I', self.board.read_memory(address, 20, 0))
                screen['focal'] = dict(tab=tab, row=row, rail=rail, rows=rows)
            return screen
        except Exception as error:  # noqa: BLE001 - an unreadable screen is the phase's finding
            return dict(error=str(error))

    def phase(self, name):
        """Record the persistent ranges and the observed screen at a scenario boundary (the mod
        effect may be reloaded). Returns the screen, which the scenario judges against its input."""
        screen = self.screen()
        self.phases.append(dict(name=name, instructions=self.clock(), wall=self.wall(),
                                screen=screen,
                                data={key: value.hex() for key, value in self.snapshot().items()}))
        return screen

    def wall(self):
        """Wall-clock seconds since the session started (board creation included). Timing only:
        no check compares it, since it varies between runs of the same card."""
        return round(time.monotonic() - self._wall_start, 1)

    def press(self, inputs, control, hold=PRESS):
        inputs.press(control)
        self.run(hold, persistent=True)
        inputs.release()
        self.run(SETTLE, persistent=True)

    def mode(self, name):
        return self.modes[name]

    def run_until_mode(self, mode, budget, *, persistent=True):
        return self.run(budget, persistent=persistent, until=lambda: self.read_mode() == mode)

    def device_order_context(self, core):
        try:
            tick = self._word(self.kernel_tick) if self.kernel_tick is not None else None
        except RuntimeError:
            tick = None
        tcb = self.current_thread(core)
        name = thread_name(lambda address, size: self.board.read_memory(address, size, 0), tcb) if tcb else None
        return dict(threadx_tick_at_stop=tick, thread_at_stop=name, tcb_at_stop=hex(tcb) if tcb else None)

    def finish_device_order(self, complete):
        if self.device_order is not None:
            self.device_order.flush(self.board.native, self.device_order_context, rearm=False)
            self.device_order.complete = complete and self.failure is None

    # -- end of run

    def finish(self):
        board = self.board
        result = dict(subject=self.subject.name, instructions=board.instructions,
                      device_order=self.device_order.evidence() if self.device_order is not None else None,
                      scenario_error=self.scenario_error,
                      timeline=[dict(instructions=at, mode=mode, name=self.names.get(mode, mode))
                                for at, mode in self.timeline],
                      failure=self.failure, calls=self.calls, writer_hits=self.writer_hits,
                      callers=self.callers, region_entries_from_stock=self.activity_count,
                      stock_handoffs=self.stock_handoffs,
                      stock_tailcalls=self.stock_tailcall_runs,
                      stock_tailcall_errors=self.stock_tailcall_errors,
                      region_calls=list(self.region_calls.values()),
                      region_callers=list(self.region_callers.values()),
                      stack_entries=list(self.__dict__.get('stack_entries', {}).values()),
                      caller_wrappers={name: hex(address) for address, name
                                       in self.caller_wrappers.items()},
                      trace_sites={name: hex(address) for address, name in self.trace_sites.items()},
                      traced=list(self.traced.values()) if self.trace_sites else None,
                      trace_lost=self.trace_lost,
                      trace_open=[dict(row, stack=None) for core in range(2)
                                  for row in self.trace_open[core]][:WRITE_ROWS],
                      trace_pending=trace_pending(self.trace_open),
                      mod_writes=(list(self.mod_writes.values()) if self._mod_writes else None),
                      mod_calls=(list(self.mod_calls.values()) if self._mod_writes else None),
                      scratch_writes=dict(self.scratch_writes),
                      store_points=len(self.store_points), call_points=len(self.call_points),
                      instruction_error=self.instruction_error,
                      inputs=list(self.input_log), inputs_dropped=self.inputs_dropped,
                      stops=[stop for stop in self.stops if stop['kind'] == 'persistent'])
        try:
            result['entries'] = json.loads(board.native.pc_entries()) if self.subject.entries else []
        except Exception as error:  # noqa: BLE001 - missing witness support is reported
            result['entries'], result['entries_error'] = [], f'{type(error).__name__}: {error}'
        if self._memory_active:
            self.flush_memory_watch(rearm=False)
        if self._read_start is not None:
            result['watch'] = dict(
                start=self._read_start, ranges=self._watch_ranges,
                limit=RECORD_LIMIT, window_instructions=MEMORY_WATCH_WINDOW,
                raw_records=self._memory_raw_records,
                compacted=True, reads=self._memory_reads,
                on_mod_stack=self._memory_on_mod_stack,
                compact_records=len(self._memory_read_records),
                violation=self._memory_watch_violation,
                records=list(self._memory_read_records.values()))
        else:
            result['watch'] = None
        result['input_reads'] = self.resolve_input_reads()
        result['store_watch_start'] = self._watch_start if self._watching else None
        result['phases'] = self.phases
        result['wall'] = dict(seconds=self.wall(), modes=self.mode_walls)
        result['persistent'] = {name: sha256(data) for name, data in self.snapshot().items()}
        result['persistent_raw'] = {name: data.hex() for name, data in self.snapshot().items()}
        try:
            result['flash'] = flash_overlay(json.loads(board.native.device_states('xpp-flash')))
        except Exception as error:  # noqa: BLE001 - a card start may not expose the flash state
            result['flash'], result['flash_error'] = None, f'{type(error).__name__}: {error}'
        if self._flash_operations:
            try:
                records = board.state()['board']['records']
                result['flash_operations'] = flash_completion_records(records)
            except (KeyError, TypeError, ValueError) as error:
                result['flash_operations'] = None
                result['flash_operations_error'] = str(error)
        expected = self.subject.code_bytes()
        if not self.subject.code:
            result['region'] = None
        else:
            try:
                current = b''.join(bytes(board.read_memory(low, high - low, 0))
                                   for low, high in self.subject.code)
            except Exception:  # noqa: BLE001
                current = None
            result['region'] = dict(ranges=self.subject.code,
                                    expected=sha256(expected) if expected else None,
                                    actual=sha256(current) if current else None)
        result['modes'], result['names'] = dict(self.modes), dict(self.names)
        board.close()
        return result


# ----------------------------------------------------------------- scenarios

# What each judged phase must show: the stock menu screen the scenario's input just asked for.
SCREEN_EXPECTATIONS = {
    'menu-open': 'the stock menu open after MENU',
    'menu-down': 'the stock menu open after DOWN on the same table with the cursor moved',
    'after-menu': 'the menu closed after BACK',
}
# The same phases on a card whose mod declares `audit.rec_menu: "mod-page"`: its own page answers
# MENU in REC, so the stock menu must stay closed through MENU, DOWN and BACK.
MOD_PAGE_EXPECTATIONS = {
    'menu-open': 'the stock menu closed after MENU (a mod page owns MENU in REC)',
    'menu-down': 'the stock menu closed after DOWN (a mod page owns MENU in REC)',
    'after-menu': 'the menu closed after BACK',
}


# The scenario phases in which the stock card's REC menu is open after MENU.
MENU_STATUS_PHASES = ('menu-open', 'menu-down')


def rec_menu_owner(session):
    """`mod-page` when a mod on the session's card declares that its page answers MENU in REC."""
    subject = getattr(session, 'subject', None)
    mods = (getattr(subject, 'audit', None) or {}).get('mods', [])
    return 'mod-page' if any(mod.get('rec_menu') == 'mod-page' for mod in mods) else 'stock'


def observed_screen(screen):
    """One-line rendering of `Session.screen()` for logs."""
    if 'error' in screen:
        return f'unreadable screen: {screen["error"]}'
    menu = screen.get('menu')
    if menu is None:
        return 'menu closed'
    text = f'menu {menu["table"]} cursor {menu["cursor"]}'
    if 'focal' in screen:
        focal = screen['focal']
        text += f', Focal tab {focal["tab"]} row {focal["row"]} (rail {focal["rail"]})'
    return text


def screen_expectation(name, screen, previous, owner='stock'):
    """Why the screen taken at scenario phase `name` contradicts the script, or None.

    Only the menu phases have an expectation; `previous` is the screen of the phase before (the
    open menu, for `menu-down`). The stock reader's own error counts as a failed expectation: the
    phase then cannot show what the script claims. Phases without an expectation (the still,
    playback, set-up, JIG and updater screens) are observed but never judged. With `owner`
    `mod-page` every menu phase expects the stock menu closed."""
    if name not in SCREEN_EXPECTATIONS:
        return None
    expected = (MOD_PAGE_EXPECTATIONS if owner == 'mod-page' else SCREEN_EXPECTATIONS)[name]
    if 'error' in screen:
        return f'expected {expected}, saw an {observed_screen(screen)}'
    menu = screen.get('menu')
    if owner == 'mod-page':
        return None if menu is None else f'expected {expected}, saw {observed_screen(screen)}'
    if name == 'menu-open':
        if menu is None:
            return f'expected {expected}, saw {observed_screen(screen)}'
        if 'focal' in screen:
            focal = screen['focal']
            if focal['rail'] or focal['row'] >= focal['rows']:
                return f'expected a focused Focal row after MENU, saw {observed_screen(screen)}'
        return None
    if name == 'menu-down':
        if menu is None:
            return f'expected {expected}, saw {observed_screen(screen)}'
        before = (previous or {}).get('menu')
        if before is None:
            return (f'expected {expected}, saw {observed_screen(screen)} with '
                    f'{observed_screen(previous or {})} at the previous phase')
        if before['table'] != menu['table']:
            return (f'expected {expected}, saw cursor {menu["cursor"]} in {menu["table"]} '
                    f'instead of {before["table"]}')
        if 'focal' in screen:
            old = (previous or {}).get('focal')
            new = screen['focal']
            if (old is None or new['rail'] or new['tab'] != old['tab']
                    or new['row'] >= new['rows'] or new['row'] == old['row']):
                return (f'expected DOWN to move the row on the same Focal tab, saw '
                        f'{observed_screen(screen)} after {observed_screen(previous or {})}')
        elif before['cursor'] == menu['cursor']:
            return (f'expected {expected}, saw the cursor stay at {menu["cursor"]} '
                    f'in {menu["table"]}')
        return None
    if menu is not None:  # after-menu
        return f'expected {expected}, saw {observed_screen(screen)}'
    return None


def screen_phase(session, name, previous, logs):
    """Record a judged phase and fail the scenario when its screen contradicts the name.

    The first failure wins `scenario_error`; every failure is logged with the phase, the
    expectation and the observed screen. The scenario keeps its fixed input script, so the mod and
    stock cards stay comparable phase by phase. Returns the observed screen."""
    screen = session.phase(name)
    reason = screen_expectation(name, screen, previous, rec_menu_owner(session))
    if reason is not None:
        line = f'screen {name}: {reason}'
        logs.append(line)
        if session.scenario_error is None:
            session.scenario_error = line
    return screen


def wait_for_focal_rec_menu(session):
    """Wait for the requested Focal menu frame after MENU, when present."""
    subject = getattr(session, 'subject', None)
    symbols = getattr(subject, 'symbols', {})
    runtime = symbols.get('FM_FocalHostStatus')
    if 'FM_XppFocal_menuState' not in symbols or runtime is None:
        return True

    # Focal sets the logical tab and row while the renderer is still opening.
    # A DOWN at that point has no laid-out focus target. Wait for the frame
    # requested by MENU before testing navigation on the visible menu.
    frame = runtime + 4  # FM_FocalHostStatus: laid_out, requested, presented, last_input.
    requested, _ = struct.unpack('<II', session.board.read_memory(frame, 8, 0))
    overlay = symbols.get('FM_FocalHostArbitration')

    def presented():
        _, shown = struct.unpack('<II', session.board.read_memory(frame, 8, 0))
        if not shown or shown < requested:
            return False
        # A visible welcome overlay can also publish frames on this host.
        return overlay is None or any(session.board.read_memory(overlay + 16, 4, 0))

    return presented() or session.run(DRAW_BUDGET, persistent=True, until=presented)


def rec_menu_prefix(session):
    """REC reached, the REC screen drawn, and MENU / DOWN / BACK with their judged menu phases.

    The shared start of `scenario()` and `quick_scenario()`: the same calls in the same order, so
    both scripts log the same lines up to the `after-menu` phase. The fixed input script keeps
    running after an expectation fails. Returns (logs, inputs); `inputs` is None when REC or its
    screen never came, where the caller returns the logs."""
    logs = []
    if not session.run_until_mode(session.mode('rec'), REC_BUDGET, persistent=False):
        session.finish_device_order(False)
        session.scenario_error = f'REC not reached (mode {session.names.get(session.read_mode())})'
        logs.append(session.scenario_error)
        return logs, None
    logs.append(f'rec at {session.clock()} instructions mode={session.names.get(session.read_mode())} '
                f'frames={session.frames}')
    ready = session.run(DRAW_BUDGET, persistent=True, until=session.rec_ready)
    session.finish_device_order(ready)
    if not ready:
        session.scenario_error = f'REC screen not ready within {DRAW_BUDGET} instructions'
        logs.append(session.scenario_error)
        return logs, None
    logs.append(f'rec drawn at {session.clock()} instructions frames={session.frames}')
    inputs = session.inputs()
    session.press(inputs, MENU)
    if rec_menu_owner(session) == 'stock' and not wait_for_focal_rec_menu(session):
        session.scenario_error = f'screen menu-open: Focal menu frame not presented within {DRAW_BUDGET} instructions'
        logs.append(session.scenario_error)
    opened = screen_phase(session, 'menu-open', None, logs)
    session.press(inputs, DOWN)
    screen_phase(session, 'menu-down', opened, logs)
    session.press(inputs, BACK)
    session.run(60_000_000, persistent=True)
    logs.append(f'menu open/back mode={session.names.get(session.read_mode())} frames={session.frames}')
    screen_phase(session, 'after-menu', None, logs)
    return logs, inputs


def scenario(session):
    """The first-version script: REC, MENU open/down/back, one still, playback, back to REC.

    The menu does not change the X-T20 mode byte on this card start (it stays REC); its screens
    are read from stock menu state at each menu phase and judged against the input just sent: MENU
    opens the menu, DOWN keeps the same table with the cursor moved, BACK closes it. A screen that
    contradicts its phase sets `scenario_error`, and the fixed input script still runs to the end
    so the mod and stock cards stay comparable."""
    logs, inputs = rec_menu_prefix(session)
    if inputs is None:
        return logs
    s1, s2, play = (session.keys[name] for name in ('S1', 'S2', 'PLAY'))
    # A body whose reset-time shutter lines read low (the X-H1) sees the shutter held from power-on,
    # so both are released before the half press.
    session.gpio(s1, True)
    session.gpio(s2, True)
    session.run(SETTLE, persistent=True)
    session.gpio(s1, False)
    session.run(20_000_000, persistent=True)
    session.gpio(s2, False)
    session.run(SHOT_STEPS * STEP, persistent=True)
    session.gpio(s2, True)
    session.gpio(s1, True)
    session.run(120_000_000, persistent=True)
    logs.append(f'after still mode={session.names.get(session.read_mode())} frames={session.frames}')
    session.phase('after-still')
    session.gpio(play, False)
    session.run(40_000_000, persistent=True)
    session.gpio(play, True)
    session.run_until_mode(session.mode('play'), PLAY_BUDGET)
    session.run(PLAY_SETTLE, persistent=True)
    logs.append(f'play mode={session.names.get(session.read_mode())} frames={session.frames}')
    session.phase('play')
    # A shutter half press returns from playback to REC.
    session.gpio(s1, False)
    session.run(40_000_000, persistent=True)
    session.gpio(s1, True)
    session.run_until_mode(session.mode('rec'), PLAY_BUDGET)
    logs.append(f'back to rec mode={session.names.get(session.read_mode())} frames={session.frames}')
    return logs


def quick_scenario(session):
    """The quick pre-check: `scenario`'s REC and menu prefix, then stop.

    REC reached, the REC screen drawn, MENU / DOWN / BACK and the judged `menu-open`, `menu-down`
    and `after-menu` phases: no still and no playback. The returned logs are the prefix of
    `scenario`'s for the same run. The card start is still a whole boot, and the report's `quick`
    tier never qualifies a camera card."""
    logs, _inputs = rec_menu_prefix(session)
    return logs


def updater_scenario(session):
    """The card's F+D start with DISP/BACK held and the update on the card, through the dialogs."""
    logs = []
    updater = session.updater
    channel = updater['disp_back']['channel']
    session.add_points([updater['progress'], updater['error']])
    session.run(200_000_000, persistent=True)
    logs.append(f'after page mode={session.names.get(session.read_mode())}')
    session.adc(channel, session.adc_samples[channel])
    session.run(60_000_000, persistent=True)
    inputs = session.inputs()
    for index, control in enumerate(DIALOG):
        inputs.press(control)
        session.run(PRESS)
        inputs.release()
        session.run(SETTLE)
        logs.append(f'dialog {index + 1} mode={session.names.get(session.read_mode())}')
    started = time.time()
    target = session.clock() + UPDATER_BUDGET
    while (session.failure is None and time.time() - started < UPDATER_WALL
           and session.clock() < target
           and updater['final'] not in [value for kind, value, _ in session.calls if kind == 'progress']):
        session.run(100_000_000, persistent=True)
    logs.append(f'updater end mode={session.names.get(session.read_mode())} '
                f'progress={runs([value for kind, value, _ in session.calls if kind == "progress"])}')
    return logs


def runs(values):
    """[value, count] for each run of equal consecutive values."""
    out = []
    for value in values:
        if out and out[-1][0] == value:
            out[-1][1] += 1
        else:
            out.append([value, 1])
    return out


def setup_scenario(session):
    """First-time set-up (SETUP_REC): the card start without a stored user profile.

    The start-mode decision (0xbfc0e8) takes SETUP_REC when LANGUAGE_SET, DATETIME_SET or
    PERFORMANCE_SET is unset; without the profile the START MENU (language) opens. OK stores the
    preselected language and opens the date screen; UP and DOWN change the date field there. The
    run stays inside set-up: BACK ("later") leaves it for REC, whose lens link writes serial0
    +0x4c, which the graph board does not model yet. UP and DOWN are taps (`TAP`, shorter than
    the stock auto-repeat delay): one step each, so DATE FORMAT ends where it started on every
    card, whatever the alignment of the repeat ticks."""
    logs = []
    if not session.run_until_mode(session.mode('setup_rec'), REC_BUDGET, persistent=False):
        session.finish_device_order(False)
        session.scenario_error = f'SETUP_REC not reached (mode {session.names.get(session.read_mode())})'
        logs.append(session.scenario_error)
        return logs
    session.run(SETUP_SETTLE, persistent=True)
    session.finish_device_order(session.read_mode() == session.mode('setup_rec'))
    logs.append(f'setup at {session.clock()} instructions frames={session.frames}')
    session.phase('setup-language')
    inputs = session.inputs()
    session.press(inputs, OK)
    session.phase('setup-date')
    session.press(inputs, UP, hold=TAP)
    session.press(inputs, DOWN, hold=TAP)
    session.run(60_000_000, persistent=True)
    session.phase('setup-date-changed')
    mode = session.names.get(session.read_mode())
    logs.append(f'setup end mode={mode} frames={session.frames}')
    if session.read_mode() != session.mode('setup_rec'):
        session.scenario_error = f'set-up left SETUP_REC early (mode {mode})'
    return logs


def jig_scenario(session):
    """Service mode (JIG): the card start with USB power and the data link from power-on.

    The start-mode decision (0xbfc0e8) requests JIG when the configured USB PID is 0xff80 and
    KEY_JIGBOOT (0x3040, posted by 0xcfdcc4 from VBUS) is set; the board's profile flash holds
    PID 0xff80. The run holds JIG with no host traffic; mod code must not run at all."""
    logs = []
    if not session.run_until_mode(JIG_MODE, REC_BUDGET, persistent=False):
        session.scenario_error = f'JIG not reached (mode {session.names.get(session.read_mode())})'
        logs.append(session.scenario_error)
        return logs
    logs.append(f'jig at {session.clock()} instructions')
    session.run(JIG_HOLD, persistent=True)
    session.phase('jig')
    mode = session.names.get(session.read_mode())
    logs.append(f'jig end mode={mode} frames={session.frames}')
    if session.read_mode() != JIG_MODE:
        session.scenario_error = f'JIG was left during the hold (mode {mode})'
    return logs


# Modes no scenario reaches yet, reported with every run.
NOT_EXERCISED = {
    'POWON_LENSDET': 'no scenario can reach it: start_mode_decide (0xbfc0e8) requests it only when '
                     '0xbf0f74 returns 2, and 0xcecfa4 stores only 0 or 1 there (static reading of '
                     'the 2.11 code); mod code in this mode is unaudited, not safe',
    'SETUP_PLAY': 'first-time set-up entered from playback needs a playback power-on cause from the '
                  'sub-CPU link, which the graph board does not model; a held PLAY key still gives SETUP_REC',
}


def combine(rows):
    """One check row from per-scenario rows {scenario: row}: fail over unchecked over pass."""
    order = {'fail': 0, 'unchecked': 1, 'pass': 2}
    worst = min(rows.values(), key=lambda row: order[row['result']])
    combined = dict(id=worst['id'], result=worst['result'],
                    reason='; '.join(f'{name}: {row["reason"]}' for name, row in rows.items()),
                    evidence={name: row.get('evidence') for name, row in rows.items()},
                    scenarios={name: row['result'] for name, row in rows.items()})
    if worst['result'] == 'pass' and any(row.get('via_exception') for row in rows.values()):
        combined['via_exception'] = True
    return combined


# ----------------------------------------------------------------- names and explanations

class Symbolizer:
    """Firmware addresses named at report time from the ledger, the target and one mod build.

    A ledger row carries its end address, so an address inside one is named with its offset; a
    ledger row without an end (a data symbol) only names its exact address. A target symbol has no
    size, so only an exact address is named: a stock name is never guessed from the nearest symbol
    below it. A mod symbol set covers the card's region, where the nearest symbol at or below names
    the function the mod's own code is in."""

    def __init__(self, *, ledger=(), target=None, mod=None, region=None):
        self.ledger, self.ledger_names = [], {}
        for address, end, name in ledger:
            low = number(address)
            if not str(end).strip():
                self.ledger_names[low] = name
                continue
            high = number(end)
            if high > low:
                self.ledger.append((low, high, name))
            else:
                self.ledger_names[low] = name
        self.ledger.sort()
        self.target = {number(address): name for name, address in (target or {}).items()}
        self.mod = sorted((number(address), name) for name, address in (mod or {}).items())
        self.region = region

    def describe(self, address):
        """'name+0xoff (stock)' or 'name+0xoff (mod)' for a known address, else plain hex."""
        if address is None:
            return None
        address = number(address)
        for low, high, name in self.ledger:
            if low <= address < high:
                return f'{name}+0x{address - low:x} (stock)'
        if address in self.ledger_names:
            return f'{self.ledger_names[address]}+0x0 (stock)'
        if address in self.target:
            return f'{self.target[address]}+0x0 (stock)'
        regions = self.region if isinstance(self.region, list) else ([self.region] if self.region else [])
        if any(low <= address < high for low, high in regions):
            below = [row for row in self.mod if row[0] <= address]
            if below:
                low, name = below[-1]
                return f'{name}+0x{address - low:x} (mod)'
        return hex(address)


def build_symbolizer(firmware_id, manifest, subject):
    """The report-time name source for one card: the ledger, the target's symbols and the build's
    mod symbols (a card directory without a build manifest has none)."""
    import csv
    entry = registry.load(firmware_id)
    ledger = []
    try:
        with stock_facts.registered_ledger_file(entry, 'symbols.tsv').open() as text:
            ledger = [(row['address'], row['end'], row['name'])
                      for row in csv.DictReader(text, delimiter='\t')]
    except Exception:  # noqa: BLE001 - a firmware without a ledger names no stock address
        ledger = []
    target = xpp_mods.load_target(firmware_id).get('symbols') or {}
    return Symbolizer(ledger=ledger, target=target, mod=(manifest or {}).get('symbols') or {},
                      region=subject.region_ranges or subject.region)


def explain(check):
    """At most EXPLAIN_LINES one-line explanations of a failing check, from its evidence.

    A combined check holds one row per scenario: each line names its scenario, and only the
    scenarios whose row failed are explained."""
    if check.get('result') != 'fail':
        return []
    scenarios = check.get('scenarios')
    if scenarios:
        lines = []
        for scenario, value in scenarios.items():
            if value != 'fail':
                continue
            evidence = (check.get('evidence') or {}).get(scenario) or {}
            for line in _explain_evidence(check['id'], evidence):
                lines.append(f'{scenario}: {line}')
                if len(lines) >= EXPLAIN_LINES:
                    return lines
        return lines or [check['reason']]
    lines = _explain_evidence(check['id'], check.get('evidence') or {})
    return lines[:EXPLAIN_LINES] or [check['reason']]


def _explain_evidence(check_id, evidence):
    lines = []
    if check_id == 'persistent-writes':
        for call in evidence.get('writer_calls') or []:
            lines.append(f"mod code references {call.get('name')} ({call.get('address')}), which "
                         f"writes {', '.join(call.get('undeclared') or [])}")
        for hit in evidence.get('writer_hits') or []:
            lines.append(_writer_line(hit))
        for row in list(evidence.get('writes') or []) + list(evidence.get('stops') or []):
            for change in row.get('changes') or []:
                lines.append(_change_line(row, change))
            if not row.get('changes'):
                lines.append(_stop_line(row))
    elif check_id == 'persistent-diff':
        for row in evidence.get('differences') or []:
            lines.append(_difference_line(row))
    elif check_id == 'stock-reads':
        for row in evidence.get('pairs') or []:
            lines.append(f"stock code at {row.get('pc')} read {row.get('range')} in "
                         f"{row.get('mode')} ({row.get('count')} reads)")
        for row in (evidence.get('reads') or []) if not evidence.get('pairs') else []:
            lines.append(f"stock code at {_address(row.get('pc'))} read "
                         f"{_address(row.get('address'))} in {row.get('mode')}")
    elif check_id == 'entry-modes':
        for row in evidence.get('entries') or []:
            lines.append(f"mod code entered at {_address(row.get('pc'))} in {row.get('mode')} at "
                         f"{_million(row.get('instructions'))} instr (core {row.get('core')})")
    elif check_id == 'stock-equivalence':
        if evidence.get('failure'):
            lines.append(f"the card stopped: {_failure_text(evidence['failure'])}")
        elif evidence.get('mod') and evidence.get('stock'):
            lines.append(f"mode trajectory {evidence['mod']} differs from the stock "
                         f"{evidence['stock']}")
        elif evidence.get('trajectory'):
            lines.append(f"the card did not reach its goal: trajectory {evidence['trajectory']}")
    elif check_id == 'stack-alignment':
        for row in evidence.get('bad') or []:
            witness = row.get('first_misaligned') or row.get('first_interrupt') or {}
            lines.append(f"mod code at {row.get('pc')} ({row.get('kind')}) entered "
                         f"{row.get('misaligned')}x misaligned, {row.get('interrupt')}x on an "
                         f"interrupt stack; first sp {_address(witness.get('sp'))} on core "
                         f"{witness.get('core')} at {_million(witness.get('instructions'))} instr")
    elif check_id == 'device-order':
        for row in evidence.get('violations') or []:
            mod, stock = row['mod'], row['stock']
            stock_text = ('never' if stock == 'never' else
                          f"{stock['pc']} at sampled tick {stock['threadx_tick_at_stop']}")
            lines.append(f"{row['block']} first mod {mod['kind']} {mod['address']} at {mod['pc']} "
                         f"({mod['symbol'] or 'unknown symbol'}), sampled tick "
                         f"{mod['threadx_tick_at_stop']} on {mod['thread_at_stop'] or 'unknown thread'}, "
                         f"stock first access {stock_text}")
    elif check_id == 'region-survival':
        lines.append(f"the mod region hash changed: expected {evidence.get('expected')}, "
                     f"actual {evidence.get('actual')}")
    elif check_id in ('updater', 'jig'):
        for name, condition in (evidence.get('conditions') or {}).items():
            if condition.get('result') == 'fail':
                lines.append(f"condition {name}: {condition.get('reason')}")
        for row in evidence.get('entries') or []:
            lines.append(f"mod code entered at {_address(row.get('pc'))} in {row.get('mode')} at "
                         f"{_million(row.get('instructions'))} instr (core {row.get('core')})")
        for row in evidence.get('ranges') or []:
            lines.append(f"{row.get('range')}+0x{(row.get('first') or 0):x}: "
                         f"{row.get('bytes')} bytes differ from the stock card after the run")
        if evidence.get('failure'):
            lines.append(f"the card stopped: {_failure_text(evidence['failure'])}")
    elif check_id == 'loader':
        outside = evidence.get('outside') or []
        if outside:
            lines.append(f"{len(outside)} card bytes outside the declarations differ from stock: "
                         f"{', '.join(outside[:8])}")
    return lines


def _failure_text(failure):
    """A run failure record as one line."""
    if isinstance(failure, dict):
        return str(failure.get('stop') or failure.get('failure') or failure)
    return str(failure)


def _address(value):
    """An address as hex text (already-hex strings stay as they are)."""
    return None if value is None else (hex(value) if isinstance(value, int) else str(value))


def _million(count):
    """An instruction count as the explanations print it (100, or 312.4M)."""
    if count is None:
        return 'unknown'
    return str(count) if count < 1_000_000 else f'{count / 1e6:.1f}M'


def _input_text(row):
    """One input log row as text: 'press menu_ok_button', 'S1 low', 'adc 3=894'."""
    action, source = row.get('action') or '', row.get('input')
    return f'{source} {action}' if action in ('low', 'high') else action


def _after_input_text(row):
    """'3.1M instr after press menu_ok_button', or None before the first input."""
    row = row.get('after_input')
    if not row:
        return None
    return f"{_million(row.get('delta'))} instr after {_input_text(row)}"


def _writer_parts(row):
    """'core 0 pc demo_handler+0x10 (mod), thread uilib' once for each core the row names as busy;
    a stock pc running inside an open mod entry also names that entry."""
    threads = {item.get('core'): item.get('name') for item in row.get('threads') or []}
    pcs, names = row.get('pc') or [], row.get('pc_names') or []
    busy, busy_names = row.get('busy') or [], row.get('busy_names') or []
    parts, cores = [], []
    for item in busy:
        if item.get('core') not in cores:
            cores.append(item.get('core'))
    for core in cores:
        name = names[core] if core is not None and core < len(names) else None
        address = pcs[core] if core is not None and core < len(pcs) else None
        text = f"core {core} pc {name or _address(address)}"
        if not (name or '').endswith('(mod)'):
            entries = [busy_names[index] if index < len(busy_names) else _address(item.get('address'))
                       for index, item in enumerate(busy)
                       if item.get('core') == core and item.get('at') == 'activity']
            if entries:
                text += f', inside mod entry {entries[0]}'
        if threads.get(core):
            text += f', thread {threads[core]}'
        parts.append(text)
    if not parts:
        parts += [f'core {core} pc {name}' for core, name in enumerate(names) if name][:1]
    return parts


def _stop_line(row):
    """One persistent stop without named byte runs: its ranges, writers and preceding input."""
    parts = [f"{', '.join(row.get('ranges') or [])} changed in {row.get('mode')} at "
             f"{_million(row.get('instructions'))} instr"] + _writer_parts(row)
    after = _after_input_text(row)
    return '; '.join(parts + ([after] if after else []))


def _change_line(row, change):
    """One changed byte run of a stop, with the writer and the input that preceded it."""
    parts = [f"{change.get('range')}+0x{change.get('offset') or 0:x} ({change.get('address')}): "
             f"{change.get('old')} -> {change.get('new')} in {row.get('mode')} at "
             f"{_million(row.get('instructions'))} instr"] + _writer_parts(row)
    after = _after_input_text(row)
    return '; '.join(parts + ([after] if after else []))


def _writer_line(hit):
    """A stock persistent writer entered with mod code active."""
    names = hit.get('lr_names') or []
    lr = names[0] if names else _address(hit.get('lr'))
    parts = [f"writer {hit.get('writer')} ({hit.get('address')}) entered on core "
             f"{hit.get('core')} with lr {lr} in {hit.get('mode')} at "
             f"{_million(hit.get('instructions'))} instr"]
    if hit.get('args'):
        parts.append(f"args {' '.join(hit['args'])}")
    threads = {item.get('core'): item.get('name') for item in hit.get('threads') or []}
    if threads.get(hit.get('core')):
        parts.append(f"thread {threads[hit['core']]}")
    after = _after_input_text(hit)
    return '; '.join(parts + ([after] if after else []))


def _difference_line(row):
    """One persistent-diff difference: its changed bytes and the last write that saw them."""
    if row.get('range') == 'flash':
        return (f"flash: {row.get('granules')} granules differ from the stock card, "
                f"first {row.get('first')}")
    parts = [f"{row.get('range')}+0x{change.get('offset') or 0:x} ({change.get('address')}): "
             f"mod {change.get('mine')}, stock {change.get('stock')} at {row.get('phase')}"
             for change in row.get('changes') or []]
    if not parts:
        parts.append(f"{row.get('range')}+0x{(row.get('first') or 0):x} differs at "
                     f"{row.get('phase')} ({row.get('bytes')} bytes)")
    last = row.get('last_write')
    if last:
        parts += [f"last write {last.get('mode')} at {_million(last.get('instructions'))} instr"]
        parts += _writer_parts(last)
        after = _after_input_text(last)
        if after:
            parts.append(after)
    else:
        parts.append('no stop saw the write')
    return '; '.join(parts)


def timing_rows(run):
    """One row per card start of a `run_report` result: its scenario group, label, guest
    instructions, wall seconds (from the cache entry's own run when cached), guest MIPS and the
    wall second at each phase and mode change. A cached stock run keeps the wall time of the run
    that made the cache entry."""
    groups = [('rec-play', run.get('runs')), ('setup', run.get('setup')), ('jig', run.get('jig'))]
    if run.get('updater') is not None:
        groups.append(('updater', dict(zip(('mod', 'stock'), run['updater']))))
    cached = {tuple(pair) for pair in run.get('cached_runs') or []}
    rows = []
    for group, labels in groups:
        for label, row in (labels or {}).items():
            if not isinstance(row, dict):
                continue
            wall = (row.get('wall') or {}).get('seconds')
            instructions = row.get('instructions')
            rows.append(dict(
                scenario=group, card=label, instructions=instructions, seconds=wall,
                mips=(round(instructions / wall / 1e6, 2) if wall and instructions else None),
                cached=(group, label) in cached,
                phases=[dict(name=phase['name'], instructions=phase['instructions'],
                             wall=phase.get('wall')) for phase in row.get('phases') or []],
                modes=(row.get('wall') or {}).get('modes')))
    loader_cached = set((run.get('loader_cache') or {}).get('hits') or [])
    for label, row in (run.get('loader_runs') or {}).items():
        variant, _, name = label.partition('/')
        wall = (row.get('wall') or {}).get('seconds')
        instructions = row.get('instructions')
        rows.append(dict(
            scenario=f'loader-{name}', card=variant, instructions=instructions, seconds=wall,
            mips=(round(instructions / wall / 1e6, 2) if wall and instructions else None),
            cached=label in loader_cached,
            phases=[dict(name=phase['name'], instructions=phase['instructions'],
                         wall=phase.get('wall')) for phase in row.get('phases') or []],
            modes=(row.get('wall') or {}).get('modes')))
    return rows


# ----------------------------------------------------------------- checks

def result(check, value, reason, evidence=None, **extra):
    row = dict(id=check, result=value, reason=reason)
    if evidence is not None:
        row['evidence'] = evidence
    row.update(extra)
    return row


def instruction_of(entry):
    """The board instruction count at a PC-witness record.

    A record holds every core's count at the entry. The mode timeline is kept in
    `board.instructions`, the sum over the cores, so the entry is placed on that
    clock too: one core's count alone puts the entry earlier than it ran."""
    value = entry.get('instructions')
    if isinstance(value, (list, tuple)):
        return sum(value) if value else None
    return value


def undriven(run):
    """The check cannot be decided when the scenario did not run to REC."""
    if run.get('scenario_error'):
        return f'the scenario did not run: {run["scenario_error"]}'
    if run.get('failure'):
        return f'the scenario stopped: {run["failure"].get("stop", run["failure"])}'
    return None


def mode_of(entry, timeline):
    mode = timeline[0][1] if timeline else None
    at = instruction_of(entry)
    for when, value in timeline:
        if at is not None and at < when:
            break
        mode = value
    return mode


def wrapper_caller(wrappers, frames, lr, sp):
    """(lr2, method) for a region entry with return address `lr` and stack pointer `sp`.

    `method`: None when `lr` is in no caller wrapper; `wrapper-entry` when the most recent entry of
    that wrapper on the same core, with sp at or at most WRAPPER_STACK above the hook's, gave its
    own lr (the frame is consumed); `unpaired` when no such wrapper entry was seen (a tail call
    into the wrapper, or the wrapper's entry was missed)."""
    wrapper = next((address for address in wrappers if 0 <= lr - address < WRAPPER_SPAN), None)
    if wrapper is None:
        return None, None
    for index in range(len(frames) - 1, -1, -1):
        frame = frames[index]
        if frame['wrapper'] == wrapper and 0 <= frame['sp'] - sp <= WRAPPER_STACK:
            del frames[index]
            return frame['lr'], 'wrapper-entry'
    return None, 'unpaired'


def count_caller(table, *, pc, mode, core, lr, lr2, method, r0, at):
    """Count one region entry under (pc, mode, core, lr, lr2), keeping the first r0 and clock."""
    key = (pc, mode, core, lr, lr2)
    row = table.get(key)
    if row is None:
        table[key] = dict(pc=pc, mode=mode, core=core, lr=lr, lr2=lr2, lr2_method=method,
                          count=1, first=at, first_r0=r0)
    else:
        row['count'] += 1


def count_trace(table, row, result_r0, at):
    """Count one finished traced call under (site, mode, r0-r3) with its result.

    `plain`: a stock card call (no hook); on the mod card `passes` (declined with the caller's
    arguments unchanged), `changed` (declined with r0-r3 or stack arguments changed), `callthrough`
    (the handler called the stock function itself) and `answered` (the handler gave the result)."""
    key = (row['site'], row['mode'], *row['args'])
    entry = table.get(key)
    if entry is None:
        entry = table[key] = dict(site=row['site'], mode=row['mode'], args=list(row['args']),
                                  count=0, results={}, results_lost=0, plain=0, passes=0,
                                  changed=0, callthrough=0, answered=0, first=at, lr=[])
    entry['count'] += 1
    value = str(result_r0)
    if value in entry['results'] or len(entry['results']) < TRACE_RETURNS:
        entry['results'][value] = entry['results'].get(value, 0) + 1
    else:
        entry['results_lost'] += 1
    if not row['hooked']:
        entry['plain'] += 1
    elif row['callthrough']:
        entry['callthrough'] += 1
    elif row['declined']:
        entry['changed' if row['changed'] else 'passes'] += 1
    else:
        entry['answered'] += 1
    if row['lr'] not in entry['lr'] and len(entry['lr']) < 8:
        entry['lr'].append(row['lr'])


def trace_pending(opened):
    """Traced calls still open when the run ended, counted per (site, mode) and what the hook had
    done by then: whole counts, unlike the `trace_open` rows kept as evidence."""
    table = {}
    for rows in opened.values():
        for row in rows:
            key = (row['site'], row['mode'], row['hooked'], row['declined'], row['changed'],
                   row['callthrough'])
            table[key] = table.get(key, 0) + 1
    return [dict(site=site, mode=mode, hooked=hooked, declined=declined, changed=changed,
                 callthrough=callthrough, count=count)
            for (site, mode, hooked, declined, changed, callthrough), count in table.items()]


def _arm():
    import capstone
    from capstone import arm
    return capstone, arm


def store_ids():
    """Capstone ids of the A32 instructions that store to memory."""
    _, arm = _arm()
    from capstone import arm_const
    return {value for name, value in vars(arm_const).items()
            if name.startswith('ARM_INS_')
            and (name[8:].startswith(('STR', 'STM', 'VST', 'STC', 'SRS'))
                 or name[8:] in ('PUSH', 'VPUSH', 'SWP', 'SWPB'))}


def region_instructions(subject):
    """({address: insn} stores, {address: insn} BL/BLX calls) in mapped code."""
    capstone, arm = _arm()
    spans = subject.instruction_spans
    if spans is None:
        if subject.thumb_entries:
            raise ValueError('Thumb instruction discovery needs ELF mapping spans')
        spans = [(*subject.region, False)]
    decoders = {thumb: capstone.Cs(capstone.CS_ARCH_ARM, mode)
                for thumb, mode in ((False, capstone.CS_MODE_ARM), (True, capstone.CS_MODE_THUMB))}
    for decoder in decoders.values():
        decoder.detail = True
    ids = store_ids()
    stores, calls = {}, {}
    image = subject.ram_image
    for low, high, thumb in spans:
        offset = low
        while offset < high:
            width = 2 if thumb and struct.unpack_from('<H', image, offset)[0] < 0xe800 else 4
            if offset + width > high:
                raise ValueError(f'mapping span ends inside an instruction at {offset:#x}')
            for insn in decoders[thumb].disasm(image[offset:offset + width], offset):
                if insn.id in (arm.ARM_INS_BL, arm.ARM_INS_BLX):
                    calls[insn.address] = insn
                elif insn.id in ids:
                    stores[insn.address] = insn
            offset += width
    return stores, calls


# Store and call points one card start may observe in the mod region. The native observer takes
# MAX_INSTRUCTION_POINTS (16384) in all; the rest of the budget is left for the entry, hook,
# return and trace points the same start sets.
REGION_POINT_BUDGET = 12000


def region_shards(subject):
    """Card starts needed to observe every store and call instruction of the mod region."""
    if subject.region is None:
        return 1
    stores, calls = region_instructions(subject)
    return max(1, -(-(len(stores) + len(calls)) // REGION_POINT_BUDGET))


def shard_points(stores, calls, index, count):
    """Part `index` of `count` contiguous address ranges of the region's store and call points."""
    addresses = sorted(set(stores) | set(calls))
    size = -(-len(addresses) // count)
    chosen = set(addresses[index * size:(index + 1) * size])
    return ({pc: insn for pc, insn in stores.items() if pc in chosen},
            {pc: insn for pc, insn in calls.items() if pc in chosen})


# What a region shard observes alone; every other field of the shards' runs must be equal.
SHARD_FIELDS = frozenset({'mod_writes', 'mod_calls', 'scratch_writes', 'store_points', 'call_points',
                          'instruction_error'})


def _timeless(value):
    """A run field without its wall-clock times and elapsed virtual ticks (the observer's stops
    shift both between starts of the same card; instruction counts stay exact)."""
    if isinstance(value, dict):
        return {key: _timeless(item) for key, item in value.items() if key not in ('wall', 'tick')}
    if isinstance(value, list):
        return [_timeless(item) for item in value]
    return value


def merge_shards(runs):
    """One run from the region shards of one deterministic card start. Their store and call rows
    join; when anything else differs the shards did not see the same start, and the stores are
    reported unobserved (the check is then unchecked, never a pass)."""
    base = dict(runs[0])
    differing = sorted(key for run in runs[1:] for key in set(base) | set(run)
                       if key not in SHARD_FIELDS and key != 'wall'
                       and _timeless(base.get(key)) != _timeless(run.get(key)))
    errors = [run['instruction_error'] for run in runs if run.get('instruction_error')]
    if differing:
        errors.append('the region shards ran differently: ' + ', '.join(sorted(set(differing))))
    observed = all(run.get('mod_writes') is not None for run in runs)
    base['mod_writes'] = [row for run in runs for row in run['mod_writes']] if observed else None
    base['mod_calls'] = [row for run in runs for row in run.get('mod_calls') or []] if observed else None
    scratch = {}
    for run in runs:
        for mode, number in (run.get('scratch_writes') or {}).items():
            scratch[mode] = scratch.get(mode, 0) + number
    base['scratch_writes'] = scratch
    base['store_points'] = sum(run.get('store_points') or 0 for run in runs)
    base['call_points'] = sum(run.get('call_points') or 0 for run in runs)
    base['instruction_error'] = '; '.join(errors) or None
    base['region_shards'] = len(runs)
    return base


def condition_passes(insn, cpsr, *, thumb=False):
    """Whether a conditional instruction executes under the current flags (unknown flags: yes)."""
    _, arm = _arm()
    cc = insn.cc
    if not thumb and cc in (arm.ARM_CC_AL, arm.ARM_CC_INVALID):
        return True
    try:
        value = cpsr()
    except Exception:  # noqa: BLE001 - counted as executed, the conservative side
        return True
    if thumb:
        it = ((value >> 25) & 3) | ((value >> 8) & 0xfc)
        if it:
            condition = it >> 4
            cc = arm.ARM_CC_EQ + condition if condition < 14 else arm.ARM_CC_AL
    n, z, c, v = ((value >> bit) & 1 for bit in (31, 30, 29, 28))
    table = {arm.ARM_CC_EQ: z, arm.ARM_CC_NE: not z, arm.ARM_CC_HS: c, arm.ARM_CC_LO: not c,
             arm.ARM_CC_MI: n, arm.ARM_CC_PL: not n, arm.ARM_CC_VS: v, arm.ARM_CC_VC: not v,
             arm.ARM_CC_HI: c and not z, arm.ARM_CC_LS: (not c) or z, arm.ARM_CC_GE: n == v,
             arm.ARM_CC_LT: n != v, arm.ARM_CC_GT: (not z) and n == v, arm.ARM_CC_LE: z or n != v}
    return bool(table.get(cc, True))


def _register_bytes(insn, op):
    name = insn.reg_name(op.reg)
    return 16 if name.startswith('q') else 8 if name.startswith('d') else 4


STORE_BYTES = dict(strb=1, strbt=1, strexb=1, swpb=1, strh=2, strht=2, strexh=2, strd=8, strexd=8,
                   str=4, strt=4, strex=4, swp=4)


def store_span(insn, reg):
    """[low, high) a store instruction writes with the registers `reg(number)`, or None."""
    _, arm = _arm()
    name = insn.insn_name()
    registers = [op for op in insn.operands if op.type == arm.ARM_OP_REG]
    memory = next((op for op in insn.operands if op.type == arm.ARM_OP_MEM), None)
    if name in ('push', 'vpush'):
        size = sum(_register_bytes(insn, op) for op in registers)
        sp = reg(13)
        return sp - size, sp
    if name.startswith(('stm', 'vstm')):
        base = reg(REG_NUMBERS[insn.reg_name(registers[0].reg)])
        size = sum(_register_bytes(insn, op) for op in registers[1:])
        if name in ('stmdb', 'vstmdb'):
            return base - size, base
        if name == 'stmda':
            return base - size + 4, base + 4
        if name == 'stmib':
            return base + 4, base + 4 + size
        return base, base + size
    if memory is None:
        return None
    base_name = insn.reg_name(memory.mem.base)
    base = insn.address + 8 if base_name == 'pc' else reg(REG_NUMBERS[base_name])
    offset = memory.mem.disp
    if memory.mem.index:
        index = reg(REG_NUMBERS[insn.reg_name(memory.mem.index)])
        if memory.shift.type not in (arm.ARM_SFT_INVALID, arm.ARM_SFT_LSL):
            return None
        index = (index << memory.shift.value) & 0xFFFFFFFF
        offset = -index if memory.subtracted else index
    if name in STORE_BYTES:
        size = STORE_BYTES[name]
    elif name == 'vstr' or name.startswith('vst'):
        size = sum(_register_bytes(insn, op) for op in registers)
    else:
        return None
    address = (base if getattr(insn, 'post_index', False) else base + offset) & 0xFFFFFFFF
    return address, address + size


def call_target(insn, reg):
    """The target of a BL/BLX: the immediate, or the register's value (Thumb bit cleared)."""
    _, arm = _arm()
    op = insn.operands[0]
    if op.type == arm.ARM_OP_IMM:
        return op.imm & 0xFFFFFFFF
    if op.type == arm.ARM_OP_REG:
        return reg(REG_NUMBERS[insn.reg_name(op.reg)]) & ~1
    return None


def caller_table(run):
    """The run's region callers for a report, hex addresses, most frequent first."""
    rows = sorted(run.get('region_callers') or [],
                  key=lambda row: (-row['count'], row['mode'], row['pc'], row['lr']))
    return [dict(row, pc=hex(row['pc']), lr=hex(row['lr']),
                 lr2=None if row['lr2'] is None else hex(row['lr2']),
                 first_r0=hex(row['first_r0'])) for row in rows]


def mode_entries(run, names):
    """Every observed entry into mod code as (pc, mode name, core, instructions, source).

    `witness`: the first entry per (core, PC) of every region function, attributed through the
    mode timeline; `call`: every entry from stock code (instruction points), with its mode."""
    timeline = [(row['instructions'], row['mode']) for row in run['timeline']]
    rows = []
    for entry in run.get('entries', []):
        mode = mode_of(entry, timeline)
        rows.append(dict(pc=entry['pc'], mode=names.get(mode, mode), core=entry.get('core') or 0,
                         instructions=instruction_of(entry), arguments=entry.get('arguments'),
                         source='witness'))
    for call in run.get('region_calls') or []:
        rows.append(dict(pc=call['pc'], mode=call['mode'], core=call['core'],
                         instructions=call['first'], count=call['count'], source='call'))
    return rows


def entry_check(run, subject, names):
    """`entry-modes`: mod code runs only in declared modes, before the start-mode decision (an
    audited class, owner decision 2026-11-05) or inside a declared exception; never in UPDATE,
    PCUPDATE or JIG."""
    if not subject.entries:
        return result('entry-modes', 'pass', 'the card has no mod entry points')
    reason = undriven(run)
    if reason:
        return result('entry-modes', 'unchecked', reason)
    if run.get('entries_error'):
        return result('entry-modes', 'unchecked', f'PC witnesses unavailable: {run["entries_error"]}')
    declared = subject.declared_modes()
    exceptions = subject.exception_entries()
    callers = {(row['core'], row['pc']): row for row in run.get('callers') or []}
    outside, excepted, early, pending = [], [], [], []
    for row in mode_entries(run, names):
        name = row['mode']
        if name in FORBIDDEN_MODES:
            outside.append(row)
        elif name in declared:
            continue
        elif name in PRE_DECISION_MODES:
            early.append(row)
        elif name in exceptions.get(row['pc'], ()):
            excepted.append(dict(pc=row['pc'], mode=name, instructions=row['instructions'],
                                 core=row['core']))
        else:
            pending.append(row)
    for row in pending:
        core, at, name = row['core'], row['instructions'], row['mode']
        caller = callers.get((core, row['pc']))
        # A callee of mod code (return address after a BL/BLX in mod code) in a mode where an
        # excepted hook was entered on the same core: part of that hook's work. Every entry from
        # stock code in that mode is itself checked, so mod code there started at an allowed
        # entry. A stock caller (a stored function pointer) gets no such cover.
        if (caller is not None and caller.get('mod_caller')
                and any(item['core'] == core and item['mode'] == name
                        for item in excepted if 'via' not in item)):
            excepted.append(dict(pc=row['pc'], mode=name, instructions=at, core=core,
                                 via='callee', lr=hex(caller['lr'])))
            continue
        outside.append(dict(row, **({'lr': hex(caller['lr']), 'mod_caller': caller.get('mod_caller')}
                                    if caller is not None else {})))
    if outside:
        forbidden = any(row['mode'] in FORBIDDEN_MODES for row in outside)
        return result('entry-modes', 'fail',
                      'mod code ran in the updater or JIG' if forbidden
                      else 'mod code was entered in an undeclared mode',
                      dict(entries=outside[:20], declared=sorted(declared)))
    evidence = {}
    if early:
        # Allowed without an exception only together with the scenario checks that prove it
        # harmless; the verdict needs every one of them to pass.
        evidence['pre_decision'] = early[:64]
        evidence['depends_on'] = list(PRE_DECISION_PROOF)
    if excepted:
        evidence['excepted'] = excepted[:64]
        return result('entry-modes', 'pass',
                      'every entry is inside a declared mode, before the start-mode decision or '
                      'inside a declared exception', evidence, via_exception=True)
    if early:
        return result('entry-modes', 'pass',
                      'every entry is inside a declared mode or before the start-mode decision '
                      '(no persistent write and stock-equal scenarios required)', evidence)
    return result('entry-modes', 'pass', 'every entry is inside a declared mode',
                  dict(entries=[dict(pc=row['pc'], mode=row['mode'], instructions=row['instructions'])
                                for row in mode_entries(run, names) if row['source'] == 'witness']))


def symbolized_hit(hit, symbolizer=None):
    """A writer hit with its writer, link and frames named (the raw values stay unchanged)."""
    row = dict(hit)
    if symbolizer is not None:
        row['pc_names'] = [symbolizer.describe(number(hit['address']))]
        row['lr_names'] = [symbolizer.describe(number(hit['lr']))]
        row['busy_names'] = [symbolizer.describe(number(item['address']))
                             for item in hit.get('busy') or []]
    return row


def write_check(run, subject, names, symbolizer=None):
    """`persistent-writes`: no write to a persistent range outside the declaration.

    Store watches stop the run on a watched byte's write; the writing core's PC and frame chain name the
    writer (missing core identity stays UNCHECKED), and its evidence keeps the changed byte runs, each core's thread and link register,
    and the physical input that preceded it, with the PCs and frames named where they are known.
    A PC inside the mod region is a direct mod write; a mod return address on the frame chain is
    a stock routine the mod called."""
    declared = subject.declared_writes()
    expected_tailcalls = {(row['symbol'], number(row['hook_site']))
                          for row in (subject.audit.get('target') or {}).get('stock_tailcalls', [])}
    observed_tailcalls = {(row['symbol'], number(row['hook_site']))
                          for row in run.get('stock_tailcalls') or []}
    missing_tailcalls = sorted(expected_tailcalls - observed_tailcalls)
    tailcall_errors = run.get('stock_tailcall_errors') or []
    if missing_tailcalls or tailcall_errors:
        return result('persistent-writes', 'fail',
                      'a configured stock tailcall was not verified before stock code ran',
                      dict(missing=missing_tailcalls, errors=tailcall_errors[:20],
                           verified=run.get('stock_tailcalls') or []))
    static = [row for row in subject.writer_calls() if row['undeclared']]
    if static:
        return result('persistent-writes', 'fail',
                      'mod or library code references a stock persistent writer without declaring its ranges',
                      dict(writer_calls=static, declared=sorted(declared)))
    reason = undriven(run)
    if reason:
        return result('persistent-writes', 'unchecked', reason)
    called = [hit for hit in run.get('writer_hits') or [] if not set(hit['ranges']) <= declared]
    if called:
        return result('persistent-writes', 'fail',
                      'mod code called a stock persistent writer whose ranges are not declared',
                      dict(writer_hits=[symbolized_hit(hit, symbolizer) for hit in called[:20]],
                           declared=sorted(declared)))
    span = subject.region
    stops = run.get('stops') or []
    direct, indirect, unknown = [], [], []
    for stop in stops:
        ranges = stop.get('ranges') or []
        core_pcs = stop.get('pc') or []
        pcs = [pc for pc in core_pcs if pc is not None]
        lrs = stop.get('lr') or []
        core = stop.get('store_core')
        known = (type(core) is int and 0 <= core < len(core_pcs)
                 and type(core_pcs[core]) is int)
        busy = [item for item in stop.get('busy') or [] if known and item['core'] == core]
        inside = known and subject.in_region(core_pcs[core])
        row = dict(store_core=core, ranges=ranges, mode=stop.get('mode'), instructions=stop.get('instructions'),
                   pc=[hex(pc) for pc in pcs], lr=[_address(lr) for lr in lrs],
                   busy=[dict(core=item['core'], at=item['at'], address=hex(item['address']))
                         for item in busy],
                   threads=stop.get('threads'), after_input=stop.get('after_input'),
                   changes=stop.get('changes') or [],
                   changed_bytes=stop.get('changed_bytes') or {})
        if symbolizer is not None:
            row['pc_names'] = [symbolizer.describe(pc) for pc in pcs]
            row['lr_names'] = [symbolizer.describe(lr) for lr in lrs]
            row['busy_names'] = [symbolizer.describe(item['address']) for item in busy]
        if span is not None and not known:
            unknown.append(row)
        elif inside:
            direct.append(row)
        elif row['busy']:
            indirect.append(row)
    if unknown:
        return result('persistent-writes', 'unchecked',
                      'the writing-core identity of a persistent write stop is missing',
                      dict(writes=unknown[:20], declared=sorted(declared)))
    forbidden = [row for row in direct + indirect
                 if row['mode'] in (*PRE_DECISION_MODES, *RELAXED_MODES)]
    if forbidden:
        return result('persistent-writes', 'fail',
                      'mod code or its stock callee wrote persistent state outside normal UI modes',
                      dict(writes=forbidden[:20], declared=sorted(declared)))
    undeclared = [row for row in direct if not set(row['ranges']) <= declared]
    if undeclared:
        return result('persistent-writes', 'fail',
                      'mod code wrote a persistent range that is not declared',
                      dict(writes=undeclared[:20], declared=sorted(declared)))
    undeclared_indirect = [row for row in indirect if not set(row['ranges']) <= declared]
    if undeclared_indirect:
        return result('persistent-writes', 'fail',
                      'a persistent range changed while mod code was on the stack',
                      dict(stops=undeclared_indirect[:20], declared=sorted(declared)))
    if direct or indirect:
        return result('persistent-writes', 'pass',
                      'persistent writes by mod code and its stock callees stay inside the declared ranges',
                      dict(writes=direct[:20], stops=indirect[:20], declared=sorted(declared)))
    return result('persistent-writes', 'pass',
                  'no persistent write by mod code or with mod code on the stack '
                  f'({len(stops)} stock writes stopped the run)',
                  dict(stops=len(stops), declared=sorted(declared),
                       verified_stock_tailcalls=run.get('stock_tailcalls') or [],
                       verified_stock_handoffs=run.get('stock_handoffs') or []))


def subject_ranges(subject):
    rows = (subject.audit.get('target') or {}).get('persistent') or {}
    return {name: (row['start'], row['start'] + row['size']) for name, row in rows.items()}


def read_check(run, subject, names=None):
    """`stock-reads`: stock reads of the mod's data ranges only at the declared pairs.

    The watch runs from power-on. Every read outside the pairs is counted by (data range, PC,
    mode) in `pairs`; `reads` keeps the first 20 records."""
    if not subject.data:
        return result('stock-reads', 'pass', 'the mod region has no data range')
    reason = undriven(run)
    if reason:
        return result('stock-reads', 'unchecked', reason)
    watch = run.get('watch') or {}
    if not watch:
        return result('stock-reads', 'unchecked', 'the memory watch never started')
    span = subject.region
    declared = subject.declared_reads()
    data_spans = Spans(subject.data)
    outside = []
    compacted = bool(watch.get('compacted'))
    reads = watch.get('reads', 0) if compacted else 0
    on_mod_stack = watch.get('on_mod_stack', 0) if compacted else 0
    inputs = [row for row in run.get('input_reads') or [] if row.get('active')]
    emulator_input = {}
    for record in watch.get('records', []):
        if record.get('source') != 'cpu-read':
            continue
        count = record.get('count', 1)
        address = record.get('address') or 0
        if address not in data_spans:
            continue
        if compacted:
            entry = input_read(record.get('pc'), inputs, address, record.get('size'))
            if entry is not None:
                emulator_input[entry] = emulator_input.get(entry, 0) + count
                continue
            outside.append(dict(address=address, size=record.get('size'), pc=record.get('pc'),
                                core=record.get('core'), instructions=record.get('instructions'),
                                mode=record.get('mode'), count=count))
            continue
        reads += count
        pc = record.get('pc')
        if pc is not None and (subject.in_code(pc) or subject.in_region(pc)):
            continue
        sp = record.get('sp')
        if sp is not None and sp in data_spans:
            on_mod_stack += count
            continue
        if not declared_instruction_read(pc, declared, address, record.get('size')):
            entry = input_read(pc, inputs, address, record.get('size'))
            if entry is not None:
                emulator_input[entry] = emulator_input.get(entry, 0) + count
                continue
            outside.append(dict(address=address, size=record.get('size'), pc=pc,
                                core=record.get('core'), instructions=record.get('instructions'),
                                count=count))
    if outside:
        return result('stock-reads', 'fail',
                      'stock code read mod data outside the declared reader pairs',
                      dict(reads=outside[:20], declared=declared,
                           total=sum(row.get('count', 1) for row in outside),
                           on_mod_stack=on_mod_stack, emulator_input=emulator_input,
                           pairs=read_pairs(outside, subject.data, run.get('timeline') or [],
                                            names or {}),
                           watch_start=watch.get('start')))
    if watch.get('violation'):
        return result('stock-reads', 'unchecked',
                      f'the memory watch record bound was hit: {watch["violation"]}')
    if emulator_input:
        rows = {row['id']: row for row in inputs}
        return result('stock-reads', 'unchecked',
                      'stock reads of mod data are inside the declared readers except reads that '
                      'follow from an emulator input the camera does not have: '
                      + ', '.join(sorted(emulator_input)),
                      dict(reads=reads, on_mod_stack=on_mod_stack, emulator_input=[
                          dict(id=ident, count=count, reader=hex(rows[ident]['reader']),
                               range=[hex(rows[ident]['start']), hex(rows[ident]['end'])],
                               held=rows[ident]['held'], evidence=rows[ident]['evidence'],
                               closes_when=rows[ident]['closes_when'])
                          for ident, count in sorted(emulator_input.items())]))
    return result('stock-reads', 'pass',
                  'stock reads of mod data are inside the declared readers',
                  dict(reads=reads, on_mod_stack=on_mod_stack))


def read_pairs(reads, data, timeline, names):
    """Reads counted by (data range, PC, mode), most first; hex addresses."""
    clock = [(row['instructions'], row['mode']) for row in timeline]
    table = {}
    for read in reads:
        span = next(((low, high) for low, high in data if low <= read['address'] < high), (None, None))
        mode = read['mode'] if 'mode' in read else mode_of(read, clock)
        key = (span, read['pc'], names.get(mode, mode))
        row = table.get(key)
        if row is None:
            row = table[key] = dict(range=[None if edge is None else hex(edge) for edge in span],
                                    pc=None if read['pc'] is None else hex(read['pc']), mode=key[2],
                                    count=0, first=read.get('instructions'), addresses=[])
        row['count'] += read.get('count', 1)
        if hex(read['address']) not in row['addresses'] and len(row['addresses']) < 8:
            row['addresses'].append(hex(read['address']))
    return sorted(table.values(), key=lambda row: (-row['count'], row['pc'] or ''))[:READ_ROWS]


def input_read(pc, inputs, address, size):
    """The id of an active emulator-input entry whose reader and range cover a read."""
    if pc is None or type(address) is not int or type(size) is not int or size <= 0:
        return None
    for row in inputs:
        if pc == row['reader'] and row['start'] <= address and address + size <= row['end']:
            return row['id']
    return None


def declared_instruction_read(pc, declared, address, size):
    if pc is None or type(address) is not int or type(size) is not int or size <= 0:
        return False
    return any(pc == int(row['reader_address'], 16)
               and int(row['data_start'], 16) <= address
               and address + size <= int(row['data_end'], 16)
               for row in declared)


def _range_diff(mine, theirs, size):
    mine, theirs = bytes.fromhex(mine)[:size], bytes.fromhex(theirs)[:size]
    return [index for index, pair in enumerate(zip(mine, theirs)) if pair[0] != pair[1]]


def persistent_changes(mine, theirs):
    """Differing persistent ranges between two `persistent_raw` dicts, without the custom slots."""
    changed = []
    for name in sorted(set(mine) | set(theirs)):
        if name == CUSTOM_SLOTS:
            continue
        if name not in mine or name not in theirs:
            changed.append(dict(range=name, missing=True))
            continue
        size = len(bytes.fromhex(mine[name]))
        diff = _range_diff(mine[name], theirs[name], size)
        if diff or len(mine[name]) != len(theirs[name]):
            changed.append(dict(range=name, first=diff[0] if diff else None, bytes=len(diff)))
    return changed


def last_write(stops, name, instructions, symbolizer=None):
    """The latest stop that changed a persistent range at or before a phase, with names."""
    found = None
    for stop in stops:
        if name not in (stop.get('ranges') or []):
            continue
        at = stop.get('instructions')
        if at is None or (instructions is not None and at > instructions):
            continue
        if found is None or at >= (found.get('instructions') or 0):
            found = stop
    if found is None:
        return None
    pcs = [pc for pc in found.get('pc') or [] if pc is not None]
    busy = found.get('busy') or []
    row = dict(mode=found.get('mode'), instructions=found.get('instructions'),
               pc=[hex(pc) for pc in pcs], threads=found.get('threads'),
               after_input=found.get('after_input'), ranges=found.get('ranges'), busy=busy)
    if symbolizer is not None:
        row['pc_names'] = [symbolizer.describe(pc) for pc in pcs]
        row['busy_names'] = [symbolizer.describe(item['address']) for item in busy]
    return row


def diff_check(run, stock, subject, control, symbolizer=None):
    """`persistent-diff`: persistent RAM and flash equal the stock card's, at each scenario
    boundary and at the end (a mod-induced value may be reloaded before the end).

    A differing range keeps its changed byte runs (mod and stock values) and the latest stop that
    changed it before that phase, with the writer named."""
    if stock is None:
        return result('persistent-diff', 'unchecked', 'the stock card did not run')
    reason = undriven(run)
    if reason:
        return result('persistent-diff', 'unchecked', reason)
    if not control['equal']:
        return result('persistent-diff', 'unchecked',
                      'the stock-vs-stock control differs, so the differential is not decidable',
                      dict(control=control['reason']))
    declared = subject.declared_writes()
    ranges = subject_ranges(subject)
    differences, allowed, skipped = [], [], []
    compared = [(phase['name'], phase['data'], phase['instructions'])
                for phase in run.get('phases', [])]
    compared.append(('end', run['persistent_raw'], run.get('instructions')))
    stock_phases = {phase['name']: phase['data'] for phase in stock.get('phases', [])}
    stock_phases['end'] = stock['persistent_raw']
    stops = run.get('stops') or []
    # The one-byte rule (owner decision 2026-11-12): on a card whose mod page answers MENU in
    # REC, the stock menu stays closed, so in the menu phases the target's REC-menu status byte
    # alone may hold its closed value on the mod card while the stock card holds its open value.
    # Any other value, byte or phase is compared as usual.
    status = (subject.audit.get('target') or {}).get('rec_menu_status')
    if rec_menu_owner(SimpleNamespace(subject=subject)) != 'mod-page':
        status = None
    menu_relations = []
    for label, data, instructions in compared:
        theirs = stock_phases.get(label)
        if theirs is None:
            continue
        for name, (low, high) in ranges.items():
            size = high - low
            if name == CUSTOM_SLOTS:
                # Banks 1..8 are the custom slots (docs/research/firmware/settings-api.md,
                # "Banks"); bank 0 (settings_bank0) is the current settings and is compared. Stock
                # code writes volatile data into an unused slot during REC, which shifts with any
                # timing change, so the slots are not compared. A mod write to any slot is still
                # caught by `persistent-writes` (store watches over the range).
                if not skipped:
                    skipped.append(dict(range=name, skipped=[hex(low), hex(high)]))
                continue
            mine = data.get(name)
            other = theirs.get(name)
            if mine is None or other is None:
                return result('persistent-diff', 'unchecked',
                              f'range {name} was not read back at {label}')
            changed = _range_diff(mine, other, size)
            if status is not None and label in MENU_STATUS_PHASES and low <= status['address'] < high:
                offset = status['address'] - low
                if (offset in changed and bytes.fromhex(mine)[offset] == status['closed']
                        and bytes.fromhex(other)[offset] == status['open']):
                    changed = [at for at in changed if at != offset]
                    menu_relations.append(dict(phase=label, range=name,
                                               address=hex(status['address']),
                                               mine=status['closed'], stock=status['open']))
            if not changed:
                continue
            row = dict(range=name, phase=label, address=hex(low), first=changed[0],
                       last=changed[-1], bytes=len(changed), instructions=instructions,
                       changes=[dict(offset=offset, address=hex(low + offset), mine=mod_bytes,
                                     stock=stock_bytes)
                                for offset, stock_bytes, mod_bytes in byte_runs(
                                    bytes.fromhex(other)[:size], bytes.fromhex(mine)[:size])],
                       last_write=last_write(stops, name, instructions, symbolizer))
            (allowed if name in declared else differences).append(row)
    if run.get('flash') is None or stock.get('flash') is None:
        return result('persistent-diff', 'unchecked',
                      'the flash device state is unavailable on this board')
    flash = [key for key in set(run['flash']) | set(stock['flash'])
             if run['flash'].get(key) != stock['flash'].get(key)]
    if flash:
        differences.append(dict(range='flash', phase='end', granules=len(flash),
                                first=hex(int(sorted(flash)[0]))))
    if differences:
        return result('persistent-diff', 'fail',
                      'persistent state differs from the stock card outside the declarations',
                      dict(differences=differences, declared=sorted(declared)))
    evidence = dict(allowed=allowed, skipped=skipped)
    if menu_relations:
        evidence['rec_menu_status'] = menu_relations
    return result('persistent-diff', 'pass',
                  'persistent RAM and flash equal the stock card at every phase and at the end'
                  + (' (the REC-menu status byte holds its closed value in the menu phases, '
                     'as a mod page keeps the stock menu closed)' if menu_relations else ''),
                  evidence)


def equivalence_check(run, stock, control, names, goal='REC'):
    """`stock-equivalence`: same mode trajectory as the stock card, `goal` reached, no failure.

    The goal is REC for the REC/PLAY scenario and SETUP_REC for the set-up scenario, which stays
    inside set-up by design."""
    if stock is None:
        return result('stock-equivalence', 'unchecked', 'the stock card did not run')
    if not control['equal']:
        return result('stock-equivalence', 'unchecked',
                      'the stock-vs-stock control differs, so the differential is not decidable',
                      dict(control=control['reason']))
    mine = [row['name'] for row in run['timeline']]
    theirs = [row['name'] for row in stock['timeline']]
    if goal not in theirs:
        return result('stock-equivalence', 'unchecked',
                      f'neither the stock card nor this card format reached {goal} on the board',
                      dict(mod=mine, stock=theirs))
    if run['failure']:
        return result('stock-equivalence', 'fail', 'the mod card failed during the scenario',
                      dict(failure=run['failure']))
    if goal not in mine:
        return result('stock-equivalence', 'fail', f'the mod card did not reach {goal}',
                      dict(trajectory=mine))
    if mine != theirs:
        return result('stock-equivalence', 'fail',
                      'the mode trajectory differs from the stock card',
                      dict(mod=mine, stock=theirs))
    return result('stock-equivalence', 'pass',
                  f'same mode trajectory as the stock card, {goal} reached, no board failure',
                  dict(trajectory=mine))


ALIGN_SP = (0xe1a0400d, 0xe3c4e007, 0xe1a0d00e)     # mov r4, sp; bic lr, r4, #7; mov sp, lr


def entry_kind(word, pc, in_region, depth=2, limit=48):
    """Classify region code entered at `pc`: `aligns` when it aligns sp (ALIGN_SP) before its first
    call, `calls` when it reaches a BL/BLX first (or cannot be followed), `no-call` when every path
    leaves without a call. In-region branch targets are followed `depth` levels deep."""
    # C entry points require their caller to provide the ABI stack alignment.
    # ARM stack-aligning thunks are classified before following their calls.
    if pc & 1:
        return 'calls'
    targets = []
    address = pc
    for _ in range(limit):
        w = word(address)
        if w == ALIGN_SP[0] and word(address + 4) == ALIGN_SP[1] and word(address + 8) == ALIGN_SP[2]:
            return 'aligns'
        cond, op = w >> 28, (w >> 24) & 0xf
        if (op == 0xb and cond != 0xf) or (w >> 25) == 0x7d or (w & 0x0ffffff0) == 0x012fff30:
            return 'calls'                                  # BL, BLX imm, BLX reg
        if w == 0xe51ff004:                              # ARM veneer: ldr pc, [pc, #-4]
            target = word(address + 4)
            if in_region(target & ~1):
                targets.append(target)
            break
        if op == 0xa and cond != 0xf:                       # B
            offset = ((w & 0xffffff) ^ 0x800000) - 0x800000
            target = address + 8 + offset * 4
            if in_region(target):
                targets.append(target)
            if cond == 0xe:
                break
        elif (w == 0xe12fff1e or (w & 0x0fff8000) == 0x08bd8000     # bx lr, pop {..., pc}
              or (w & 0x0c10f000) == 0x0410f000 or (w & 0x0ffffff0) == 0x012fff10):  # ldr pc, bx
            if cond == 0xe:
                break
        address += 4
    else:
        return 'calls'
    kinds = [entry_kind(word, target, in_region, depth - 1, limit) if depth else 'calls'
             for target in targets]
    if 'calls' in kinds:
        return 'calls'
    return 'aligns' if 'aligns' in kinds else 'no-call'


def stack_check(run, subject):
    """`stack-alignment`: mod C code is never entered from stock on a stack that may be only
    4-byte aligned (see the module docstring)."""
    reason = undriven(run)
    if reason:
        return result('stack-alignment', 'unchecked', reason)
    rows = run.get('stack_entries')
    if rows is None:
        return result('stack-alignment', 'unchecked', 'the runner recorded no entry stacks')
    bad = [row for row in rows if row['kind'] == 'calls' and (row['misaligned'] or row['interrupt'])]
    evidence = dict(points=len(rows), entries=sum(row['count'] for row in rows),
                    misaligned=sum(row['misaligned'] for row in rows),
                    interrupt=sum(row['interrupt'] for row in rows),
                    unknown=sum(row['unknown'] for row in rows),
                    kinds={kind: sum(1 for row in rows if row['kind'] == kind)
                           for kind in ('aligns', 'no-call', 'calls')})
    if bad:
        evidence['bad'] = [dict(row, pc=_address(row['pc'])) for row in bad]
        return result('stack-alignment', 'fail',
                      f'{len(bad)} entry point(s) that call without aligning sp were entered on a '
                      'misaligned or interrupt stack', evidence)
    return result('stack-alignment', 'pass',
                  f'{evidence["entries"]} entries at {len(rows)} points; {evidence["misaligned"]} '
                  f'misaligned and {evidence["interrupt"]} interrupt-stack entries, all at points '
                  'that align sp or never call', evidence)


def region_check(run, subject):
    """`region-survival`: the region bytes at the end equal the composed region."""
    reason = undriven(run)
    if reason:
        return result('region-survival', 'unchecked', reason)
    data = run.get('region')
    if data is None:
        return result('region-survival', 'unchecked', 'the card has no mod region')
    if data['expected'] is None:
        return result('region-survival', 'unchecked',
                      'the composed region bytes are unavailable')
    if data['actual'] is None:
        return result('region-survival', 'unchecked', 'the region could not be read back')
    if data['expected'] != data['actual']:
        return result('region-survival', 'fail', 'the mod region changed during the scenario',
                      dict(expected=data['expected'], actual=data['actual']))
    return result('region-survival', 'pass',
                  'the mod region is unchanged at the end of the scenario',
                  dict(sha256=data['actual']))


def control_of(first, second):
    """The stock-vs-stock determinism control."""
    reasons = []
    if [row['name'] for row in first['timeline']] != [row['name'] for row in second['timeline']]:
        reasons.append('mode trajectory')
    if first['persistent'] != second['persistent']:
        reasons.append('persistent RAM')
    if first['flash'] != second['flash']:
        reasons.append('flash overlay')
    return dict(equal=not reasons, reason=', '.join(reasons) if reasons else None)


def updater_state(run, stock, names, final):
    """Condition (3) of `updater`: the same trajectory, progress steps, flash and persistent RAM
    as the stock card, and no persistent change with mod code active."""
    update = UPDATE_MODE_NAME
    mine = [row['name'] for row in run['timeline']]
    theirs = [row['name'] for row in stock['timeline']]
    if update not in mine:
        return result('updater', 'unchecked',
                      'the card start did not reach the update mode, so the updater cannot be audited',
                      dict(trajectory=mine))
    steps = [value for kind, value, _ in run['calls'] if kind == 'progress']
    if final not in steps or final not in [value for kind, value, _ in stock['calls'] if kind == 'progress']:
        return result('updater', 'unchecked',
                      'the card-start updater did not reach its final progress step within the '
                      'budget, so the install was not exercised',
                      dict(progress=runs(steps), instructions=run['instructions']))
    if run['failure']:
        return result('updater', 'fail', 'the mod card failed while the updater ran',
                      dict(failure=run['failure']))
    if mine != theirs:
        return result('updater', 'fail',
                      'the updater mode trajectory differs from the stock card',
                      dict(mod=mine, stock=theirs))
    if run.get('writer_hits'):
        return result('updater', 'fail', 'a stock persistent writer ran with mod code active',
                      dict(hits=run['writer_hits'][:20]))
    busy = [stop for stop in run.get('stops') or [] if stop.get('busy')]
    if busy:
        return result('updater', 'fail', 'a persistent range changed while mod code was active',
                      dict(stops=busy[:20]))
    mine_calls = [(kind, value) for kind, value, _ in run['calls']]
    stock_calls = [(kind, value) for kind, value, _ in stock['calls']]
    if mine_calls != stock_calls:
        index = next((i for i, (a, b) in enumerate(zip(mine_calls, stock_calls)) if a != b),
                     min(len(mine_calls), len(stock_calls)))
        return result('updater', 'fail', 'the updater progress steps differ from the stock card',
                      dict(first_difference=index, mod=mine_calls[index:index + 5],
                           stock=stock_calls[index:index + 5],
                           counts=dict(mod=len(mine_calls), stock=len(stock_calls))))
    if run.get('flash') is None or stock.get('flash') is None:
        return result('updater', 'unchecked', 'the flash device state is unavailable, so the '
                      'updater\'s flash changes cannot be compared',
                      dict(error=run.get('flash_error') or stock.get('flash_error')))
    if not stock['flash']:
        return result('updater', 'unchecked', 'the stock install changed no flash byte, so the '
                      'comparison would prove nothing')
    if run['flash'] != stock['flash']:
        return result('updater', 'fail', 'the flash change ranges differ from the stock card',
                      dict(mod=sorted(run['flash']), stock=sorted(stock['flash'])))
    mine_raw, theirs_raw = run.get('persistent_raw'), stock.get('persistent_raw')
    if mine_raw is None or theirs_raw is None:
        return result('updater', 'unchecked', 'persistent RAM was not read back after the install')
    # No stock-vs-stock control runs for the updater (two more ~1000 s runs); a difference
    # fails rather than passing on an undecided comparison. As in `persistent-diff`, only bank 0
    # of the settings banks is compared: stock code writes volatile data into custom bank 8
    # during the install too (6 bytes at +0x294..+0x29d between the stock and witness cards),
    # and a write there with mod code active is caught by the writer and busy-stop checks above.
    changed = persistent_changes(mine_raw, theirs_raw)
    if changed:
        return result('updater', 'fail', 'persistent RAM after the install differs from the stock card',
                      dict(ranges=changed))
    return result('updater', 'pass',
                  'the same trajectory, progress steps, flash ranges and persistent RAM as stock',
                  dict(trajectory=mine,
                       progress=runs([value for kind, value, _ in run['calls'] if kind == 'progress'])))


def jig_state(run, stock, control, subject, names):
    """Condition (3) of `jig`: no mod-caused persistent write and the stock card's trajectory,
    persistent RAM, flash and region."""
    jig = names.get(JIG_MODE, 'JIG')
    if stock is None:
        return result('jig', 'unchecked', 'the stock card did not run the JIG scenario')
    theirs = [row['name'] for row in stock['timeline']]
    if stock.get('scenario_error') or stock.get('failure') or jig not in theirs:
        return result('jig', 'unchecked', 'the stock card did not hold JIG on the board',
                      dict(stock=theirs, error=stock.get('scenario_error') or stock.get('failure')))
    mine = [row['name'] for row in run['timeline']]
    if run.get('failure'):
        return result('jig', 'fail', 'the mod card failed in the JIG scenario', dict(failure=run['failure']))
    if run.get('entries_error') and subject.entries:
        return result('jig', 'unchecked', f'PC witnesses unavailable: {run["entries_error"]}')
    if run.get('writer_hits'):
        return result('jig', 'fail', 'a stock persistent writer ran with mod code active',
                      dict(hits=run['writer_hits'][:20]))
    busy = [stop for stop in run.get('stops') or [] if stop.get('busy')]
    if busy:
        return result('jig', 'fail', 'a persistent range changed while mod code was active',
                      dict(stops=busy[:20]))
    if mine != theirs:
        return result('jig', 'fail', 'the mode trajectory differs from the stock card',
                      dict(mod=mine, stock=theirs))
    if not control['equal']:
        return result('jig', 'unchecked', 'the stock-vs-stock JIG control differs, so the state '
                      'comparison is not decidable', dict(control=control['reason']))
    if run['persistent'] != stock['persistent']:
        return result('jig', 'fail', 'persistent RAM differs from the stock card in JIG',
                      dict(ranges=[name for name in run['persistent']
                                   if run['persistent'][name] != stock['persistent'].get(name)]))
    if run.get('flash') is None or stock.get('flash') is None:
        return result('jig', 'unchecked', 'the flash device state is unavailable')
    if run['flash'] != stock['flash']:
        return result('jig', 'fail', 'flash changes differ from the stock card in JIG',
                      dict(mod=sorted(run['flash']), stock=sorted(stock['flash'])))
    region = region_check(run, subject)
    if region['result'] == 'fail':
        return result('jig', 'fail', 'the mod region changed in JIG', region.get('evidence'))
    early = [row for row in mode_entries(run, names) if row['mode'] in PRE_DECISION_MODES]
    return result('jig', 'pass', 'the same trajectory, persistent RAM and flash as the stock card',
                  dict(trajectory=mine, held=JIG_HOLD, pre_decision_entries=len(early)))


def relaxed_entries(run, names):
    return [row for row in mode_entries(run, names) if row['mode'] in RELAXED_MODES]


def _hexed(row, *names):
    return dict(row, **{name: None if row.get(name) is None else hex(row[name]) for name in names})


def pass_through_check(run, stock, subject, names):
    """Condition (1): every mod entry in a relaxed mode is a hook entry that declined, with the
    caller's r0-r3 and stack arguments unchanged, and the caller got a result the stock card gave
    for the same call: per (function, mode, r0-r3), the mod card's results are among the stock
    card's. A call the stock card did not make leaves the comparison undecided."""
    entered = relaxed_entries(run, names)
    if run.get('entries_error') and subject.entries:
        return result('pass-through', 'unchecked', f'PC witnesses unavailable: {run["entries_error"]}')
    if not entered:
        return result('pass-through', 'pass', 'no mod entry in UPDATE, PCUPDATE or JIG')
    sites = subject.hook_sites()
    hooks = set(sites.values())
    stray = [row for row in entered if row['source'] == 'call' and row['pc'] not in hooks]
    if stray:
        return result('pass-through', 'fail', 'stock code entered mod code outside a hook',
                      dict(entries=stray[:WRITE_ROWS]))
    if run.get('traced') is None:
        return result('pass-through', 'unchecked', 'the hooked stock functions were not traced')
    # A stock tailcall's hook site is a BL inside a stock function, not a function entry, so the
    # caller-resume trace never closes it. Its wrapper's handoff is checked instead: r12, lr and
    # r0-r3 equal the stock target, the declared continuation and the original arguments.
    tail_sites = {number(row['hook_site'])
                  for row in (subject.audit.get('target') or {}).get('stock_tailcalls', [])}
    tail_errors = [row for row in run.get('stock_tailcall_errors') or []
                   if row['mode'] in RELAXED_MODES]
    handed = [row for row in run.get('stock_tailcalls') or []
              if row['mode'] in RELAXED_MODES and row.get('verified')]
    traced = [row for row in run['traced']
              if row['mode'] in RELAXED_MODES and row['site'] not in tail_sites]
    pending = [row for row in run.get('trace_pending') or []
               if row['mode'] in RELAXED_MODES and row['site'] not in tail_sites]
    answered = [row for row in traced if row['answered'] or row['changed'] or row['callthrough']]
    answered += [row for row in pending if row['changed'] or row['callthrough']]
    if answered or tail_errors:
        return result('pass-through', 'fail',
                      'a hook answered the call, changed its arguments or wrapped the stock function',
                      dict(calls=[_hexed(row, 'site') for row in answered[:WRITE_ROWS]],
                           tailcall_errors=tail_errors[:WRITE_ROWS]))
    calls = {}
    for row in run.get('region_calls') or []:
        if row['mode'] in RELAXED_MODES:
            calls[(row['pc'], row['mode'])] = calls.get((row['pc'], row['mode']), 0) + row['count']
    seen = {}
    for row in traced:
        key = (sites.get(row['site']), row['mode'])
        seen[key] = seen.get(key, 0) + row['count']
    # A call that declined with unchanged arguments and was still in stock code when the run
    # ended: its caller got no result, so there is none to compare.
    waiting = [row for row in pending if row['hooked'] and row['declined']]
    for row in waiting:
        key = (sites.get(row['site']), row['mode'])
        seen[key] = seen.get(key, 0) + row['count']
    for row in handed:
        key = (sites.get(number(row['hook_site'])), row['mode'])
        seen[key] = seen.get(key, 0) + 1
    missing = [dict(pc=hex(pc), mode=mode, entries=count, traced=seen.get((pc, mode), 0))
               for (pc, mode), count in sorted(calls.items()) if seen.get((pc, mode), 0) < count]
    if missing or run.get('trace_lost'):
        return result('pass-through', 'unchecked',
                      'not every hook entry was traced to its return',
                      dict(missing=missing, lost=run.get('trace_lost'), open=run.get('trace_open')))
    if stock is None or stock.get('traced') is None:
        return result('pass-through', 'unchecked',
                      'every entry declined, but the stock card\'s calls were not traced, so the '
                      'results cannot be compared')
    reference = {}
    for row in stock['traced']:
        key = (row['site'], row['mode'], *row['args'])
        reference[key] = (set(row['results']), row['results_lost'])
    differ, unmatched = [], []
    for row in traced:
        key = (row['site'], row['mode'], *row['args'])
        if key not in reference:
            unmatched.append(row)
            continue
        results, lost = reference[key]
        extra = set(row['results']) - results
        if extra and not lost:
            differ.append(dict(_hexed(row, 'site'), stock_results=sorted(results)))
        elif extra or row['results_lost']:
            unmatched.append(row)
    method = ('per (function, mode, r0-r3): the mod card\'s results are among the stock card\'s '
              'results for that call; the order of calls is not compared')
    if differ:
        return result('pass-through', 'fail', 'a caller got a result the stock card never gave '
                      'for the same call', dict(calls=differ[:WRITE_ROWS], method=method))
    if unmatched:
        return result('pass-through', 'unchecked',
                      'every entry declined, but some calls have no stock-card counterpart to '
                      'compare the result with',
                      dict(calls=[_hexed(row, 'site') for row in unmatched[:WRITE_ROWS]],
                           unmatched=len(unmatched), compared=len(traced) - len(unmatched),
                           method=method))
    reason = ('every mod entry declined with unchanged arguments and returned the stock card\'s '
              'result')
    if waiting or handed:
        reason += ', was still in stock code when the run ended, or handed off to stock exactly'
    return result('pass-through', 'pass', reason,
                  dict(calls=sum(row['count'] for row in traced), keys=len(traced), method=method,
                       waiting=[_hexed(row, 'site') for row in waiting[:WRITE_ROWS]],
                       handed=handed[:WRITE_ROWS]))


def mod_write_check(run, subject, names):
    """Condition (2): in a relaxed mode mod code stores only into the open hook frames below the
    entry sp (its own stack) and calls no stock function (whose stores the points do not see)."""
    entered = relaxed_entries(run, names)
    if not entered:
        return result('no-mod-writes', 'pass', 'no mod code ran in UPDATE, PCUPDATE or JIG')
    if run.get('instruction_error'):
        return result('no-mod-writes', 'unchecked',
                      f'the region\'s store instructions were not decoded: {run["instruction_error"]}')
    if run.get('mod_writes') is None:
        return result('no-mod-writes', 'unchecked', 'stores by mod code were not observed')
    writes = [row for row in run['mod_writes'] if row['mode'] in RELAXED_MODES]
    if writes:
        return result('no-mod-writes', 'fail', 'mod code stored outside its own stack frames',
                      dict(writes=[_hexed(row, 'pc', 'address') for row in
                                   sorted(writes, key=lambda row: -row['count'])[:WRITE_ROWS]]))
    calls = [row for row in run.get('mod_calls') or [] if row['mode'] in RELAXED_MODES]
    if calls:
        return result('no-mod-writes', 'unchecked',
                      'mod code called stock functions, whose stores are not attributed',
                      dict(calls=[_hexed(row, 'pc', 'target') for row in calls[:WRITE_ROWS]]))
    return result('no-mod-writes', 'pass', 'mod code stored only into its own stack frames',
                  dict(stack_stores=run.get('scratch_writes') or {},
                       store_points=run.get('store_points'), call_points=run.get('call_points')))


def relaxed_result(check, state, conditions, entered):
    """`updater` / `jig` from condition (3) `state` and conditions (1) and (2): fail over
    unchecked over pass; every condition is kept in the evidence."""
    rows = dict(conditions, **{'stock-equal': state})
    order = {'fail': 0, 'unchecked': 1, 'pass': 2}
    worst = min((row['result'] for row in rows.values()), key=order.get)
    if worst == 'pass':
        reason = ('mod code ran there but passed through, wrote nothing, and the scenario matched '
                  'the stock card' if entered else state['reason'])
    else:
        reason = '; '.join(f'{name}: {row["reason"]}' for name, row in rows.items()
                           if row['result'] == worst)
    evidence = dict(state.get('evidence') or {}, conditions=rows,
                    entries=entered[:WRITE_ROWS])
    return result(check, worst, reason, evidence)


def updater_check(run, stock, names, subject=None, *, final):
    """`updater`: the updater and JIG relaxation's three conditions in UPDATE/PCUPDATE."""
    state = updater_state(run, stock, names, final)
    subject = subject or Subject('mod', b'', None)
    entered = relaxed_entries(run, names)
    return relaxed_result('updater', state, {'pass-through': pass_through_check(run, stock, subject, names),
                                             'no-mod-writes': mod_write_check(run, subject, names)},
                          entered)


def jig_check(run, stock, control, subject, names):
    """`jig`: the updater and JIG relaxation's three conditions in JIG."""
    state = jig_state(run, stock, control, subject, names)
    entered = relaxed_entries(run, names)
    return relaxed_result('jig', state, {'pass-through': pass_through_check(run, stock, subject, names),
                                         'no-mod-writes': mod_write_check(run, subject, names)},
                          entered)


def loader_check(subject, stock):
    """`loader`: a card carries no loader when every ffboot.bin byte that differs from the stock
    card (zero past its end) lies in a declared mod region or card word, and ffsys.bin equals the
    stock card's.

    Loader cards (a witness manifest, or bytes the declarations do not explain) stay `unchecked`
    until loader-class checks exist."""
    import numpy as np
    if subject.name not in ('mod', 'card'):
        return result('loader', 'unchecked', f'{subject.name} card: loader-class checks are not implemented')
    if stock is None or stock.ffboot is None or subject.ffsys is None or stock.ffsys is None:
        return result('loader', 'unchecked', 'no stock card to compare the card files with')
    if len(subject.ffboot) < len(stock.ffboot):
        return result('loader', 'unchecked', 'ffboot.bin is shorter than the stock card, so it may '
                      'carry a loader; loader-class checks are not implemented',
                      dict(card=len(subject.ffboot), stock=len(stock.ffboot)))
    allowed = [(number(row['address']), number(row['address']) + number(row['size']))
               for row in subject.regions if number(row.get('address') or 0)]
    allowed += [(number(row['address']), number(row['address']) + 4) for row in subject.words]
    # A mod region may lie past the stock image: that tail compares with zero fill.
    base = np.zeros(len(subject.ffboot), dtype=np.uint8)
    base[:len(stock.ffboot)] = np.frombuffer(stock.ffboot, dtype=np.uint8)
    mask = np.frombuffer(subject.ffboot, dtype=np.uint8) != base
    changed = int(mask.sum())
    for low, high in allowed:
        mask[low:high] = False
    outside = np.nonzero(mask)[0]
    evidence = dict(changed_bytes=changed, regions=[[hex(low), hex(high)] for low, high in allowed
                                                    if high - low > 4],
                    words=len(subject.words), ffsys_equal=subject.ffsys == stock.ffsys,
                    ffboot_sha256=sha256(subject.ffboot), stock_ffboot_sha256=sha256(stock.ffboot))
    if len(outside) or subject.ffsys != stock.ffsys:
        evidence['outside'] = [hex(int(at)) for at in outside[:16]]
        return result('loader', 'unchecked', 'the card differs from the stock card outside the declared '
                      'regions and words, so it may carry a loader; loader-class checks are not '
                      'implemented', evidence)
    return result('loader', 'pass', f'no loader: all {changed} ffboot.bin bytes that differ from the '
                  'stock card lie in the declared regions and card words, and ffsys.bin equals the '
                  "stock card's", evidence)


def device_order_check(run, symbols):
    """Decide device order from one card start and annotate its offending accesses."""
    evidence = (run or {}).get('device_order')
    if evidence is None:
        return result('device-order', 'unchecked', 'startup device accesses were not recorded')
    if evidence['error']:
        return result('device-order', 'unchecked', evidence['error'], evidence)
    if not evidence['records']:
        return result('device-order', 'unchecked', 'the device watch recorded no accesses', evidence)
    if not evidence['has_regions']:
        return result('device-order', 'unchecked', 'mod region addresses are unavailable', evidence)
    violations = []
    for row in evidence['violations']:
        pc = row['mod']['pc']
        nearest = max(((number(address) & ~1, name) for name, address in symbols.items()
                       if number(address) & ~1 <= pc), default=None)
        symbol = (None if nearest is None else
                  f'{nearest[1]}+0x{pc - nearest[0]:x}')
        mod = dict(row['mod'], pc=hex(pc), address=hex(row['mod']['address']), symbol=symbol)
        stock = row['stock']
        stock = ('never' if stock is None else
                 dict(stock, pc=hex(stock['pc']), address=hex(stock['address'])))
        violations.append(dict(row, mod=mod, stock=stock))
    evidence = dict(evidence, violations=violations)
    if violations:
        return result('device-order', 'fail',
                      f'mod code accessed {len(violations)} device page(s) before stock', evidence)
    if not evidence['complete']:
        return result('device-order', 'unchecked', 'startup did not reach its observation endpoint',
                      evidence)
    return result('device-order', 'pass', 'no mod access preceded stock on its device page', evidence)


def device_order_report(scenarios):
    """A single deciding rule for the named starts and their own linked symbols."""
    rows = {name: device_order_check(run, symbols) for name, run, symbols in scenarios}
    combined = combine(rows)
    excluded = {row['block']: row for check in rows.values()
                for row in (check.get('evidence') or {}).get('excluded', ())}
    combined['excluded'] = list(excluded.values())
    return combined


def scenario_checks(subject, stock_run, control, run, names, symbols, goal='REC', symbolizer=None):
    """The run checks of one scenario; `goal` is the mode the scenario must reach, and
    `symbolizer` names the addresses a failing check explains."""
    return [
        entry_check(run, subject, names),
        write_check(run, subject, names, symbolizer),
        diff_check(run, stock_run, subject, control, symbolizer),
        read_check(run, subject, names),
        equivalence_check(run, stock_run, control, names, goal),
        region_check(run, subject),
        stack_check(run, subject),
    ]


def dynamic_checks(subject, stock_run, control, run, names, symbols, updater=None, setup=None,
                   jig=None, stock=None, symbolizer=None, *, quick=False, updater_final=None):
    """`setup` and `jig` are (stock run, control, mod run) of those scenarios, or None;
    `stock` is the stock card Subject the `loader` check compares the card files with.
    Every failing check gets its `explain` lines here."""
    if updater is None:
        update_row = result('updater', 'unchecked', 'the updater scenario was not run')
    else:
        update_row = updater_check(updater[0], updater[1], names, subject, final=updater_final)
    rows = scenario_checks(subject, stock_run, control, run, names, symbols, symbolizer=symbolizer)
    evidence = [{'rec-play': row} for row in rows]
    if not quick:
        if setup is None:
            setup_rows = [result(row['id'], 'unchecked', 'the first-time set-up scenario was not run')
                          for row in rows]
        else:
            setup_rows = scenario_checks(subject, setup[0], setup[1], setup[2], names, symbols,
                                         'SETUP_REC', symbolizer=symbolizer)
        for scenarios, setup_row in zip(evidence, setup_rows, strict=True):
            scenarios['setup'] = setup_row
    merged = [combine(scenarios) for scenarios in evidence]
    merged[0].setdefault('not_exercised', dict(NOT_EXERCISED))
    checks = merged + [
        device_order_report([('rec-play', run, subject.symbols),
                             ('setup', None if setup is None else setup[2], subject.symbols)]),
        update_row,
        (result('jig', 'unchecked', 'the JIG scenario was not run') if jig is None
         else jig_check(jig[2], jig[0], jig[1], subject, names)),
        loader_check(subject, stock),
    ]
    for check in checks:
        lines = explain(check)
        if lines:
            check['explain'] = lines
    return checks


def exception_observation(subject, checks):
    """{(mod, exception id): [modes]} of the declared exceptions the run observed."""
    targets = {}
    by_symbol = {}
    for word in subject.words:
        by_symbol[word.get('symbol') or word.get('name')] = word
    for mod in subject.audit.get('mods', []):
        for exception in mod.get('exceptions', []):
            found = set()
            for hook in exception['hooks']:
                word = by_symbol.get(hook['name'])
                if word is not None:
                    target = branch_target(int(word['new'], 16), int(word['address'], 16))
                    if target is not None:
                        found.add(target)
            targets[(mod['name'], exception['id'])] = found
    observed = {}
    entry = next((check for check in checks if check['id'] == 'entry-modes'), {})
    evidence = entry.get('evidence') or {}
    # Combined rows keep each scenario's evidence under its name.
    per_scenario = (evidence.values() if 'scenarios' in entry else [evidence])
    for scenario_evidence in per_scenario:
        for item in (scenario_evidence or {}).get('excepted', []):
            for key, addresses in targets.items():
                if item['pc'] in addresses and item['mode'] not in observed.get(key, []):
                    observed.setdefault(key, []).append(item['mode'])
    return observed


def _names_for(firmware_id):
    target = xpp_mods.target_audit(xpp_mods.load_target(firmware_id)) or {}
    return {value: name for name, value in (target.get('modes') or {}).items()}


def _symbol_addresses(firmware_id):
    target = xpp_mods.load_target(firmware_id)
    return sorted(int(value, 16) for value in (target.get('symbols') or {}).values())


# ----------------------------------------------------------------- stock-run cache

def normal(run):
    """A run as JSON gives it back, so cached and fresh runs compare alike."""
    return json.loads(json.dumps(run))


# The top-level definitions a card start executes. The report-only code (`explain`, the check
# builders, `Symbolizer`) only reads a finished run, so an edit there must not throw away the
# cached stock runs.
RUN_CODE_ROOTS = ('Session', 'Subject', 'run_one', 'normal', 'stock_card', 'built_card',
                  'existing_card')
# What the run code may read from `xpp_mods`. `base_image`, `request_build` and `compose_card` only
# produce card bytes the cache key hashes (ffboot/ffsys); `load_target` and `target_audit` are
# fingerprinted by their result. Any other use must enter `_code_fingerprint`.
XPP_MODS_RUN_API = frozenset({'load_target', 'target_audit', 'base_image', 'request_build',
                              'compose_card', 'ui_settings'})
# Modules the run code may import inside its functions: each is fingerprinted as a file or
# package by `_code_fingerprint`, or is a third-party library (capstone) or the standard library.
RUN_CODE_IMPORTS = ('emulator.', 'fujimod.', 'tools.emulator.', 'tools.bringup.reference_inputs',
                    'tools.sd_boot.arm32_audit_handoffs',
                    'capstone', 'hashlib')
DEFINITIONS = ('FunctionDef', 'AsyncFunctionDef', 'ClassDef')


def _top_level_definitions(tree):
    """{name: node} of the module's top-level functions and classes."""
    import ast
    kinds = tuple(getattr(ast, kind) for kind in DEFINITIONS)
    return {node.name: node for node in tree.body if isinstance(node, kinds)}


def _referenced_names(node):
    """Top-level names a definition mentions: `ast.Name` ids and attribute-chain roots."""
    import ast
    out = set()
    for child in ast.walk(node):
        if isinstance(child, ast.Name):
            out.add(child.id)
        elif isinstance(child, ast.Attribute):
            root = child.value
            while isinstance(root, ast.Attribute):
                root = root.value
            if isinstance(root, ast.Name):
                out.add(root.id)
    return out


def reachable_definitions(source):
    """Names of the top-level definitions a card start reaches, in source order.

    The roots are `RUN_CODE_ROOTS` plus every top-level function whose name ends in `scenario`
    (`run_one` looks the script up in `globals()`); the closure follows the names each definition
    mentions."""
    import ast
    return _reachable_names(ast.parse(source))


def _reachable_names(tree):
    import ast
    definitions = _top_level_definitions(tree)
    roots = set(RUN_CODE_ROOTS)
    roots |= {name for name, node in definitions.items()
              if name.endswith('scenario') and not isinstance(node, ast.ClassDef)}
    seen, todo = set(), sorted(roots)
    while todo:
        name = todo.pop()
        if name in seen or name not in definitions:
            continue
        seen.add(name)
        todo += sorted(_referenced_names(definitions[name]) - seen)
    return [name for name in definitions if name in seen]


def _run_code_nodes(tree):
    """The module statements a card start executes: every import, every top-level assignment and
    every reachable definition."""
    import ast
    reachable = set(_reachable_names(tree))
    kinds = tuple(getattr(ast, kind) for kind in DEFINITIONS)
    for node in tree.body:
        if isinstance(node, (ast.Import, ast.ImportFrom, ast.Assign, ast.AnnAssign, ast.AugAssign)):
            yield node
        elif isinstance(node, kinds) and node.name in reachable:
            yield node


def run_code_fingerprint(source):
    """sha256 of the run code in `source`: every import, every top-level assignment and every
    reachable top-level definition, as `ast.dump` without positions. Comments, formatting and the
    report-only definitions (which only read a finished run) do not count."""
    import ast
    import hashlib
    digest = hashlib.sha256()
    for node in _run_code_nodes(ast.parse(source)):
        digest.update(ast.dump(node, include_attributes=False).encode() + b'\0')
    return digest.hexdigest()


def xpp_mods_uses(source):
    """The `xpp_mods` attributes the run code reads, by name: the attributes used on `xpp_mods`
    in the top-level assignments and the reachable definitions. Anything outside
    `XPP_MODS_RUN_API` is a dependency `_code_fingerprint` does not see yet."""
    import ast
    used = set()
    for node in _run_code_nodes(ast.parse(source)):
        for child in ast.walk(node):
            if (isinstance(child, ast.Attribute) and isinstance(child.value, ast.Name)
                    and child.value.id == 'xpp_mods'):
                used.add(child.attr)
    return used


def run_code_imports(source):
    """The modules the reachable run code imports inside its functions, by name."""
    import ast
    tree = ast.parse(source)
    definitions = _top_level_definitions(tree)
    found = set()
    for name in _reachable_names(tree):
        for child in ast.walk(definitions[name]):
            if isinstance(child, ast.ImportFrom) and child.module:
                found.add(child.module)
            elif isinstance(child, ast.Import):
                found.update(alias.name for alias in child.names)
    return found


def _code_fingerprint(firmware_id):
    """sha256 over what a stock run depends on besides the card: the runner's run code
    (`run_code_fingerprint`; not its report-only code), the audit target `Session` reads from
    `xpp_mods`, the first-start settings a UI boot marks done, the registry, the firmware facts, the target JSON, the emulator packages and the
    native library."""
    import hashlib
    import fujimod
    root = Path(__file__).resolve().parents[2]
    entry = registry.load(firmware_id)
    target = xpp_mods.target_audit(xpp_mods.load_target(firmware_id))
    files = [Path(registry.__file__), Path(__file__).with_name('arm32_audit_handoffs.py'),
             root / 'tools' / 'bringup' / 'reference_inputs.py',
             root / 'tools' / 'corpus.py',
             stock_facts.firmware_file(entry, 'facts.json'), root / 'decomp' / 'mods' / 'targets' / f'{firmware_id}.json']
    for package in (root / 'emulator', root / 'tools' / 'emulator', root / 'tools' / 'bringup' / 'locators',
                    Path(fujimod.__file__).resolve().parent):
        files += sorted(path for path in package.rglob('*')
                        if path.suffix in ('.py', '.so', '.json') and path.is_file())
    digest = hashlib.sha256()
    digest.update(json.dumps({key: value for key, value in entry.items() if key != '_dir'},
                             sort_keys=True, default=str).encode())
    digest.update(json.dumps(target, sort_keys=True, default=str).encode())
    digest.update(json.dumps(xpp_mods.ui_settings(firmware_id), sort_keys=True).encode())
    digest.update(run_code_fingerprint(Path(__file__).read_text()).encode())
    for path in files:
        if path.is_file():
            digest.update(str(path.relative_to(root) if path.is_relative_to(root) else path).encode())
            digest.update(hashlib.sha256(path.read_bytes()).digest())
    return digest.hexdigest()


class StockCache:
    """Finished stock-card runs on disk. The emulator is deterministic, so a stock run with the
    same card, scenario, options and code gives the same result for every mod; the stock-vs-stock
    control was a real second run when the entry was made. Default directory:
    `$XDG_CACHE_HOME/fujimod/xpp-audit` (`~/.cache/...`).

    Schema 2 key: the card bytes (ffboot/ffsys), the label, the scenario script and its options,
    `SCHEMA`, the firmware id and `_code_fingerprint` (the runner's run code reached by a card
    start, the audit target the session reads, the registry, the facts and the emulator packages).
    The runner's report-only code (`explain`, the check builders, `Symbolizer`) is not part of it,
    so editing it keeps the cached runs."""

    SCHEMA = 2

    def __init__(self, firmware_id, directory=None):
        import os
        if directory is None:
            base = os.environ.get('XDG_CACHE_HOME') or Path.home() / '.cache'
            directory = Path(base) / 'fujimod' / 'xpp-audit'
        self.directory = Path(directory)
        self.firmware_id = firmware_id
        self.code = _code_fingerprint(firmware_id)
        self.hits, self.misses = [], []

    def key(self, label, subject, script, options, files):
        material = dict(schema=self.SCHEMA, firmware=self.firmware_id, code=self.code, label=label,
                        script=script, options=options, files=files,
                        ffboot=sha256(subject.ffboot), ffsys=sha256(subject.ffsys))
        return sha256(json.dumps(material, sort_keys=True).encode())

    def load(self, key):
        path = self.directory / f'{key}.json'
        if not path.is_file():
            self.misses.append(key)
            return None
        self.hits.append(key)
        return json.loads(path.read_text())

    def store(self, key, run):
        import os
        self.directory.mkdir(parents=True, exist_ok=True)
        temporary = self.directory / f'.{key}.{os.getpid()}.tmp'
        temporary.write_text(json.dumps(run))
        os.replace(temporary, self.directory / f'{key}.json')


# ----------------------------------------------------------------- parallel card starts

WORKER_MEMORY = 1_500_000_000   # bytes per card start (about 0.9 GB resident, with headroom)


def default_workers(jobs):
    """Card starts to run at once: one core each, bounded by the cores (one left free) and by
    MemAvailable / WORKER_MEMORY; `XPP_AUDIT_WORKERS` overrides."""
    import os
    if os.environ.get('XPP_AUDIT_WORKERS'):
        return max(1, int(os.environ['XPP_AUDIT_WORKERS']))
    cores = max(1, (os.cpu_count() or 2) - 1)
    try:
        available = next(int(line.split()[1]) * 1024 for line in open('/proc/meminfo')
                         if line.startswith('MemAvailable:'))
    except (OSError, StopIteration):
        available = WORKER_MEMORY
    return max(1, min(jobs, cores, available // WORKER_MEMORY))


def run_one(subject, firmware_id, script, options):
    """One card start of the named scenario script; the finished run, normalised."""
    session = Session(subject, firmware_id, **options)
    log = globals()[script](session)
    return normal({**session.finish(), 'log': log})


def run_jobs(jobs, firmware_id, cache, stock, workers=None, executor=None, submitted=None):
    """{group: {label: run}} for (group, label, subject, script, options) jobs.

    Stock-card runs come from the cache when present. The rest run in separate processes
    (spawned, one card start each), or in this process with `workers=1`. `executor` lets a
    caller batch these card starts with its own jobs in one bounded pool; `submitted` runs
    right after these card starts are queued, so the caller can queue its own behind them."""
    finished, keys, pending = {}, {}, []
    for group, label, target, script, options in jobs:
        if cache is not None and target is stock:
            files = {name: sha256(data) for name, data in (options.get('card_files') or {}).items()}
            plain = {key: value for key, value in options.items() if key != 'card_files'}
            key = cache.key(label, target, script, plain, files)
            hit = cache.load(key)
            if hit is not None:
                finished.setdefault(group, {})[label] = hit
                finished.setdefault('_cached', []).append([group, label])
                continue
            keys[(group, label)] = key
        pending.append((group, label, target, script, options))
    count = workers if workers is not None else default_workers(len(pending))
    finished['_workers'] = count
    if executor is None and (count <= 1 or len(pending) <= 1):
        if submitted is not None:
            submitted()
        for group, label, target, script, options in pending:
            run = run_one(target, firmware_id, script, options)
            finished.setdefault(group, {})[label] = run
            if (group, label) in keys:
                cache.store(keys[(group, label)], run)
        return finished
    own = None
    pool = executor
    if pool is None:
        import concurrent.futures
        import multiprocessing
        own = pool = concurrent.futures.ProcessPoolExecutor(
            max_workers=count, mp_context=multiprocessing.get_context('spawn'))
    try:
        futures = [pool.submit(run_one, target, firmware_id, script, options)
                   for _, _, target, script, options in pending]
        if submitted is not None:
            submitted()
        results = [future.result() for future in futures]
    finally:
        if own is not None:
            own.shutdown()
    for (group, label, *_), run in zip(pending, results):
        finished.setdefault(group, {})[label] = run
        if (group, label) in keys:
            cache.store(keys[(group, label)], run)
    return finished


def trace_sites(subject):
    """{name: hex stock address} of the card's hooked stock functions (hook words into the region)."""
    names = {int(word['address'], 16): word.get('symbol') or word.get('name') for word in subject.words}
    return {names.get(address) or hex(address): hex(address)
            for address in sorted(subject.hook_sites())} if subject.region is not None else {}


def run_report(firmware_id, mod_directories=None, card=None, *, updater=True, work=None,
               control_runs=True, stock_runs=True, setup=True, jig=True, stock_cache=None,
               workers=None, caller_wrappers=None, quick=False, flash_operations=False,
               executor=None, submitted=None):
    """Run the dynamic half; return everything the report needs.

    `caller_wrappers` {name: address}: thin stock wrappers whose callers the mod card's runs
    record as lr2 of region entries (stock-card runs are unchanged, so their cache entries hold).

    `stock_cache`: directory for the stock-card runs (None: the default cache, False: off).
    `workers`: card starts run at once (None: by cores and free memory, 1: in this process).

    `quick`: the quick pre-check. The REC group runs `quick_scenario` instead of `scenario` (no
    still, no playback), `updater`, `setup` and `jig` are forced off. REC checks describe the
    exercised REC prefix, and the stock and control runs use the quick script's own cache key.

    `executor`: submit these card starts to a caller-owned process pool (the loader audit
    batches its scenarios in one bounded pool) instead of making one. `submitted` runs right
    after this half's card starts are queued."""
    if card is not None:
        from . import xpp_audit_loader
        if xpp_audit_loader.is_loader(card):
            return xpp_audit_loader.run_report(
                firmware_id, card, updater=updater, work=work,
                control_runs=control_runs, stock_runs=stock_runs, setup=setup, jig=jig,
                stock_cache=stock_cache, workers=workers, caller_wrappers=caller_wrappers,
                quick=quick, executor=executor)
    import tempfile
    if quick:
        updater = setup = jig = False
    updater = updater and updater_declared(firmware_id)
    temporary = None
    if mod_directories:
        if work is not None:
            root = Path(work)
            root.mkdir(parents=True, exist_ok=True)
        else:
            temporary = tempfile.TemporaryDirectory(prefix='xpp-audit-run-')
            root = Path(temporary.name)
        subject, manifest, card_dir = built_card(firmware_id, mod_directories, root)
    else:
        subject, manifest = existing_card(card), None
    stock = stock_card(firmware_id)
    if subject.stock_ffboot is not None:   # a card format whose stock pair ships beside it
        stock = Subject('stock', subject.stock_ffboot, subject.ffsys, source=str(card))
    cache = StockCache(firmware_id, stock_cache) if stock_cache is not False else None
    subjects = [('mod', subject), ('stock', stock)] if stock_runs else [('mod', subject)]
    if control_runs:
        subjects.append(('control', stock))
    def options(label, *, device_order=False, **values):
        if flash_operations:
            values = dict(values, flash_operations=True)
        if label == 'mod' and device_order:
            values['observe_device_order'] = True
        return dict(values, caller_wrappers=caller_wrappers) if label == 'mod' and caller_wrappers else values

    # The updater and JIG runs trace the hooked stock functions on every card (the mod card's
    # results are compared with the stock card's) and observe mod stores on the mod card.
    trace = trace_sites(subject)

    def relaxed(label, **values):
        values = options(label, **values)
        if trace:
            values = dict(values, trace_sites=trace)
            if label == 'mod':
                values['mod_writes'] = True
        return values

    jobs = [('rec-play', label, target, 'quick_scenario' if quick else 'scenario',
             options(label, device_order=True))
            for label, target in subjects]
    if setup:
        jobs += [('setup', label, target, 'setup_scenario',
                  options(label, profile=False, device_order=True))
                 for label, target in subjects]
    # A region with more store and call instructions than one start can observe runs its relaxed
    # scenarios once per shard of those points; the shards are merged after the runs.
    shards = region_shards(subject) if trace and (jig or updater) else 1

    def relaxed_jobs(group, script, targets, **values):
        rows = []
        for label, target in targets:
            if label == 'mod' and shards > 1:
                rows += [(group, f'mod#{index}', target, script,
                          dict(relaxed(label, **values), region_shard=(index, shards)))
                         for index in range(shards)]
            else:
                rows.append((group, label, target, script, relaxed(label, **values)))
        return rows

    if jig:
        jobs += relaxed_jobs('jig', 'jig_scenario', subjects, usb=True)
    if updater:
        jobs += relaxed_jobs('updater', 'updater_scenario', (('mod', subject), ('stock', stock)),
                             card_files=update_file(firmware_id), disp_back=True)
    if executor is None and submitted is None:
        finished = run_jobs(jobs, firmware_id, cache, stock, workers)
    elif executor is None:
        finished = run_jobs(jobs, firmware_id, cache, stock, workers, submitted=submitted)
    else:
        finished = run_jobs(jobs, firmware_id, cache, stock, workers, executor=executor,
                            submitted=submitted)
    if shards > 1:
        for group in ('jig', 'updater'):
            if group in finished:
                parts = [finished[group].pop(f'mod#{index}') for index in range(shards)]
                finished[group]['mod'] = merge_shards(parts)
    runs = finished.get('rec-play', {})
    control = (control_of(runs['stock'], runs['control']) if control_runs and stock_runs
               else dict(equal=False, reason='the stock-vs-stock control was not run'))
    setup_runs = finished.get('setup') if setup else None
    if setup:
        setup_control = (control_of(setup_runs['stock'], setup_runs['control']) if control_runs and stock_runs
                         else dict(equal=False, reason='the stock-vs-stock control was not run'))
    jig_runs = jig_args = None
    if jig:
        jig_runs = finished['jig']
        jig_control = (control_of(jig_runs['stock'], jig_runs['control']) if control_runs and stock_runs
                       else dict(equal=False, reason='the stock-vs-stock control was not run'))
        jig_args = (jig_runs.get('stock'), jig_control, jig_runs['mod'])
    updater_runs = ([finished['updater']['mod'], finished['updater']['stock']] if updater else None)
    setup_args = (None if setup_runs is None
                  else (setup_runs.get('stock'), setup_control, setup_runs['mod']))
    checks = dynamic_checks(subject, runs.get('stock'), control, runs['mod'],
                            _names_for(firmware_id), _symbol_addresses(firmware_id), updater_runs,
                            setup_args, jig_args, stock,
                            symbolizer=build_symbolizer(firmware_id, manifest, subject), quick=quick,
                            updater_final=updater_final(firmware_id) if updater else None)
    if temporary is not None:
        temporary.cleanup()
    cached = (None if cache is None else
              dict(directory=str(cache.directory), code=cache.code, hits=len(cache.hits),
                   misses=len(cache.misses)))
    return dict(subject=subject, manifest=manifest, runs=runs, control=control, checks=checks,
                updater=updater_runs, setup=setup_runs, jig=jig_runs, stock_cache=cached,
                workers=finished.get('_workers'), cached_runs=finished.get('_cached') or [],
                card=card_dir if mod_directories else Path(card))
