"""Locate stock names on one body from a reviewed sibling of the same processor.

A reviewed sibling mod target supplies each name's reference address: on
X-Processor 4, `REVIEWED_SIBLINGS` (hand-qualified
`decomp/mods/targets/<id>.json` targets with the `xp4` backend); on
X-Processor Pro, the link's `XPP_REVIEWED_SIBLINGS` (`xpp` backend), whose
rows carry the `xpp_sibling_symbols` locator the link admits. X-Processor Pro
menu tables are not XP4 table arrays, so its data names locate from code
witnesses only. X70 supplies names only, never an address: a name no
reviewed sibling declares stays unresolved. `ShapeMatcher` carries the same
masked-shape contract between two bodies with no name lookup at all;
`Sibling` adds the reviewed-sibling gate and the declared-name routes on it.

A function is matched by masked instruction shape. Branch displacements,
pc-relative literal offsets, literal pool words, `adr` immediates and
`movw`/`movt` immediates are masked, so the same code at other addresses
compares equal; every other bit, including registers, conditions, scalar
immediates and field offsets, is kept. A match is refused unless its contract
holds:

- shape: one best candidate, at least `MIN_SIMILARITY` and ahead of the next
  by `MIN_MARGIN` (`sibling-shape`); when the best candidates tie, the one
  target function whose masked shape equals the reference's, where that shape
  belongs to no other function on either body and is at least
  `EXACT_TWIN_WORDS` long (`exact_shape` in its evidence: near twins such as
  getters that read one record at +0, +2, +4 and +8 differ in a kept word);
  or the one
  target function that materializes every string the reference function
  alone materializes, at least `MIN_SIMILARITY` similar (`string_anchor` in
  its evidence); or, when no candidate is a unique best,
  the one function that every shape-matched reference caller calls at the
  paired call, at least `MIN_CALL_SITE_SIMILARITY` similar and corroborated
  by at least `MIN_CALL_SITE_CALLS` of its own calls (`sibling-call-site`);
- callees: paired calls map each reference callee to one target callee and
  back, and at least `MIN_CALLS_IN_ORDER` of the reference calls keep their
  order with an alike callee;
- callers: alike on both bodies, or none on either, and no matched reference
  caller calls another target function at the aligned call;
- data: paired literal and `movw`/`movt` values map one to one, scalar
  constants are equal and string pointers name equal strings. One scalar may
  differ as a renumbered id (`renumbered_id`, `renumbered` in the evidence):
  the masked shapes are equal, both values lie in one 64 KiB id block, and the
  function's own index base for the ids after it moves with it. Rows located
  for one request renumber each reference id the same way.

A data name is the paired value, plus the consuming field offset, at every
site in a matched reference function that materializes its reviewed address;
every matched witness must agree. A reference menu table header, row list or
resource list maps by table name instead (`xp4_menu_tables`), and code
witnesses, where they exist, must give the same address. Names located for
one request must be distinct reference objects at distinct addresses.

Static inspection only; nothing here executes firmware, and a located row is
not an observed behavior.
"""
import argparse
from array import array
from bisect import bisect_left, bisect_right
from collections import Counter
from difflib import SequenceMatcher
from functools import cached_property
import hashlib
import json
import struct
from pathlib import Path
import sys

import numpy as np

from decomp.tools import stock_code
from tools import firmware_registry as registry

ROOT = Path(__file__).resolve().parents[3]
TARGETS = ROOT / 'decomp/mods/targets'
REVIEWED_SIBLINGS = ('xt3-511', 'xt30-201')
PROCESSOR = 'X-Processor 4'
LOCATOR = 'xp4_sibling_symbols'
XPP_LOCATOR = 'xpp_sibling_symbols'
# X-Processor Pro menu table rows (decomp/tools/mod_symbols.py XPP_SIBLING_LOCATORS).
XPP_TABLE_LOCATOR = 'xpp_menu_tables'
# Refusals published by this locator start with it, so an X70 run keeps them.
UNRESOLVED_PREFIX = LOCATOR + ': '
FUNCTION_GRADES = ('sibling-shape', 'sibling-call-site')
DATA_GRADE = 'sibling-data'

MIN_SIMILARITY = 0.60
# An ordered twin pair (malloc/free) is shorter than an exact twin: both bodies hold exactly the pair.
ORDERED_TWIN_WORDS = 6
MIN_MARGIN = 0.08
MIN_CALL_SITE_SIMILARITY = 0.30
MIN_CALL_SITE_CALLS = 2
MIN_CALLS_IN_ORDER = 0.80
MIN_CALLEE_SIMILARITY = 0.50
MIN_CALLER_SIMILARITY = 0.50
MIN_DATA_PAIRED = 0.50
CANDIDATES = 48
COMMON_WORD_SHARE = 0.02
# A work bound, not evidence: the call-site route shape-matches each reference caller, and the
# caller check pairs every caller. 256 covers the X-T3 menu entry points (fn_button_press has 197
# callers); the X-T3 <-> X-T30 reviewed bindings reproduce both ways at it.
MAX_CALLERS = 256
# Also a work bound: the data route matches every reference function that materializes the
# address. 128 covers the $INFO_REC fields (X-T3 ui_info_fn_index has 63 witnesses, X-T30 66).
MAX_WITNESSES = 128
CALL_LCS_LIMIT = 64
FIELD_WINDOW = 12
FIELD_LIMIT = 0x1000
POOL = 0xF7F0A0F0  # a permanently undefined A32 encoding stands for a literal pool word
STRING_MINIMUM = 4
STRING_LIMIT = 256
ADDRESS_FLOOR = 0x10000
# X-Processor 4 DRAM is 1 GiB at 0 (decomp/mods/targets/xt3-511.h); a literal
# outside it, or below the floor, is a scalar and must be equal on both bodies.
ADDRESS_LIMIT = 0x40000000
# A tie resolves to an exact masked shape only for code at least this long, so a
# unique short stub never stands in for a function that moved.
EXACT_TWIN_WORDS = 8
# A renumbered id keeps its high halfword (UILIB icon ids are 0xff000000 + n).
ID_BLOCK = 0xFFFF0000
WORD = 0xFFFFFFFF


def renumbered_id(differing, values, ratio):
    """Evidence for the one id a target renumbered; ValueError for any other scalar difference.

    `differing` are the paired scalar values that differ, `values` every paired
    (reference, target) value of the function and `ratio` the masked similarity.
    A scalar pair (K, K') may differ only when the code is the same instruction
    for instruction (masked shapes equal), it is the function's only differing
    scalar, K and K' lie in one 64 KiB id block, and another paired value is the
    index base of the ids after it on both bodies: -(K + 1) and -(K' + 1). The
    X-T3 5.11 icon getters compare with 0xff000cdb and index their second table
    from 0xff000cdc (`movw/movt #0x00fff324`); X-T4 2.12's compare with
    0xff000e83 and index from 0xff000e84 (`#0x00fff17c`). A constant of another
    meaning would have to move twice by the same amount.
    """
    found = sorted(set(differing))
    rv, tv = found[0]
    if len(found) > 1:
        raise ValueError('scalar literals differ: ' + ', '.join(f'{a:#x} from {b:#x}' for a, b in found))
    if ratio < 1.0:
        raise ValueError(f'scalar literal {rv:#x} differs from {tv:#x} and the masked shapes differ')
    if rv & ID_BLOCK != tv & ID_BLOCK:
        raise ValueError(f'scalar literal {rv:#x} differs from {tv:#x} outside one id block')
    base = (-(rv + 1) & WORD, -(tv + 1) & WORD)
    if base not in set(values):
        raise ValueError(f'scalar literal {rv:#x} differs from {tv:#x}; no paired index base '
                         f'{base[0]:#x} -> {base[1]:#x} renumbers it too')
    return [dict(reference=rv, target=tv, index_base=list(base))]


def renumbering_conflicts(symbols):
    """{name: reason} for rows that renumber one reference id two ways; a body renumbers an id once."""
    by_id = {}
    for name, row in symbols.items():
        for item in row.get('evidence', {}).get('renumbered', ()):
            by_id.setdefault(item['reference'], {}).setdefault(item['target'], []).append(name)
    return {name: f'reference id {reference:#x} is renumbered as ' + ', '.join(f'{t:#x}' for t in sorted(found))
            for reference, found in by_id.items() if len(found) > 1
            for names in found.values() for name in names}


def _digest(data):
    return hashlib.sha256(data).hexdigest()


def address_like(value):
    return ADDRESS_FLOOR <= value < ADDRESS_LIMIT


def masked_words(words, base, lo, hi):
    """Masked shape of one contiguous A32 range and its literal pool positions.

    `words` are the range's little-endian words at `base`; [lo, hi) is the
    whole function, so a pc-relative load that reads inside it marks a pool word.
    """
    w = words.astype(np.uint32)
    m = w.copy()
    rn_pc = ((w >> 16) & 0xF) == 15
    branch = (w & 0x0E000000) == 0x0A000000
    m[branch] &= np.uint32(0xFF000000)
    single = ((w & 0x0E000000) == 0x04000000) & rn_pc
    m[single] &= np.uint32(~0x00800FFF & 0xFFFFFFFF)
    half = ((w & 0x0E400090) == 0x00400090) & rn_pc & ((w >> 28) != 0xF)
    m[half] &= np.uint32(~0x00800F0F & 0xFFFFFFFF)
    vector = ((w & 0x0F300E00) == 0x0D100A00) & rn_pc
    m[vector] &= np.uint32(~0x008000FF & 0xFFFFFFFF)
    wide = ((w & 0x0FF00000) == 0x03000000) | ((w & 0x0FF00000) == 0x03400000)
    m[wide] &= np.uint32(~0x000F0FFF & 0xFFFFFFFF)
    adr = (((w & 0x0FE00000) == 0x02800000) | ((w & 0x0FE00000) == 0x02400000)) & rn_pc
    m[adr] = (m[adr] & np.uint32(~0x01E00FFF & 0xFFFFFFFF)) | np.uint32(0x00800000)
    pools = set()
    sites = base + 4 * np.arange(len(w), dtype=np.int64)
    up = (w & 0x00800000) != 0
    for selected, offset, size in (
            (single & ((w & 0x02000000) == 0), (w & 0xFFF).astype(np.int64), 4),
            (half, (((w >> 4) & 0xF0) | (w & 0xF)).astype(np.int64), 8),
            (vector, ((w & 0xFF) * 4).astype(np.int64), 8)):
        for site, displacement, positive in zip(sites[selected], offset[selected], up[selected]):
            target = int(site) + 8 + (int(displacement) if positive else -int(displacement))
            for word in range(target - target % 4, target + size, 4):
                if lo <= word < hi:
                    pools.add(word)
    return m, pools


def field_access(word):
    """(base register, signed displacement, word with the displacement cleared) of an immediate access."""
    if word >> 28 == 0xF:
        return None
    if word & 0x0E000000 == 0x04000000 and word & 0x01000000:
        displacement = word & 0xFFF
        cleared = word & ~0x00800FFF
    elif word & 0x0E400090 == 0x00400090 and word & 0x01000000 and word & 0x60:
        displacement = ((word >> 4) & 0xF0) | (word & 0xF)
        cleared = word & ~0x00800F0F
    else:
        return None
    if word & 0x00200000:
        return None
    return (word >> 16) & 0xF, displacement if word & 0x00800000 else -displacement, cleared


def _writes(word):
    """Registers an instruction may write, approximately (enough to end a field search)."""
    if word & 0x0C000000 == 0:
        if word & 0x01900000 == 0x01100000:
            return set()
        return {(word >> 12) & 0xF}
    if word & 0x0C000000 == 0x04000000:
        written = {(word >> 12) & 0xF} if word & 0x00100000 else set()
        if word & 0x00200000 or not word & 0x01000000:
            written.add((word >> 16) & 0xF)
        return written
    if word & 0x0E000000 == 0x08000000 and word & 0x00100000:
        return {r for r in range(16) if word & (1 << r)}
    return set()


# A 1-based leaf switch: str fp, [sp, #-4]!; add fp, sp, #0; sub r0, r0, #1; cmp r0, #N;
# ldrls pc, [pc, r0, lsl #2]; b default. Its case table follows.
LEAF_SWITCH = ((0xE52DB004, 0), (0xE28DB000, 0), (0xE2400001, 0), (0xE3500000, 0xFFF),
               (0x979FF100, 0), (0xEA000000, 0xFFFFFF))


def _r0_constant(word):
    """The constant an unconditional `movw r0, #imm16` or `mov r0, #imm` loads, or None."""
    if word & 0xFFF0F000 == 0xE3000000:
        return (word >> 4) & 0xF000 | word & 0xFFF
    if word & 0xFFFFF000 == 0xE3A00000:
        value, rotate = word & 0xFF, 2 * (word >> 8 & 0xF)
        return (value >> rotate | value << (32 - rotate)) & 0xFFFFFFFF
    return None


def leaf_switch_constants(body, entry):
    """[default, case 1, case 2, ...]: the r0 constant each arm of a 1-based leaf switch loads
    first, or None for any other shape."""
    try:
        words = struct.unpack('<6I', body.read(entry, 24))
    except ValueError:
        return None
    if any(word & ~mask != want for word, (want, mask) in zip(words, LEAF_SWITCH)):
        return None
    branch = words[5] & 0xFFFFFF
    targets = [entry + 28 + 4 * (branch - 0x1000000 if branch & 0x800000 else branch)]
    imm = words[3] & 0xFF
    rotate = 2 * (words[3] >> 8 & 0xF)
    cases = ((imm >> rotate | imm << (32 - rotate)) & 0xFFFFFFFF) + 1
    targets += list(struct.unpack(f'<{cases}I', body.read(entry + 24, 4 * cases)))
    values = [_r0_constant(struct.unpack('<I', body.read(target, 4))[0]) for target in targets]
    return None if None in values else values


class Body:
    """One body's bounded functions as masked shapes, calls and data references."""

    def __init__(self, firmware_id, unit='main'):
        from ..mod_target import decomp_tools
        _, maps, _, _ = decomp_tools()
        self.entry = registry.load(firmware_id)
        if self.entry['cpu']['arch'] != 'arm32':
            raise ValueError(f'{firmware_id}: the sibling locator reads A32 code only')
        self.id, self.unit = firmware_id, unit
        self.functions = {address: [tuple(r) for r in ranges]
                          for address, ranges in maps.corpus_functions(self.entry, unit).items()}
        self.entries = sorted(self.functions)
        self._read = stock_code.reader(maps.unit_images(self.entry, unit))
        self._mapped = registry.mapped_regions(self.entry, unit)
        if unit != 'main':
            self._mapped += registry.mapped_regions(self.entry)
        self._shapes = {}

    def read(self, address, size):
        return self._read(address, size)

    def read_mapped(self, address, size):
        for base, data in self._mapped:
            if base <= address and address + size <= base + len(data):
                return data[address - base:address - base + size]
        raise ValueError(f'{self.id}: unmapped {address:#x}+{size:#x}')

    def string(self, address):
        """The printable NUL-terminated string at an address, or None."""
        for base, data in self._mapped:
            if base <= address < base + len(data):
                raw = data[address - base:address - base + STRING_LIMIT]
                break
        else:
            return None
        end = raw.find(b'\0')
        if end < STRING_MINIMUM or not all(0x20 <= c < 0x7F or c in (9, 10, 13) for c in raw[:end]):
            return None
        return bytes(raw[:end])

    def shape(self, address):
        """Masked words, word addresses, calls and data references of one function.

        A body has over two million instructions and keeps every shape, so the per-instruction
        columns are 32-bit arrays: 12 bytes an instruction, where lists of integers take over 100.
        """
        if address in self._shapes:
            return self._shapes[address]
        ranges = self.functions[address]
        lo, hi = min(r[0] for r in ranges), max(r[1] for r in ranges)
        masked, raw, sites, pools = [], [], [], set()
        for start, end in ranges:
            start4, end4 = start - start % 4, end - end % 4
            if end4 <= start4:
                continue
            data = np.frombuffer(self.read(start4, end4 - start4), dtype='<u4')
            m, p = masked_words(data, start4, lo, hi)
            masked.extend(int(x) for x in m)
            raw.extend(int(x) for x in data)
            sites.extend(range(start4, end4, 4))
            pools |= p
        index = {site: n for n, site in enumerate(sites)}
        for site in pools:
            if site in index:
                masked[index[site]] = POOL
        # A word naming an address inside its own function is a jump table entry.
        for n, word in enumerate(raw):
            if lo <= word < hi and masked[n] == word:
                masked[n] = POOL
        calls, data, low = [], [], {}
        for n, (site, word) in enumerate(zip(sites, raw)):
            if masked[n] == POOL:
                continue
            if word & 0x0F000000 == 0x0B000000 and word >> 28 != 0xF or word >> 25 == 0x7D:
                offset = ((word & 0xFFFFFF) ^ 0x800000) - 0x800000
                calls.append((n, site + 8 + 4 * offset + (2 if word >> 24 == 0xFB else 0)))
                low.clear()
                continue
            rd = (word >> 12) & 0xF
            item = None
            if word & 0x0FF00000 == 0x03000000:
                low[rd] = (n, ((word >> 4) & 0xF000) | (word & 0xFFF))
                continue
            if word & 0x0FF00000 == 0x03400000 and rd in low:
                first, value = low.pop(rd)
                item = dict(sites=(first, n), value=((((word >> 4) & 0xF000) | (word & 0xFFF)) << 16) | value,
                            register=rd)
            elif (word & 0x0E000000 == 0x04000000 and not word & 0x02000000 and word & 0x00100000
                  and (word >> 16) & 0xF == 15 and word & 0x00400000 == 0):
                displacement = word & 0xFFF
                pool = site + 8 + (displacement if word & 0x00800000 else -displacement)
                if pool % 4 == 0:
                    try:
                        item = dict(sites=(n,), value=int.from_bytes(self.read(pool, 4), 'little'),
                                    register=rd)
                    except Exception:
                        item = None
            for register in _writes(word):
                low.pop(register, None)
            if item is not None:
                item['field'] = self._field(raw, masked, item)
                data.append(item)
        result = dict(address=address, ranges=ranges, masked=array('I', masked), raw=array('I', raw),
                      sites=array('I', sites), calls=calls, data=data)
        self._shapes[address] = result
        return result

    @staticmethod
    def _field(raw, masked, item):
        """The first immediate field access through a materialized base register."""
        register = item['register']
        for n in range(item['sites'][-1] + 1, min(len(raw), item['sites'][-1] + 1 + FIELD_WINDOW)):
            word = raw[n]
            if masked[n] == POOL or word & 0x0E000000 == 0x0A000000:
                return None
            access = field_access(word)
            if access is not None and access[0] == register:
                return dict(site=n, displacement=access[1], form=access[2])
            if register in _writes(word):
                return None
        return None

    def fingerprint(self, address):
        if address not in self.functions:
            return None
        return _digest(np.asarray(self.shape(address)['masked'], dtype='<u4').tobytes())

    @cached_property
    def call_sites(self):
        """Direct BL/BLX call sites in bounded code, by callee."""
        callers = {}
        for address in self.entries:
            for _, target in self.shape(address)['calls']:
                callers.setdefault(target, set()).add(address)
        return callers

    def callers(self, address):
        return sorted(self.call_sites.get(address, ()))

    @cached_property
    def index(self):
        """Inverted index from masked word to the functions that contain it."""
        postings = {}
        for number, address in enumerate(self.entries):
            for word in set(self.shape(address)['masked']):
                if word != POOL:
                    postings.setdefault(word, []).append(number)
        limit = max(8, int(len(self.entries) * COMMON_WORD_SHARE))
        return {word: np.asarray(functions, dtype=np.int32)
                for word, functions in postings.items() if len(functions) <= limit}

    @cached_property
    def by_fingerprint(self):
        found = {}
        for address in self.entries:
            found.setdefault(self.fingerprint(address), []).append(address)
        return found

    @cached_property
    def by_length(self):
        found = {}
        for address in self.entries:
            found.setdefault(len(self.shape(address)['masked']), []).append(address)
        return found

    @cached_property
    def string_users(self):
        """{string text: the functions that materialize its address}."""
        users, last, text = {}, None, None
        for value, address, _ in self.materializations:
            if value != last:
                last, text = value, self.string(value) if address_like(value) else None
            if text is not None:
                users.setdefault(text, set()).add(address)
        return users

    @cached_property
    def materializations(self):
        """Sorted (value, function, data reference) of every literal and movw/movt value."""
        rows = [(item['value'], address, n) for address in self.entries
                for n, item in enumerate(self.shape(address)['data'])]
        rows.sort()
        return rows


def similarity(left, right):
    return SequenceMatcher(None, left, right, autojunk=False).ratio()


def candidates(reference, address, target, count=CANDIDATES):
    """Target functions sharing the most rare masked words with one reference function.

    Exact shapes are always candidates. A function made only of common words
    (a short wrapper) is compared with every target function of its length.
    """
    shape = reference.shape(address)['masked']
    scores = np.zeros(len(target.entries), dtype=np.float64)
    total = len(target.entries)
    for word in set(shape) - {POOL}:
        functions = target.index.get(word)
        if functions is not None:
            scores[functions] += np.log(total / len(functions))
    # Hundreds of functions can tie at the cutoff. The default sort orders ties differently on each kind of CPU.
    order = np.argsort(-scores, kind='stable')[:count]
    found = [target.entries[n] for n in order if scores[n] > 0]
    found += [other for other in target.by_fingerprint.get(reference.fingerprint(address), ())
              if other not in found]
    if not scores.any():
        found += [other for other in target.by_length.get(len(shape), ()) if other not in found]
    return found


class Alignment:
    """Masked word alignment of a reference and a target function."""

    def __init__(self, left, right):
        matcher = SequenceMatcher(None, left, right, autojunk=False)
        self.ratio = matcher.ratio()
        self.opcodes = matcher.get_opcodes()

    def pairs(self, left, right):
        """Pair positions: equal blocks by offset, replace blocks in order when counts agree."""
        result = {}
        left, right = sorted(left), sorted(right)
        for tag, i1, i2, j1, j2 in self.opcodes:
            ls = left[bisect_left(left, i1):bisect_left(left, i2)]
            rs = right[bisect_left(right, j1):bisect_left(right, j2)]
            if tag == 'equal':
                wanted = set(rs)
                result.update({i: j1 + i - i1 for i in ls if j1 + i - i1 in wanted})
            elif tag == 'replace' and len(ls) == len(rs):
                result.update(zip(ls, rs))
        return result


class ShapeRefusal(ValueError):
    """A refused shape match; `best` is the unique best candidate whose contract failed, if any."""

    def __init__(self, message, best=None):
        super().__init__(message)
        self.best = best


class Match:
    """One contract-passing function pair."""

    def __init__(self, address, candidate, grade, evidence, call_pairs, data_pairs):
        self.address, self.candidate, self.grade = address, candidate, grade
        self.evidence, self.call_pairs, self.data_pairs = evidence, call_pairs, data_pairs


def xpp_siblings():
    """(processor, reviewed siblings) of X-Processor Pro, as the link admits them."""
    from ..mod_target import decomp_tools
    _, maps, _, _ = decomp_tools()
    return maps.XPP_PROCESSOR, maps.XPP_REVIEWED_SIBLINGS


def processor_of(firmware_id):
    """The processor of a registered firmware."""
    return registry.load(firmware_id).get('generation', {}).get('processor')


def reviewed_siblings(firmware_id):
    """The reviewed siblings of a firmware's processor."""
    processor = processor_of(firmware_id)
    if processor == PROCESSOR:
        return REVIEWED_SIBLINGS
    xpp, reviewed = xpp_siblings()
    if processor == xpp:
        return reviewed
    raise ValueError(f'{firmware_id}: no reviewed siblings for {processor!r}')


def reviewed_symbols(firmware_id):
    """{name: address} a hand-qualified sibling target declares."""
    xpp, reviewed = xpp_siblings()
    if firmware_id in reviewed:
        return read_reviewed_symbols(firmware_id, processor=xpp, backend='xpp', reviewed_siblings=reviewed)
    return read_reviewed_symbols(firmware_id, processor=PROCESSOR, backend='xp4',
                                 reviewed_siblings=REVIEWED_SIBLINGS)


def read_reviewed_symbols(firmware_id, *, processor, backend, reviewed_siblings):
    """Read the exact declarations from a reviewed target for the same firmware bytes."""
    if firmware_id not in reviewed_siblings:
        raise ValueError(f'{firmware_id} is not a reviewed {processor} sibling')
    target = json.loads((TARGETS / f'{firmware_id}.json').read_text())
    entry = registry.load(firmware_id)
    if (target.get('generated_by') or target.get('backend') != backend
            or target.get('firmware') != firmware_id
            or target.get('firmware_sha256') != entry['source']['sha256']):
        raise ValueError(f'{firmware_id}: the target is not a hand-qualified {backend} target of these bytes')
    return {name: int(value, 0) for name, value in target.get('symbols', {}).items()}


class ShapeMatcher:
    """Compares two bodies' functions by the masked-shape contract, with no name lookup.

    Normal initialization for any X-Processor 4 or X-Processor Pro body pair: it declares no
    stock names and exposes no `locate` route, so an unreviewed reference
    body can be compared shape-only without entering `REVIEWED_SIBLINGS`.
    """

    def __init__(self, reference, target):
        self.reference = reference if isinstance(reference, Body) else Body(reference)
        self.target = target if isinstance(target, Body) else Body(target)
        self.processor = self.reference.entry.get('generation', {}).get('processor')
        if self.processor not in (PROCESSOR, xpp_siblings()[0]):
            raise ValueError(f'{self.reference.id} is not an X-Processor 4 or X-Processor Pro body')
        if self.target.entry.get('generation', {}).get('processor') != self.processor:
            raise ValueError(f'{self.target.id} is not an {self.processor} body')
        self.locator = LOCATOR if self.processor == PROCESSOR else XPP_LOCATOR
        self._shape_matches, self._matches, self._alike_cache, self._similarities = {}, {}, {}, {}
        self._kernel, self._relaxed = None, False
        self._word_counts = {}

    def masked_similarity(self, left, right):
        """`similarity` of a reference and a target function's masked shapes, computed once per pair.

        The shape, call-site and caller checks compare the same pairs again for every name whose
        witnesses or callers they share.
        """
        key = left, right
        if key not in self._similarities:
            self._similarities[key] = similarity(self.reference.shape(left)['masked'],
                                                 self.target.shape(right)['masked'])
        return self._similarities[key]

    def _masked_word_counts(self, body, address):
        key = body is self.reference, address
        if key not in self._word_counts:
            self._word_counts[key] = Counter(body.shape(address)['masked'])
        return self._word_counts[key]

    def best_matches(self, address, others, count):
        """The `count` best (masked similarity, target function) of `others`, best first, exactly as
        `sorted(..., reverse=True)[:count]` orders them.

        A function whose bound (the shared word multiset, `SequenceMatcher.quick_ratio`, never below
        the similarity) is under the last of the best so far is not compared in full.
        """
        words = self._masked_word_counts(self.reference, address)
        size = len(self.reference.shape(address)['masked'])
        bounds = []
        for other in others:
            known = self._similarities.get((address, other))
            if known is None:
                theirs = self._masked_word_counts(self.target, other)
                total = size + len(self.target.shape(other)['masked'])
                known = 2.0 * sum((words & theirs).values()) / total if total else 1.0
            bounds.append((known, other))
        bounds.sort(reverse=True)
        best = []
        for bound, other in bounds:
            if len(best) >= count and bound < best[count - 1][0]:
                break
            best.append((self.masked_similarity(address, other), other))
            best.sort(reverse=True)
        return best[:count]

    # Contract checks -----------------------------------------------------

    def _alike(self, left, right):
        key = left, right, self._relaxed
        if key not in self._alike_cache:
            self._alike_cache[key] = self._compare_callees(left, right)
        return self._alike_cache[key]

    def _compare_callees(self, left, right):
        reference, target = self.reference, self.target
        if left in reference.functions and right in target.functions:
            if reference.fingerprint(left) == target.fingerprint(right):
                return True
            a, b = reference.shape(left)['masked'], target.shape(right)['masked']
            if 2 * min(len(a), len(b)) < MIN_CALLEE_SIMILARITY * (len(a) + len(b)):
                return False
            return self.masked_similarity(left, right) >= MIN_CALLEE_SIMILARITY
        if left in reference.functions or right in target.functions:
            return False
        try:
            lw = np.frombuffer(reference.read_mapped(left, 32), dtype='<u4')
            rw = np.frombuffer(target.read_mapped(right, 32), dtype='<u4')
        except ValueError:
            return self._relaxed and self._kernel_callees_alike(left, right)
        if np.array_equal(masked_words(lw, left, left, left + 32)[0],
                          masked_words(rw, right, right, right + 32)[0]):
            return True
        return self._relaxed and self._kernel_callees_alike(left, right)

    def _kernel_callees_alike(self, left, right):
        """Whether two callees outside the main unit are kernel functions as alike as callees in it.

        A main function that calls the kernel's task services (the dispatch auto-task wrappers)
        pairs its calls through the kernel bodies; their first words may differ where the
        kernel's own shape is still the same function (the kernel log routine)."""
        if self.reference.unit != 'main' or self.target.unit != 'main':
            return False
        if self._kernel is None:
            try:
                self._kernel = type(self)(Body(self.reference.id, 'kernel'), Body(self.target.id, 'kernel'))
            except ValueError:
                self._kernel = False
        if not self._kernel:
            return False
        reference, target = self._kernel.reference, self._kernel.target
        if left not in reference.functions or right not in target.functions:
            return False
        if reference.fingerprint(left) == target.fingerprint(right):
            return True
        return self._kernel.masked_similarity(left, right) >= MIN_CALLEE_SIMILARITY

    def _call_pairs(self, address, candidate, alignment):
        """(reference callee, target callee, alike) of the paired calls, in order.

        Alike callees pair by longest common subsequence; a gap between two
        alike pairs with the same number of calls on both sides pairs in order.
        Long call lists pair through the masked word alignment instead.
        """
        left, right = self.reference.shape(address)['calls'], self.target.shape(candidate)['calls']
        if len(left) > CALL_LCS_LIMIT or len(right) > CALL_LCS_LIMIT:
            positions = alignment.pairs([n for n, _ in left], [n for n, _ in right])
            by_position = dict(right)
            return [(callee, by_position[positions[n]], self._alike(callee, by_position[positions[n]]))
                    for n, callee in left if n in positions]

        def agrees(i, j):
            return self._alike(left[i][1], right[j][1])

        table = [[0] * (len(right) + 1) for _ in range(len(left) + 1)]
        for i in range(len(left) - 1, -1, -1):
            for j in range(len(right) - 1, -1, -1):
                table[i][j] = (table[i + 1][j + 1] + 1 if agrees(i, j)
                               else max(table[i + 1][j], table[i][j + 1]))
        anchors, i, j = [], 0, 0
        while i < len(left) and j < len(right):
            if agrees(i, j) and table[i][j] == table[i + 1][j + 1] + 1:
                anchors.append((i, j))
                i, j = i + 1, j + 1
            elif table[i + 1][j] >= table[i][j + 1]:
                i += 1
            else:
                j += 1
        pairs, previous = [], (-1, -1)
        for anchor in anchors + [(len(left), len(right))]:
            gap_left = range(previous[0] + 1, anchor[0])
            gap_right = range(previous[1] + 1, anchor[1])
            if len(gap_left) == len(gap_right):
                pairs.extend((left[a][1], right[b][1], False) for a, b in zip(gap_left, gap_right))
            if anchor[0] < len(left):
                pairs.append((left[anchor[0]][1], right[anchor[1]][1], True))
            previous = anchor
        return pairs

    def check_callees(self, address, candidate, alignment, exclude=None, substituted=()):
        """Paired calls map callees one to one and keep their order with alike callees.

        Calls to `exclude` (the callee a call-site match is asking about) are
        paired but not required to be alike. Paired calls in `substituted`
        ((reference callee, target callee) pairs, xp4_sibling_units' site
        route) stay out of the one-to-one map and count as not alike.
        """
        left, right = self.reference.shape(address)['calls'], self.target.shape(candidate)['calls']
        pairs = self._call_pairs(address, candidate, alignment)
        forward, backward = {}, {}
        for callee, other, _ in pairs:
            if (callee, other) in substituted:
                continue
            if forward.setdefault(callee, other) != other:
                raise ValueError(f'reference callee {callee:#x} pairs with {forward[callee]:#x} and {other:#x}')
            if backward.setdefault(other, callee) != callee:
                raise ValueError(f'target callee {other:#x} pairs with {backward[other]:#x} and {callee:#x}')
        alike = sum(1 for callee, other, agrees in pairs
                    if agrees and callee != exclude and (callee, other) not in substituted)
        required = [callee for _, callee in left if callee != exclude]
        if required and alike < MIN_CALLS_IN_ORDER * len(required):
            raise ValueError(f'{alike} of {len(required)} calls keep their order with alike callees '
                             f'(at least {MIN_CALLS_IN_ORDER:.0%} required)')
        if not left and right:
            raise ValueError(f'the reference makes no call; the candidate makes {len(right)}')
        return dict(calls=len(left), calls_in_order=alike, target_calls=len(right)), pairs

    def check_callers(self, address, candidate):
        """Callers alike on both bodies, or none on either."""
        reference, target = self.reference, self.target
        left, right = reference.callers(address), target.callers(candidate)
        if not left and not right:
            return dict(callers=0, target_callers=0, callers_alike=0)
        if not left or not right:
            raise ValueError(f'{len(left)} reference callers but {len(right)} target callers')
        if max(len(left), len(right)) > MAX_CALLERS:
            if not 0.5 <= len(right) / len(left) <= 2:
                raise ValueError(f'{len(left)} reference callers but {len(right)} target callers')
            return dict(callers=len(left), target_callers=len(right), callers_alike=None)
        unused, alike, in_sequence = list(right), 0, 0
        for caller in left:
            scored = self.best_matches(caller, unused, 1)
            if not scored:
                break
            (score, other), = scored
            if score < MIN_CALLER_SIMILARITY:
                other = self.caller_in_sequence(caller, unused, address, candidate)
                if other is None:
                    continue
                in_sequence += 1
            alike += 1
            unused.remove(other)
        required = max(1, (min(len(left), len(right)) + 1) // 2)
        if alike < required:
            raise ValueError(f'{alike} of {len(left)} reference callers have an alike target caller '
                             f'among {len(right)} ({required} required)')
        evidence = dict(callers=len(left), target_callers=len(right), callers_alike=alike)
        if in_sequence:
            evidence['callers_in_sequence'] = in_sequence
        return evidence

    def caller_in_sequence(self, caller, others, address, candidate):
        """The one target caller that makes the reference caller's calls in order, else None.

        A caller that grew (more cases, more code after the shared part) falls below the masked
        similarity of an alike caller, but still makes at least MIN_CALLS_IN_ORDER of the
        reference caller's calls, in order, to alike callees, and each of its calls to the
        reference function pairs with a call to the candidate.
        """
        reference = self.reference.shape(caller)
        if not reference['calls']:
            return None
        found, wanted = [], MIN_CALLS_IN_ORDER * len(reference['calls'])
        own_calls = sum(1 for _, callee in reference['calls'] if callee == address)
        for other in others:
            target = self.target.shape(other)
            if len(target['calls']) < wanted or \
                    sum(1 for _, callee in target['calls'] if callee == candidate) != own_calls:
                continue
            alignment = Alignment(reference['masked'], target['masked'])
            pairs = self._call_pairs(caller, other, alignment)
            own = [(callee, agrees) for ref, callee, agrees in pairs if ref == address]
            if not own or any(callee != candidate or not agrees for callee, agrees in own):
                continue
            if sum(agrees for *_, agrees in pairs) >= wanted:
                found.append(other)
        return found[0] if len(found) == 1 else None

    def check_data(self, address, candidate, alignment):
        """Paired literal values map one to one; scalars and strings are equal, but for one
        renumbered id (`renumbered_id`)."""
        reference, target = self.reference, self.target
        left, right = reference.shape(address)['data'], target.shape(candidate)['data']
        positions = alignment.pairs([item['sites'][-1] for item in left],
                                    [item['sites'][-1] for item in right])
        by_site = {item['sites'][-1]: item for item in right}
        forward, backward, pairs, differing = {}, {}, [], []
        for item in left:
            m = positions.get(item['sites'][-1])
            if m is None:
                continue
            other = by_site[m]
            rv, tv = item['value'], other['value']
            if forward.setdefault(rv, tv) != tv:
                raise ValueError(f'reference literal {rv:#x} pairs with {forward[rv]:#x} and {tv:#x}')
            if backward.setdefault(tv, rv) != rv:
                raise ValueError(f'target literal {tv:#x} pairs with {backward[tv]:#x} and {rv:#x}')
            if not address_like(rv) or not address_like(tv):
                if rv != tv:
                    differing.append((rv, tv))
            else:
                text = reference.string(rv)
                if text is not None and target.string(tv) != text:
                    raise ValueError(f'string literal {rv:#x} {text!r} differs at {tv:#x}')
            pairs.append((item, other))
        if left and len(pairs) < MIN_DATA_PAIRED * len(left):
            raise ValueError(f'{len(pairs)} of {len(left)} literal references pair '
                             f'(at least {MIN_DATA_PAIRED:.0%} required)')
        evidence = dict(literals=len(left), literals_paired=len(pairs))
        if differing:
            evidence['renumbered'] = renumbered_id(
                differing, [(a['value'], b['value']) for a, b in pairs], alignment.ratio)
        return evidence, pairs

    def _contract(self, address, candidate, grade, shape_evidence, exclude=None, substituted=()):
        reference, target = self.reference, self.target
        alignment = Alignment(reference.shape(address)['masked'], target.shape(candidate)['masked'])
        try:
            callees, call_pairs = self.check_callees(address, candidate, alignment, exclude, substituted)
            callers = self.check_callers(address, candidate)
            data, data_pairs = self.check_data(address, candidate, alignment)
        except ValueError as error:
            raise ValueError(f'{candidate:#x} (masked similarity {alignment.ratio:.3f}): {error}') from error
        evidence = dict(similarity=round(alignment.ratio, 4), **shape_evidence, **callees, **callers, **data)
        return Match(address, candidate, grade, evidence, call_pairs, data_pairs)

    # Routes -------------------------------------------------------------

    def match_shape(self, address, exclude=None):
        """The unique best masked-shape candidate that passes the contract.

        With `exclude`, calls to that reference callee need not be alike.
        """
        key = address, exclude
        if key in self._shape_matches:
            found = self._shape_matches[key]
            if isinstance(found, ValueError):
                raise found
            return found
        try:
            try:
                found = self._match_shape(address, exclude)
            except ValueError as strict:
                # A caller of the kernel's task services pairs those callees by their kernel
                # shapes; only a match the strict contract refused takes this second pass, so a
                # row the strict contract gives keeps its evidence.
                if self.reference.unit != 'main' or self.target.unit != 'main':
                    raise
                self._relaxed = True
                try:
                    found = self._match_shape(address, exclude)
                except ValueError:
                    raise strict from None
                finally:
                    self._relaxed = False
        except ValueError as error:
            self._shape_matches[key] = error
            raise
        self._shape_matches[key] = found
        return found

    def exact_twin(self, address, candidate):
        """Whether the candidate's masked shape is the reference's and no other function on
        either body has it. Masking keeps registers, conditions, scalar immediates and field
        offsets, so near twins that differ in one such word still tell apart."""
        reference, target = self.reference, self.target
        fingerprint = reference.fingerprint(address)
        return (len(reference.shape(address)['masked']) >= EXACT_TWIN_WORDS
                and target.fingerprint(candidate) == fingerprint
                and reference.by_fingerprint.get(fingerprint) == [address]
                and target.by_fingerprint.get(fingerprint) == [candidate])

    def ordered_twin(self, address, first, second):
        """The target function a tied reference function pairs with by order, or None.

        Two functions of one masked shape that sit at the same distance on both bodies
        (newlib's malloc and free wrappers are 0x20 apart on X-T3 5.11 and X-T4 2.12) cannot be
        told apart by shape. When the reference has exactly those two functions of that shape,
        the target exactly the two tied candidates, and the gaps are equal, the lower reference
        function pairs with the lower candidate and the higher with the higher."""
        reference, target = self.reference, self.target
        fingerprint = reference.fingerprint(address)
        theirs = sorted(reference.by_fingerprint.get(fingerprint, ()))
        ours = sorted((first, second))
        if (len(reference.shape(address)['masked']) < ORDERED_TWIN_WORDS or len(theirs) != 2
                or address not in theirs or sorted(target.by_fingerprint.get(fingerprint, ())) != ours
                or theirs[1] - theirs[0] != ours[1] - ours[0]):
            return None
        return ours[theirs.index(address)]

    def string_anchor(self, address):
        """(target function, texts): the one target function that materializes every string
        only this reference function materializes, or None."""
        reference, target = self.reference, self.target
        texts = sorted({text for text in (reference.string(item['value'])
                                          for item in reference.shape(address)['data']
                                          if address_like(item['value']))
                        if text is not None and reference.string_users.get(text) == {address}})
        if not texts:
            return None
        users = set.intersection(*(target.string_users.get(text, set()) for text in texts))
        if len(users) != 1:
            return None
        return users.pop(), texts

    def _match_shape(self, address, exclude=None):
        reference, target = self.reference, self.target
        if address not in reference.functions:
            raise ValueError(f'{address:#x} is not a function entry in the {reference.id} bounds')
        scored = self.best_matches(address, candidates(reference, address, target), 2)
        if not scored:
            raise ValueError('no target function shares a masked instruction')
        best, candidate = scored[0]
        second, runner = scored[1] if len(scored) > 1 else (0.0, None)
        if best < MIN_SIMILARITY:
            raise ValueError(f'best masked similarity {best:.3f} at {candidate:#x} is below '
                             f'{MIN_SIMILARITY:.2f}')
        evidence = dict(runner_up=round(second, 4))
        if runner is not None:
            evidence['runner_up_address'] = runner
        if best - second < MIN_MARGIN and self.exact_twin(address, candidate):
            evidence['exact_shape'] = True
        elif best - second < MIN_MARGIN and (pair := self.ordered_twin(address, candidate, runner)) is not None:
            candidate = pair
            evidence['ordered_twin'] = True
        elif best - second < MIN_MARGIN:
            tie = f'no unique best: {candidate:#x} {best:.3f} and {runner:#x} {second:.3f}'
            anchored = self.string_anchor(address)
            if anchored is None:
                raise ValueError(tie)
            candidate, texts = anchored
            anchored_similarity = self.masked_similarity(address, candidate)
            if anchored_similarity < MIN_SIMILARITY:
                raise ValueError(f'{tie}; string-anchored {candidate:#x} masked similarity '
                                 f'{anchored_similarity:.3f} is below {MIN_SIMILARITY:.2f}')
            evidence = dict(string_anchor=[text.decode('latin-1') for text in texts],
                            tied=[scored[0][1], runner], tied_similarity=round(best, 4))
        try:
            return self._contract(address, candidate, 'sibling-shape', evidence, exclude)
        except ValueError as error:
            raise ShapeRefusal(str(error), best=candidate) from error

    def call_site_candidates(self, address):
        """{target callee: [reference callers]} at the paired calls of shape-matched callers,
        and why each other reference caller names none."""
        found, reasons = {}, []
        callers = [caller for caller in self.reference.callers(address) if caller != address]
        if len(callers) > MAX_CALLERS:
            return found, [f'{len(callers)} reference callers (at most {MAX_CALLERS} are matched)']
        for caller in callers:
            try:
                parent = self.match_shape(caller, exclude=address)
            except ValueError as error:
                reasons.append(f'caller {caller:#x}: {error}')
                continue
            named = [other for callee, other, _ in parent.call_pairs if callee == address]
            if not named:
                reasons.append(f'caller {caller:#x} matches {parent.candidate:#x} but pairs no call to it')
            for other in named:
                found.setdefault(other, []).append(caller)
        if not callers:
            reasons.append('the reference function has no direct caller')
        return found, reasons

    def setting_switch(self, address, candidate):
        """Evidence that a leaf call-site candidate returns the reference switch's settings, or None.

        Both are 1-based leaf switches whose arms load setting IDs. By setting name, the
        candidate's default is the reference's and its cases start with the reference's cases
        in order; a candidate may add cases after them (a body with more buttons)."""
        from . import menu_data
        from .corpus import Corpus
        left = leaf_switch_constants(self.reference, address)
        right = leaf_switch_constants(self.target, candidate)
        if left is None or right is None:
            return None
        names = []
        for body, values in ((self.reference, left), (self.target, right)):
            by_value = {value: name for name, value in menu_data.setting_names(Corpus(body.id)).items()}
            named = [by_value.get(value) for value in values]
            if None in named:
                return None
            names.append(named)
        reference, target = names
        if len(target) < len(reference) or target[:len(reference)] != reference:
            return None
        return dict(reference_settings=reference, target_settings=target)

    def match(self, address):
        """The contract-passing target function for a reference function, by either route."""
        if address in self._matches:
            found = self._matches[address]
            if isinstance(found, ValueError):
                raise found
            return found
        try:
            found = self._match(address)
        except ValueError as error:
            self._matches[address] = error
            raise
        self._matches[address] = found
        return found

    def _match(self, address):
        try:
            found = self.match_shape(address)
        except ValueError as error:
            shape_error = error
            found = None
        sites, site_reasons = self.call_site_candidates(address)
        if found is not None:
            others = sorted(set(sites) - {found.candidate})
            if others:
                raise ValueError(f'shape match {found.candidate:#x} but matched callers call '
                                 + ', '.join(f'{other:#x}' for other in others))
            found.evidence['callers_matched'] = sum(len(v) for v in sites.values())
            return found
        best = getattr(shape_error, 'best', None)
        if best is not None:
            others = sorted(set(sites) - {best})
            if others:
                raise ValueError(f'{shape_error}; matched callers call '
                                 + ', '.join(f'{other:#x}' for other in others))
            raise shape_error
        if not sites:
            raise ValueError(f'{shape_error}; no call-site candidate: ' + '; '.join(site_reasons))
        calls = len(self.reference.shape(address)['calls'])
        settings = None
        if calls < MIN_CALL_SITE_CALLS and len(sites) == 1:
            settings = self.setting_switch(address, next(iter(sites)))
        if calls < MIN_CALL_SITE_CALLS and settings is None:
            raise ValueError(f'{shape_error}; a call-site candidate needs at least {MIN_CALL_SITE_CALLS} '
                             f'reference calls to corroborate it, the reference makes {calls}')
        if len(sites) > 1:
            raise ValueError(f'{shape_error}; matched callers call different functions: '
                             + ', '.join(f'{other:#x}' for other in sorted(sites)))
        (candidate, parents), = sites.items()
        if candidate not in self.target.functions:
            raise ValueError(f'{shape_error}; call-site candidate {candidate:#x} is not a function entry '
                             f'in the {self.target.id} bounds')
        ratio = self.masked_similarity(address, candidate)
        if settings is not None:
            # A leaf setting switch is corroborated by the settings its arms return, not by its
            # shape: a body with more Fn buttons has more cases (X-T20 7, X-H1 13).
            found = self._contract(address, candidate, 'sibling-call-site',
                                   dict(callers_matched=len(parents),
                                        matched_callers=[f'{p:#x}' for p in sorted(parents)],
                                        setting_switch=settings, masked_similarity=round(ratio, 4)))
            found.evidence['shape_refusal'] = str(shape_error)
            return found
        if ratio < MIN_CALL_SITE_SIMILARITY:
            raise ValueError(f'{shape_error}; call-site candidate {candidate:#x} has masked similarity '
                             f'{ratio:.3f}, below {MIN_CALL_SITE_SIMILARITY:.2f}')
        try:
            found = self._contract(address, candidate, 'sibling-call-site',
                                   dict(callers_matched=len(parents),
                                        matched_callers=[f'{p:#x}' for p in sorted(parents)]))
        except ValueError as error:
            raise ValueError(f'{shape_error}; call site: {error}') from error
        found.evidence['shape_refusal'] = str(shape_error)
        return found


class Sibling(ShapeMatcher):
    """Locates names on a target body from one reviewed sibling."""

    def __init__(self, reference, target):
        super().__init__(reference, target)
        self.declared = reviewed_symbols(self.reference.id)

    def locate_function(self, name, address):
        from . import reviewed_address
        pinned = reviewed_address.sibling_pin(self.target.id, name)
        try:
            found = self.match(address)
        except ValueError:
            if pinned is None or pinned['unit'] != self.target.unit or pinned['address'] not in self.target.functions:
                raise
            return dict(address=pinned['address'], unit=self.target.unit, kind='function', grade='sibling-call-site',
                        reference_firmware=self.reference.id, reference_address=address, locator=self.locator,
                        evidence=dict(method=pinned['method']))
        if pinned is not None and found.candidate != pinned['address']:
            raise ValueError(f'the reviewed address {pinned["address"]:#x} differs from the contract match '
                             f'{found.candidate:#x}')
        return dict(address=found.candidate, unit=self.target.unit, kind='function', grade=found.grade,
                    reference_firmware=self.reference.id, reference_address=address,
                    locator=self.locator, evidence=found.evidence)

    def locate_data(self, name, address):
        """The data address every matched reference witness agrees on."""
        reference = self.reference
        rows = reference.materializations
        lo = bisect_left(rows, (address - FIELD_LIMIT + 1,))
        hi = bisect_right(rows, (address, float('inf'), float('inf')))
        witnesses = []
        for value, function, n in rows[lo:hi]:
            item = reference.shape(function)['data'][n]
            if value == address:
                witnesses.append((function, item, 0))
            elif item['field'] is not None and value + item['field']['displacement'] == address:
                witnesses.append((function, item, item['field']['displacement']))
        if not witnesses:
            raise ValueError(f'no bounded {reference.id} code materializes {address:#x} or a field base of it')
        functions = sorted({w[0] for w in witnesses})
        if len(functions) > MAX_WITNESSES:
            # A widely shared object (the X-T20 ui_info has 4074 witnesses) is compared through the
            # witnesses the reviewed sibling names; every one that matches must still agree.
            named = set(self.declared.values())
            functions = [function for function in functions if function in named]
            if not functions or len(functions) > MAX_WITNESSES:
                raise ValueError(f'{len({w[0] for w in witnesses})} reference functions materialize {address:#x}, '
                                 f'{len(functions)} of them named; at most {MAX_WITNESSES} are compared')
            witnesses = [w for w in witnesses if w[0] in named]
        agreed, refusals, evidence = {}, [], []
        for function, item, offset in witnesses:
            try:
                found = self.match(function)
            except ValueError as error:
                refusals.append(f'{function:#x}: {error}')
                continue
            paired = [other for left, other in found.data_pairs if left is item]
            if not paired:
                refusals.append(f'{function:#x}: the materialization at '
                                f'{reference.shape(function)["sites"][item["sites"][0]]:#x} has no pair')
                continue
            other = paired[0]
            if offset:
                field = other['field']
                if field is None or field['form'] != item['field']['form']:
                    refusals.append(f'{function:#x}: the target base {other["value"]:#x} has no alike field access')
                    continue
                value = other['value'] + field['displacement']
            else:
                value = other['value']
            site = self.target.shape(found.candidate)['sites'][other['sites'][0]]
            agreed.setdefault(value, []).append(function)
            evidence.append(dict(reference_function=function, target_function=found.candidate,
                                 reference_site=reference.shape(function)['sites'][item['sites'][0]],
                                 target_site=site, reference_offset=offset,
                                 target_offset=value - other['value']))
        if not agreed:
            raise ValueError('no witness function passes the contract: ' + '; '.join(refusals))
        if len(agreed) > 1:
            raise ValueError('matched witnesses disagree: ' + ', '.join(
                f'{value:#x} ({", ".join(f"{f:#x}" for f in sorted(set(fs)))})'
                for value, fs in sorted(agreed.items())))
        (value, _), = agreed.items()
        return dict(address=value, unit=self.target.unit, kind='data', grade=DATA_GRADE,
                    reference_firmware=reference.id, reference_address=address, locator=self.locator,
                    evidence=dict(witnesses=evidence, refused_witnesses=len(refusals)))

    @cached_property
    def tables(self):
        from . import xp4_menu_tables
        from .corpus import Corpus
        if self.processor == PROCESSOR:
            return xp4_menu_tables.Tables(Corpus(self.reference.id), Corpus(self.target.id))
        # X-Processor Pro bodies differ in header layout (the X-T2 4.41's 28 bytes, the X-H1
        # 2.15's 32): each reads its tables through its reviewed menu_layout.table_header. A
        # body without one (X100F 2.12, X-E3 1.32) has no table path; its names go by code.
        layouts = []
        for body in (self.reference, self.target):
            path = TARGETS / f'{body.id}.json'
            header = json.loads(path.read_text()).get('menu_layout', {}).get('table_header') if path.exists() else None
            if header is None:
                return None
            layouts.append(xp4_menu_tables.declared_header(header))
        return xp4_menu_tables.Tables(Corpus(self.reference.id), Corpus(self.target.id), tuple(layouts))

    def locate_table(self, name, address):
        """A reference menu table header, row list or resource list by table name, or None."""
        from . import xp4_menu_tables
        if self.tables is None or not self.tables.is_table_object(address):
            return None
        value, evidence = self.tables.locate(address)
        return dict(address=value, unit=self.target.unit, kind='data', grade=DATA_GRADE,
                    reference_firmware=self.reference.id, reference_address=address,
                    locator=xp4_menu_tables.LOCATOR if self.processor == PROCESSOR else XPP_TABLE_LOCATOR,
                    evidence=evidence)

    def locate(self, name):
        """The located row of one declared name; a menu table object must also agree with code."""
        if name not in self.declared:
            raise ValueError(f'{self.reference.id} does not declare {name}')
        address = self.declared[name]
        if address in self.reference.functions:
            return self.locate_function(name, address)
        table = self.locate_table(name, address)
        if table is None:
            return self.locate_data(name, address)
        try:
            witnessed = self.locate_data(name, address)
        except ValueError:
            return table
        if witnessed['address'] != table['address']:
            raise ValueError(f'table name gives {table["address"]:#x} but code witnesses give '
                             f'{witnessed["address"]:#x}')
        return table


def locate(target, names, references=None, *, siblings=None):
    """Rows for the names reviewed siblings declare; every other name stays unresolved.

    A name declared by several siblings must locate to one address on every
    sibling that locates it.
    """
    siblings = siblings or {}
    references = reviewed_siblings(target) if references is None else references
    for reference in references:
        if reference != target and reference not in siblings:
            siblings[reference] = Sibling(reference, target)
    symbols, unresolved = {}, {}
    for name in sorted(set(names)):
        rows, reasons = [], []
        for reference in references:
            if reference == target:
                continue
            sibling = siblings[reference]
            if name not in sibling.declared:
                continue
            try:
                rows.append(sibling.locate(name))
            except ValueError as error:
                reasons.append(f'{reference}: {error}')
        addresses = {row['address'] for row in rows}
        if len(addresses) > 1:
            unresolved[name] = 'reviewed siblings locate different addresses: ' + ', '.join(
                f"{row['reference_firmware']} {row['address']:#x}" for row in rows)
        elif rows:
            symbols[name] = rows[0]
        elif reasons:
            unresolved[name] = '; '.join(reasons)
        else:
            unresolved[name] = f'no reviewed {processor_of(target)} sibling declares this name'
    for name, reason in renumbering_conflicts(symbols).items():
        del symbols[name]
        unresolved[name] = reason
    by_address = {}
    for name, row in symbols.items():
        by_address.setdefault((row['unit'], row['address']), []).append(name)
    for (_, address), shared in by_address.items():
        if len({symbols[name]['reference_address'] for name in shared}) > 1:
            for name in shared:
                del symbols[name]
                unresolved[name] = (f'{address:#x} is located for ' + ', '.join(sorted(shared))
                                    + '; one address cannot be several reference objects')
    return dict(symbols=symbols, unresolved=unresolved)


def published_row(row):
    """The mod-symbol row of a located value, with compact evidence."""
    result = {key: row[key] for key in ('address', 'unit', 'kind', 'grade', 'reference_firmware',
                                        'reference_address', 'locator')}
    evidence = row.get('evidence', {})
    if row['kind'] == 'function':
        result['evidence'] = {key: evidence[key] for key in (
            'similarity', 'calls', 'calls_in_order', 'callers', 'callers_alike', 'literals',
            'literals_paired', 'string_anchor', 'exact_shape', 'renumbered', 'method') if key in evidence}
    elif 'witnesses' in evidence:
        result['evidence'] = dict(witnesses=[
            dict(reference_function=w['reference_function'], target_function=w['target_function'],
                 reference_offset=w['reference_offset'], target_offset=w['target_offset'])
            for w in evidence['witnesses']])
    else:
        result['evidence'] = evidence
    return result


def publish(entry, located):
    """Merge sibling rows into the body's located symbol document."""
    from ..mod_target import decomp_tools, publish_named_symbols
    mod, _, _, _ = decomp_tools()
    stock = mod.build.read_symbols('app')
    named = sorted(set(located['symbols']) | set(located['unresolved']))
    shared = [name for name in named if name in stock]
    if shared:
        raise ValueError('X70 names publish through mod_target.symbols, not a sibling: ' + ', '.join(shared))
    rows = dict(symbols={name: published_row(row) for name, row in located['symbols'].items()},
                unresolved={name: UNRESOLVED_PREFIX + reason for name, reason in located['unresolved'].items()})
    return publish_named_symbols(entry, named, rows)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('firmware', help='Target X-Processor 4 or X-Processor Pro firmware id')
    parser.add_argument('names', nargs='+', help='Stock names a reviewed sibling declares')
    parser.add_argument('--reference', action='append', choices=REVIEWED_SIBLINGS + xpp_siblings()[1],
                        help='Reviewed sibling to locate from (default: every reviewed sibling)')
    parser.add_argument('--publish', action='store_true',
                        help="Merge the result into the body's located symbol document")
    args = parser.parse_args(argv)
    references = tuple(args.reference or reviewed_siblings(args.firmware))
    located = locate(args.firmware, args.names, references)
    print(json.dumps(located, indent=2))
    if args.publish:
        print(json.dumps(publish(registry.load(args.firmware), located)))
    return 0 if located['symbols'] else 1


if __name__ == '__main__':
    sys.exit(main())
