"""Locate reviewed X-Processor 4 and X-Processor Pro names that live outside `main`, such as an
overlay arena or the kernel.

The sibling locator (`xp4_sibling_symbols`) matches `main` code. A reviewed
sibling declares overlay-resident names at plain addresses because its target
links `main` only, so those names carry no unit. This companion gives each
one its reference unit, pairs that unit with one target unit, and applies the
same sibling contract between the two units:

- units: the reference unit is the one registered non-main unit whose
  executable section holds the address. The target unit maps the same
  load-map unit: both bodies' `update-load-map.json` rows have one id and
  role, and each registry unit's single section starts at its row's address
  and holds exactly its row's decoded size. No unit name is assumed.
- function: a reviewed function entry passes the sibling contract (shape or
  call site, callees, callers, data) inside the paired units. X-T4 2.12's
  icon getters are X-T3 5.11's exact twins with one renumbered id (the main
  icon table's last id, 0xff000cdb on X-T3 and 0xff000e83 on X-T4).
- site: a reviewed address inside a function (a guard compare, a return
  address) is located when its function passes the contract and the site,
  the word after it and `SITE_CONTEXT` words on each side align one to one in
  the masked alignment. Context words must be equal; a site word may differ
  only in a data-processing immediate (a stock id bound such as `cmp r4,
  #0x1140` that grew on the target), and the row records each such word.
  The site is the paired word. Kind `code`.
- register bound: where those words do not pair one to one, a site that is
  an unsigned id bound `cmp rN, #K`, read by the words after it on hs or lo,
  is located when the target loads its bound into a register instead: between
  the aligned context words it holds exactly `movw rT, #K'; cmp rN, rT` and the
  same words on hi or lo-or-same (x >= K becomes x > K'). The site is the
  target `cmp`. Context words must be equal or differ only in a data-processing
  immediate; the row records both bounds and each such word (X-T4 2.12 bounds
  its text ids with `movw r3, #0xe47` where X-T3 5.11 has `cmp r4, #0x1140`).
- rewritten bound: where the target also rewrote the code around such a site
  (X-T4 2.12 tests the other flags first and folds the id bound into the
  result with `movhi`/`andls`), the site is read from the target's own code.
  Its anchor is the nearest reference word before the site that the alignment
  pairs, with no branch between the anchor and the site. From the anchor's
  target partner to the next branch (at most `REWRITE_BLOCK` words), the
  target block must hold exactly one `movw rT, #K'; cmp rN, rT` on the site's
  register, read by the next word on hi or ls. The site is that `cmp`. The row
  records the anchor, both bounds and every further `cmp rN, rT` in the block
  (X-T4 compares the id again there).
- substituted call: a site may also lie in a function whose contract fails
  only because the target calls, at one paired call (`SUBSTITUTED_CALLS`),
  the match of another callee of the same reference function instead of the
  reference callee's own match, which the target function no longer calls.
  Both callees' matches pass the contract, every other check passes with that
  call counted as not alike, and the call lies outside the site's words and
  context. The row records the call (`substituted_calls`, function grade
  `sibling-substituted-call`); function rows never take this route. X-T4 2.12
  0x397bc88 calls `uilib_text_box_width` where X-T3 5.11 0x33b39b0 calls
  0x36d0d7c and scales its answer, far from the icon id bound 0x397bd54.
- veneer: a reviewed `ldr pc, [pc, #-4]` veneer that the shape route cannot
  tell from its identical siblings is located by its destination: that
  function (in the unit or in `main`) passes the contract, and exactly one
  veneer in each unit jumps to the function and to its match.
- data: the sibling data route over the paired units' code; its unit is the
  target unit when the address lies in it, otherwise `main`. A word no code
  materializes is located as a slot when it holds a function address: the
  function passes the contract, and the reference and target units each hold
  exactly one word equal to the function and to its match.

- main sites: a reviewed address inside a `main` function that is not its entry
  (a return address, a call) takes the same site route between the two
  bodies' `main` units (`MainSites`); `main` functions and data stay with
  `xp4_sibling_symbols`.

A reviewed name whose last `_<hex>` part spells its own reference address is
published under a body-neutral name that says which body the address belongs
to: `uilib_text_is_id_33b11b4` from X-T3 5.11 becomes
`uilib_text_is_id_xt3_511_33b11b4`, the site that corresponds to X-T3 5.11's
0x33b11b4 on any body. The row keeps `reference_name`.

Rows and refusals publish into the body's mod-symbol fact like the base
locator's; rows carry `reference_unit`, which the mod-symbol loader checks.
A located X70 name is not published: it binds through its X70 reference.
Static inspection only; nothing here executes firmware.
"""
import argparse
from bisect import bisect_right
from functools import cached_property
import json
import re
import sys

import numpy as np

from tools import firmware_registry as registry
from . import xp4_sibling_symbols as siblings

LOCATOR = 'xp4_sibling_units'
# Refusals share the sibling prefix, so an X70 location run keeps them (mod_target.retain_sibling_symbols).
UNRESOLVED_PREFIX = siblings.UNRESOLVED_PREFIX + 'unit '
SITE_KIND = 'code'
SITE_GRADE = 'sibling-site'
SITE_WORDS = 2
SITE_CONTEXT = 2
VENEER = 0xE51FF004  # ldr pc, [pc, #-4]; the next word is the destination
VENEER_GRADE = 'sibling-veneer'
SLOT_GRADE = 'sibling-slot'
# A site's function may differ from its reference by at most this many substituted calls.
SUBSTITUTED_CALLS = 1
SUBSTITUTED_GRADE = 'sibling-substituted-call'


def _load_map(entry):
    path = entry['_dir'] / 'update-load-map.json'
    document = json.loads(path.read_text())
    if document.get('firmware_sha256') != entry['source']['sha256']:
        raise ValueError(f'{path}: load map belongs to other bytes')
    return document['facts']['load_map']['value']['units']


def unit_extent(entry, unit):
    """(base, size) of a non-main unit's one executable section."""
    sections = [(base, len(data)) for base, data in registry.regions(entry, unit)]
    if len(sections) != 1:
        raise ValueError(f'{entry["id"]}:{unit} maps {len(sections)} executable sections, not one')
    return sections[0]


def load_map_row(entry, unit):
    """The update load-map unit a registered unit maps, or None."""
    base, size = unit_extent(entry, unit)
    rows = [row for row in _load_map(entry)
            if row.get('address') == base and (row.get('source') or {}).get('decoded_size') == size]
    if len(rows) > 1:
        raise ValueError(f'{entry["id"]}:{unit} matches {len(rows)} load-map units')
    return rows[0] if rows else None


def non_main_units(entry):
    return [unit for unit in registry.unit_names(entry) if unit != 'main']


def reference_unit(entry, address):
    """The one non-main unit whose executable section holds an address, or None."""
    found = [unit for unit in non_main_units(entry)
             if any(base <= address < base + len(data) for base, data in registry.regions(entry, unit))]
    if len(found) > 1:
        raise ValueError(f'{entry["id"]}: {address:#x} lies in several units: {", ".join(found)}')
    return found[0] if found else None


def paired_unit(reference, unit, target):
    """The target unit that maps the reference unit's load-map unit (same id and role)."""
    row = load_map_row(reference, unit)
    if row is None:
        raise ValueError(f'{reference["id"]}:{unit} maps no update load-map unit')
    found = []
    for other in non_main_units(target):
        try:
            candidate = load_map_row(target, other)
        except ValueError:
            continue
        if candidate is not None and (candidate['id'], candidate.get('role')) == (row['id'], row.get('role')):
            found.append(other)
    if len(found) != 1:
        raise ValueError(f'{len(found)} {target["id"]} units map load-map unit {row["id"]} '
                         f'({row.get("role")}) of {reference["id"]}:{unit}')
    return found[0]


# The conditions of an unsigned bound once it moves into a register: hs (x >= K) becomes hi (x > K'),
# lo becomes ls.
BOUND_CONDITIONS = {0x2: 0x8, 0x3: 0x9}
ALWAYS = 0xE
REWRITE_BLOCK = 12


def is_branch(word):
    """A32 b, bl, bx or blx (register), or a load or pop into pc: the end of a straight-line block."""
    if word >> 28 == 0xF:
        return (word & 0x0E000000) == 0x0A000000
    if (word & 0x0E000000) == 0x0A000000 or (word & 0x0FFFFFD0) == 0x012FFF10:
        return True
    load_pc = (word & 0x0C100000) == 0x04100000 and (word >> 12) & 0xF == 15
    pop_pc = (word & 0x0E100000) == 0x08100000 and word & 0x8000
    return bool(load_pc or pop_pc)


def compare_immediate(word):
    """(Rn, immediate) of an unconditional A32 `cmp rn, #imm`, else None."""
    if word >> 28 != ALWAYS or word & 0x0FF0F000 != 0x03500000:
        return None
    rotate, imm8 = 2 * ((word >> 8) & 0xF), word & 0xFF
    return (word >> 16) & 0xF, ((imm8 >> rotate) | (imm8 << (32 - rotate))) & 0xFFFFFFFF if rotate else imm8


def compare_register(word):
    """(Rn, Rm) of an unconditional A32 `cmp rn, rm` without a shift, else None."""
    if word >> 28 != ALWAYS or word & 0x0FF0FFF0 != 0x01500000:
        return None
    return (word >> 16) & 0xF, word & 0xF


def move_wide(word):
    """(Rd, immediate) of an unconditional A32 `movw rd, #imm16`, else None."""
    if word >> 28 != ALWAYS or word & 0x0FF00000 != 0x03000000:
        return None
    return (word >> 12) & 0xF, ((word >> 4) & 0xF000) | (word & 0xFFF)


def immediate_only(left, right):
    """Two data-processing immediate words that differ only in their 12-bit immediate."""
    return all(word & 0x0E000000 == 0x02000000 and word >> 28 != 0xF for word in (left, right)) \
        and (left ^ right) & ~0xFFF == 0


def neutral_name(name, reference_id, address):
    """A body-neutral name for a reviewed name that spells its own address, else the name."""
    match = re.fullmatch(r'(\w+?)_([0-9a-f]{4,8})', name)
    if match is None or int(match.group(2), 16) != address:
        return name
    return f'{match.group(1)}_{reference_id.replace("-", "_")}_{match.group(2)}'


class UnitSibling(siblings.Sibling):
    """The sibling contract between one reference unit and its paired target unit."""

    def __init__(self, reference, target):
        super().__init__(reference, target)
        if 'main' in (self.reference.unit, self.target.unit):
            raise ValueError('a unit sibling pairs two non-main units; main is xp4_sibling_symbols')
        self.target_extent = unit_extent(self.target.entry, self.target.unit)
        self._index_spans()

    def _index_spans(self):
        spans = sorted((start, end, entry) for entry, ranges in self.reference.functions.items()
                       for start, end in ranges)
        self._spans, self._starts = spans, [span[0] for span in spans]

    def row(self, located, name):
        located.update(reference_unit=self.reference.unit, locator=LOCATOR)
        return located

    def containing(self, address):
        """The one reference function whose body ranges hold an address, or None."""
        hits = {entry for start, end, entry in self._spans[:bisect_right(self._starts, address)]
                if start <= address < end}
        if len(hits) > 1:
            raise ValueError(f'{address:#x} lies in several {self.reference.id} functions: '
                             + ', '.join(f'{entry:#x}' for entry in sorted(hits)))
        return next(iter(hits), None)

    def data_unit(self, address):
        base, size = self.target_extent
        return self.target.unit if base <= address < base + size else 'main'

    def site_match(self, function):
        """The match a site's function gives: the sibling contract, else the substituted-call route."""
        try:
            return self.match(function)
        except ValueError:
            found = self.substituted_match(function)
            if found is None:
                raise
            return found

    def substituted_match(self, function):
        """The function's unique best shape candidate, matched but for substituted calls.

        None where the candidate's contract fails for any other reason than a
        paired call whose target callee another reference callee's alike call
        already maps; ValueError where such calls exist but the route refuses.
        """
        try:
            self.match_shape(function)
        except siblings.ShapeRefusal as refusal:
            candidate = refusal.best
        except ValueError:
            return None
        else:
            return None     # the shape match passes; the callers' call sites refuse it
        if candidate is None:
            return None
        left, right = self.reference.shape(function), self.target.shape(candidate)
        alignment = siblings.Alignment(left['masked'], right['masked'])
        pairs = self._call_pairs(function, candidate, alignment)
        alike = {}
        for callee, other, agrees in pairs:
            if agrees:
                alike.setdefault(other, set()).add(callee)
        substituted = sorted({(callee, other) for callee, other, agrees in pairs
                              if not agrees and other in alike and alike[other] != {callee}})
        if not substituted:
            return None
        count = sum(1 for callee, other, _ in pairs if (callee, other) in substituted)
        if count > SUBSTITUTED_CALLS:
            raise ValueError(f'{count} paired calls are substituted, at most {SUBSTITUTED_CALLS}')
        target_callees = {callee for _, callee in right['calls']}
        calls = []
        for callee, other in substituted:
            if len(alike[other]) != 1:
                raise ValueError(f'target callee {other:#x} pairs alike with ' +
                                 ', '.join(f'{c:#x}' for c in sorted(alike[other])))
            (kept,) = alike[other]
            if any(agrees and c == callee for c, _, agrees in pairs):
                raise ValueError(f'reference callee {callee:#x} also pairs alike')
            if self._function_match(kept)[0] != other:
                raise ValueError(f'{other:#x} is not the match of reference callee {kept:#x}')
            own, _ = self._function_match(callee)
            if own == other or own in target_callees:
                raise ValueError(f'the target function calls {own:#x}, the match of {callee:#x}')
            sites = [n for n, c in left['calls'] if c == callee]
            paired = alignment.pairs(sites, [n for n, c in right['calls'] if c == other])
            calls.append(dict(reference_callee=callee, target_callee=other, reference_callee_match=own,
                              target_callee_reference=kept,
                              reference_sites=[left['sites'][n] for n in sites],
                              target_sites=[right['sites'][paired[n]] for n in sites if n in paired]))
        found = self._contract(function, candidate, SUBSTITUTED_GRADE, {}, substituted=set(substituted))
        others = sorted(set(self.call_site_candidates(function)[0]) - {candidate})
        if others:
            raise ValueError(f'substituted-call match {candidate:#x} but matched callers call '
                             + ', '.join(f'{other:#x}' for other in others))
        found.evidence['substituted_calls'] = calls
        return found

    def locate_site(self, name, address, function):
        found = self.site_match(function)
        left, right = self.reference.shape(function), self.target.shape(found.candidate)
        if address not in left['sites']:
            raise ValueError(f'site {address:#x} is not an instruction word of {function:#x}')
        i = left['sites'].index(address)
        window = list(range(i - SITE_CONTEXT, i + SITE_WORDS + SITE_CONTEXT))
        if window[0] < 0 or window[-1] >= len(left['sites']):
            raise ValueError(f'site {address:#x} has fewer than {SITE_CONTEXT} words of context in {function:#x}')
        near = [site for call in found.evidence.get('substituted_calls', ()) for site in call['reference_sites']
                if left['sites'][window[0]] <= site <= left['sites'][window[-1]]]
        if near:
            raise ValueError(f'substituted call {near[0]:#x} lies within the words around site {address:#x}')
        alignment = siblings.Alignment(left['masked'], right['masked'])
        call = None
        try:
            j, changed, bound, rewritten = self._window_site(left, right, i, window, alignment, address, function,
                                                             found.candidate)
        except ValueError as error:
            try:
                j, call = self.paired_call(left, right, i)
            except ValueError as again:
                raise ValueError(f'{error}; paired call: {again}') from error
            changed, bound, rewritten = [], None, None
        evidence = {key: found.evidence[key] for key in ('similarity', 'calls', 'calls_in_order', 'callers',
                                                         'callers_alike', 'literals', 'literals_paired',
                                                         'substituted_calls')
                    if key in found.evidence}
        evidence.update(function_grade=found.grade, reference_function=function, target_function=found.candidate)
        if bound:
            evidence['register_bound'] = bound
        if rewritten:
            evidence['rewritten_bound'] = rewritten
        if call:
            evidence['paired_call'] = call
        if changed:
            evidence['immediates'] = changed
        return self.row(dict(address=right['sites'][j], unit=self.target.unit, kind=SITE_KIND, grade=SITE_GRADE,
                             reference_firmware=self.reference.id, reference_address=address,
                             evidence=evidence), name)

    def _window_site(self, left, right, i, window, alignment, address, function, candidate):
        """(target index, changed words, bound, rewritten) of a site whose context words align."""
        paired = alignment.pairs(window, range(len(right['sites'])))
        bound = rewritten = None
        if len(paired) != len(window) or len({paired[k] - k for k in window}) != 1:
            try:
                j, bound, changed = self.register_bound(left, right, i, alignment)
            except ValueError as error:
                try:
                    j, rewritten = self.rewritten_bound(left, right, i, alignment)
                except ValueError as again:
                    raise ValueError(f'function {function:#x} matches {candidate:#x}, but the {len(window)} words '
                                     f'around site {address:#x} do not align one to one ({error}; rewritten: {again})') from error
                changed = []
            window = ()
        else:
            j = paired[i]
            changed = []
        for k in window:
            a, b = left['masked'][k], right['masked'][paired[k]]
            if a == siblings.POOL or b == siblings.POOL:
                raise ValueError(f'a literal pool word lies within {SITE_CONTEXT} words of site {address:#x}')
            if a == b:
                continue
            if not i <= k < i + SITE_WORDS or not immediate_only(a, b):
                raise ValueError(f'function {function:#x} matches {candidate:#x}, but word {k - i:+d} of '
                                 f'site {address:#x} differs ({left["raw"][k]:08x} and {right["raw"][paired[k]]:08x})')
            changed.append(dict(offset=4 * (k - i), reference_word=left['raw'][k], target_word=right['raw'][paired[k]]))
        for side, k in (((left, window[0]), (right, paired[window[0]])) if window else ()):
            if side['sites'][k + len(window) - 1] != side['sites'][k] + 4 * (len(window) - 1):
                raise ValueError(f'site {address:#x} and its context are not consecutive instructions')
        return j, changed, bound, rewritten

    def paired_call(self, left, right, i):
        """(target index, evidence) of a call site by its callee: the matched target function
        calls the callee's match as often as the reference calls the callee, the site takes the
        same ordinal, and the argument words back to the previous branch agree under masking.

        The words after the call may differ: they read the callee's result, whose consumers
        follow each body's own data layout.
        """
        lraw, rraw, lmask, rmask = left['raw'], right['raw'], left['masked'], right['masked']
        callees = dict(left['calls'])
        if i not in callees or lraw[i] >> 24 != 0xEB:
            raise ValueError('the site is not an unconditional `bl`')
        callee = callees[i]
        match, grade = self._function_match(callee)
        reference = [n for n, c in left['calls'] if c == callee]
        target = [n for n, c in right['calls'] if c == match]
        if len(reference) != len(target):
            raise ValueError(f'the reference calls {callee:#x} {len(reference)} times, the target calls its match '
                             f'{match:#x} {len(target)} times')
        ordinal = reference.index(i)
        j = target[ordinal]
        start = i
        while start > 0 and i - start < REWRITE_BLOCK and not is_branch(lraw[start - 1]):
            start -= 1
        count = i - start
        if not count:
            raise ValueError('no argument word precedes the call')
        bounded = start > 0 and is_branch(lraw[start - 1])
        if j < count or bounded and (j == count or not is_branch(rraw[j - count - 1])):
            raise ValueError(f'the target call does not follow a branch {count} words earlier')
        for n in range(1, count + 1):
            a, b = lmask[i - n], rmask[j - n]
            if a == siblings.POOL or b == siblings.POOL or a != b:
                raise ValueError(f'argument word {-n:+d} differs ({lraw[i - n]:08x} and {rraw[j - n]:08x})')
        for side, k in ((left, i), (right, j)):
            if side['sites'][k] - side['sites'][k - count] != 4 * count:
                raise ValueError('the call and its arguments are not consecutive instructions')
        return j, dict(reference_callee=callee, target_callee=match, callee_grade=grade, ordinal=ordinal,
                       calls=len(reference), argument_words=count)

    def register_bound(self, left, right, i, alignment):
        """(target index of the `cmp`, bound evidence, changed context words) where the target loads
        the reference site's immediate bound into a register; ValueError otherwise."""
        lraw, rraw, lmask, rmask = left['raw'], right['raw'], left['masked'], right['masked']
        compare = compare_immediate(lraw[i])
        if compare is None:
            raise ValueError('the site is not a `cmp rn, #imm`')
        rn, limit = compare
        reads = 0
        while i + 1 + reads < len(lraw) and lraw[i + 1 + reads] >> 28 in BOUND_CONDITIONS:
            reads += 1
        if not reads:
            raise ValueError('no word after the site reads its compare on hs or lo')
        before = list(range(i - SITE_CONTEXT, i))
        after = list(range(i + 1 + reads, i + 1 + reads + SITE_CONTEXT))
        if before[0] < 0 or after[-1] >= len(lraw):
            raise ValueError(f'fewer than {SITE_CONTEXT} context words around the bound')
        paired = alignment.pairs(before + after, range(len(rraw)))
        start = paired.get(before[0])
        expected = {k: None if start is None else start + n for n, k in enumerate(before)}
        expected.update({k: None if start is None else start + SITE_CONTEXT + 2 + reads + n for n, k in enumerate(after)})
        if start is None or any(paired.get(k) != v for k, v in expected.items()):
            raise ValueError(f'the target does not hold exactly `movw; cmp` and {reads} words between the context words')
        j = start + SITE_CONTEXT + 1
        loaded, compared = move_wide(rraw[j - 1]), compare_register(rraw[j])
        if loaded is None or compared is None or loaded[0] == rn or compared != (rn, loaded[0]):
            raise ValueError(f'the target words are not `movw rT, #imm; cmp r{rn}, rT`')
        for n in range(1, reads + 1):
            a, b = lraw[i + n], rraw[j + n]
            if b >> 28 != BOUND_CONDITIONS[a >> 28] or (lmask[i + n] ^ rmask[j + n]) & 0x0FFFFFFF:
                raise ValueError(f'word {n:+d} of the bound reads it differently ({a:08x} and {b:08x})')
        changed = []
        for k in before + after:
            a, b = lmask[k], rmask[expected[k]]
            if a == siblings.POOL or b == siblings.POOL:
                raise ValueError(f'a literal pool word lies within {SITE_CONTEXT} words of the bound')
            if a != b and not immediate_only(a, b):
                raise ValueError(f'context word {k - i:+d} differs ({lraw[k]:08x} and {rraw[expected[k]]:08x})')
            if a != b:
                changed.append(dict(offset=4 * (k - i), reference_word=lraw[k], target_word=rraw[expected[k]]))
        for side, lo, count in ((left, before[0], len(before) + 1 + reads + len(after)),
                                (right, start, len(before) + 2 + reads + len(after))):
            if side['sites'][lo + count - 1] != side['sites'][lo] + 4 * (count - 1):
                raise ValueError('the bound and its context are not consecutive instructions')
        bound = dict(reference_word=lraw[i], reference_bound=limit, target_words=[rraw[j - 1], rraw[j]],
                     target_bound=loaded[1], reads=reads)
        return j, bound, changed

    def rewritten_bound(self, left, right, i, alignment):
        """(target index of the `cmp`, evidence) for a site whose bound the target rewrote around:
        the one `movw rT, #K'; cmp rN, rT` in the target block after the site's anchor."""
        lraw, rraw = left['raw'], right['raw']
        compare = compare_immediate(lraw[i])
        if compare is None:
            raise ValueError('the site is not a `cmp rn, #imm`')
        rn, limit = compare
        if i + 1 >= len(lraw) or lraw[i + 1] >> 28 not in BOUND_CONDITIONS:
            raise ValueError('the word after the site does not read it on hs or lo')
        back = list(range(max(0, i - SITE_CONTEXT - 1), i))
        paired = alignment.pairs(back, range(len(rraw)))
        anchors = [k for k in back if k in paired]
        if not anchors:
            raise ValueError('no reference word before the site aligns')
        anchor = anchors[-1]
        if any(is_branch(lraw[k]) for k in range(anchor + 1, i)):
            raise ValueError('a branch lies between the anchor and the site')
        start = paired[anchor] + 1
        end = start
        while end < len(rraw) and end - start < REWRITE_BLOCK and not is_branch(rraw[end]):
            end += 1
        if right['sites'][end - 1] - right['sites'][start] != 4 * (end - 1 - start):
            raise ValueError('the target block is not consecutive instructions')
        pairs = []
        for j in range(start + 1, end):
            loaded, compared = move_wide(rraw[j - 1]), compare_register(rraw[j])
            if loaded and compared and compared == (rn, loaded[0]) and loaded[0] != rn:
                pairs.append((j, loaded))
        if len(pairs) != 1:
            raise ValueError(f'the target block after the anchor holds {len(pairs)} `movw rT, #imm; cmp r{rn}, rT` pairs, '
                             f'one required')
        (j, (rt, target_bound)), = pairs
        if j + 1 >= end or rraw[j + 1] >> 28 not in BOUND_CONDITIONS.values():
            raise ValueError('the word after the target compare does not read it on hi or ls')
        further = [right['sites'][k] for k in range(j + 1, end) if compare_register(rraw[k]) == (rn, rt)]
        return j, dict(reference_word=lraw[i], reference_bound=limit, target_words=[rraw[j - 1], rraw[j]],
                       target_bound=target_bound, anchor=dict(reference=left['sites'][anchor],
                                                              target=right['sites'][paired[anchor]]),
                       block=[right['sites'][start], right['sites'][end - 1]], further_compares=further)

    @cached_property
    def main_sibling(self):
        """The base sibling between the two bodies' main units, for code that leaves the unit."""
        return siblings.Sibling(self.reference.id, self.target.id)

    def _function_match(self, address):
        """(target function, grade) of a reference function in the unit or in main."""
        if address in self.reference.functions:
            found = self.match(address)
        elif address in self.main_sibling.reference.functions:
            found = self.main_sibling.match(address)
        else:
            raise ValueError(f'{address:#x} is not a {self.reference.id} function entry')
        return found.candidate, found.grade

    @staticmethod
    def _words(body, value, veneer=False):
        """Aligned addresses in a body's unit holding `value` (after `ldr pc, [pc, #-4]` with `veneer`)."""
        found = []
        for base, data in registry.regions(body.entry, body.unit):
            words = np.frombuffer(data[:len(data) - len(data) % 4], dtype='<u4')
            hits = np.flatnonzero(words == value)
            found += [base + 4 * int(n) for n in hits if not veneer or (n and words[n - 1] == VENEER)]
        return found

    def locate_veneer(self, name, address):
        """A reviewed veneer by the function it jumps to: that function passes the contract,
        and one veneer in each unit jumps to it."""
        word, target = (int.from_bytes(self.reference.read(address + k, 4), 'little') for k in (0, 4))
        if word != VENEER:
            raise ValueError(f'{address:#x} is not an `ldr pc, [pc, #-4]` veneer')
        reference = self._words(self.reference, target, veneer=True)
        if reference != [address + 4]:
            raise ValueError(f'{len(reference)} {self.reference.id} veneers jump to {target:#x}')
        candidate, grade = self._function_match(target)
        found = self._words(self.target, candidate, veneer=True)
        if len(found) != 1:
            raise ValueError(f'{len(found)} {self.target.id} veneers jump to {candidate:#x}, the match of {target:#x}')
        return self.row(dict(address=found[0] - 4, unit=self.target.unit, kind='function', grade=VENEER_GRADE,
                             reference_firmware=self.reference.id, reference_address=address,
                             evidence=dict(reference_callee=target, target_callee=candidate, callee_grade=grade)),
                        name)

    def locate_slot(self, name, address):
        """A reviewed word that holds a function address, by that function's match: the
        only such word in each unit."""
        value = int.from_bytes(self.reference.read_mapped(address, 4), 'little')
        reference = self._words(self.reference, value)
        if reference != [address]:
            raise ValueError(f'{len(reference)} words in {self.reference.id}:{self.reference.unit} hold {value:#x}')
        candidate, grade = self._function_match(value)
        found = self._words(self.target, candidate)
        if len(found) != 1:
            raise ValueError(f'{len(found)} words in {self.target.id}:{self.target.unit} hold {candidate:#x}, '
                             f'the match of {value:#x}')
        return self.row(dict(address=found[0], unit=self.data_unit(found[0]), kind='data', grade=SLOT_GRADE,
                             reference_firmware=self.reference.id, reference_address=address,
                             evidence=dict(reference_value=value, target_value=candidate, value_grade=grade)),
                        name)

    def locate(self, name):
        if name not in self.declared:
            raise ValueError(f'{self.reference.id} does not declare {name}')
        address = self.declared[name]
        if address in self.reference.functions:
            try:
                return self.row(self.locate_function(name, address), name)
            except ValueError as error:
                try:
                    return self.locate_veneer(name, address)
                except ValueError as veneer:
                    raise ValueError(f'{error}; veneer: {veneer}') from error
        function = self.containing(address)
        if function is not None:
            return self.locate_site(name, address, function)
        try:
            located = self.locate_data(name, address)
        except ValueError as error:
            try:
                return self.locate_slot(name, address)
            except ValueError as slot:
                raise ValueError(f'{error}; slot: {slot}') from error
        located['unit'] = self.data_unit(located['address'])
        return self.row(located, name)


class MainSites(UnitSibling):
    """The site route between two bodies' `main` units: a reviewed address inside a `main`
    function that is not its entry. Functions and data in `main` are xp4_sibling_symbols'."""

    def __init__(self, reference, target):
        siblings.Sibling.__init__(self, reference, target)
        if (self.reference.unit, self.target.unit) != ('main', 'main'):
            raise ValueError('main sites pair the two bodies\' main units')
        self.target_extent = None
        self._index_spans()

    def site_function(self, address):
        """The `main` function holding a non-entry address, else None."""
        if address in self.reference.functions:
            return None
        return self.containing(address)

    def locate(self, name):
        if name not in self.declared:
            raise ValueError(f'{self.reference.id} does not declare {name}')
        address = self.declared[name]
        function = self.site_function(address)
        if function is None:
            raise ValueError(f'{address:#x} is not a site inside a {self.reference.id} main function')
        return self.locate_site(name, address, function)


def main_sites(reference_id, target_id, cache=None):
    cache = {} if cache is None else cache
    key = reference_id, 'main', target_id, 'main'
    if key not in cache:
        cache[key] = MainSites(siblings.Body(reference_id), siblings.Body(target_id))
    return cache[key]


def unit_siblings(reference_id, target_id, cache=None):
    """{reference unit: UnitSibling} for every non-main reference unit with a paired target unit,
    and why each other unit has none."""
    cache = {} if cache is None else cache
    reference, target = registry.load(reference_id), registry.load(target_id)
    found, reasons = {}, {}
    for unit in non_main_units(reference):
        try:
            other = paired_unit(reference, unit, target)
        except ValueError as error:
            reasons[unit] = str(error)
            continue
        key = reference_id, unit, target_id, other
        if key not in cache:
            cache[key] = UnitSibling(siblings.Body(reference_id, unit), siblings.Body(target_id, other))
        found[unit] = cache[key]
    return found, reasons


def located_elsewhere(facts):
    """Names the body's mod-symbol fact binds through another locator.

    This locator's own rows live in the same fact; they are not `main` names,
    so a fresh run still offers their data words as candidates.
    """
    symbols = ((facts.get('mod_symbols') or {}).get('value') or {}).get('symbols', {})
    return {name for name, row in symbols.items() if not isinstance(row, dict) or row.get('locator') != LOCATOR}


def bound_elsewhere(name, located, references=siblings.REVIEWED_SIBLINGS):
    """Whether another locator binds a reviewed name, under the name or under the body-neutral name
    of any reviewed sibling that declares it (the X-T30 declares X-T3 names at its own addresses, so a
    run from it must not re-offer a site xp4_text_sites binds under the X-T3's neutral name)."""
    if name in located:
        return True
    return any(neutral_name(name, reference_id, siblings.reviewed_symbols(reference_id)[name]) in located
               for reference_id in references if name in siblings.reviewed_symbols(reference_id))


def candidate_names(reference_id, target_id, located_main=(), *, cache=None):
    """Reviewed names in a non-main reference unit, reviewed sites inside a `main` function
    (`MainSites`), plus reviewed data outside every unit that only non-main reference code
    materializes (main code would make it a main name)."""
    entry = registry.load(reference_id)
    declared = siblings.reviewed_symbols(reference_id)
    main = siblings.Body(reference_id)
    # A unit name another locator binds (xp4_text_sites corrects `uilib_text_id_bound_36cb0ac` from the
    # function start this locator gives to its compare) is published under its body-neutral name.
    in_units = {name for name, address in declared.items() if reference_unit(entry, address)
                and not bound_elsewhere(name, located_main)}
    pairs, _ = unit_siblings(reference_id, target_id, cache)
    sites = main_sites(reference_id, target_id, cache)
    data = set()
    for name, address in declared.items():
        if name in in_units or name in located_main or address in main.functions:
            continue
        if sites.site_function(address) is not None:
            data.add(name)
            continue
        if (any(_materialized(sibling.reference, address) for sibling in pairs.values())
                and not _materialized(main, address)):
            data.add(name)
    return sorted(in_units | data)


def _materialized(body, address):
    rows = body.materializations
    lo = bisect_right(rows, (address - siblings.FIELD_LIMIT, float('inf'), float('inf')))
    for value, function, n in rows[lo:]:
        if value > address:
            break
        item = body.shape(function)['data'][n]
        if value == address or (item['field'] is not None and value + item['field']['displacement'] == address):
            return True
    return False


def locate(target_id, names, references=None, *, cache=None):
    """Rows for reviewed names outside main; refusals keep their reasons.

    `references` defaults to the reviewed siblings of the target's processor.

    A name several references declare must locate to one address. Located
    rows must be distinct reference objects at distinct addresses.
    """
    cache = {} if cache is None else cache
    references = siblings.reviewed_siblings(target_id) if references is None else references
    symbols, unresolved = {}, {}
    for name in sorted(set(names)):
        rows, reasons = [], []
        for reference_id in references:
            if reference_id == target_id:
                continue
            declared = siblings.reviewed_symbols(reference_id)
            if name not in declared:
                continue
            address = declared[name]
            pairs, unpaired = unit_siblings(reference_id, target_id, cache)
            unit = reference_unit(registry.load(reference_id), address)
            sites = main_sites(reference_id, target_id, cache)
            if unit is not None:
                if unit not in pairs:
                    reasons.append(f'{reference_id}: {unpaired[unit]}')
                    continue
                selected = [pairs[unit]]
            elif sites.site_function(address) is not None:
                selected = [sites]
            else:
                selected = list(pairs.values())
            found, failed = [], []
            for sibling in selected:
                try:
                    found.append(sibling.locate(name))
                except ValueError as error:
                    failed.append(f'{reference_id}:{sibling.reference.unit}: {error}')
            if len({(row['unit'], row['address']) for row in found}) > 1:
                reasons.append(f'{reference_id}: units disagree: ' + ', '.join(
                    f"{row['reference_unit']} {row['address']:#x}" for row in found))
            elif found:
                rows.append(found[0])
            else:
                reasons.extend(failed or [f'{reference_id}: no paired non-main unit'])
        if len({(row['unit'], row['address']) for row in rows}) > 1:
            unresolved[name] = 'reviewed siblings locate different addresses: ' + ', '.join(
                f"{row['reference_firmware']} {row['address']:#x}" for row in rows)
        elif rows:
            symbols[name] = rows[0]
        else:
            unresolved[name] = '; '.join(reasons) or 'no reviewed X-Processor 4 sibling declares this name'
    for name, reason in siblings.renumbering_conflicts(symbols).items():
        del symbols[name]
        unresolved[name] = reason
    by_address = {}
    for name, row in symbols.items():
        by_address.setdefault((row['unit'], row['address']), []).append(name)
    for (_, address), shared in by_address.items():
        if len({(symbols[n]['reference_firmware'], symbols[n]['reference_address']) for n in shared}) > 1:
            for name in shared:
                del symbols[name]
                unresolved[name] = (f'{address:#x} is located for ' + ', '.join(sorted(shared))
                                    + '; one address cannot be several reference objects')
    return dict(symbols=symbols, unresolved=unresolved)


def published_row(name, row):
    """(published name, row) of one located value, with compact evidence."""
    result = siblings.published_row(row)
    result['reference_unit'] = row['reference_unit']
    if row['kind'] == SITE_KIND:
        result['evidence'] = row['evidence']
    published = neutral_name(name, row['reference_firmware'], row['reference_address'])
    if published != name:
        result['reference_name'] = name
    return published, result


def published_again_rows(published, row):
    """{name: row} for the further compares of a rewritten-bound site: the target compares the id
    with the same bound register again after the site (X-T4 2.12 0x3979520: `cmp r4, r3; cmpls r6,
    #4; bne`, after the site's `cmp r4, r3; movhi sl, #0; movls sl, #1`). A guard on the site alone
    leaves that compare refusing a mod id, so each is published as `<site>_again[N]` for its own
    guard."""
    further = row.get('evidence', {}).get('rewritten_bound', {}).get('further_compares', ())
    again = {}
    for index, address in enumerate(further):
        name = f'{published}_again' + (str(index + 1) if index else '')
        again[name] = dict(address=address, unit=row['unit'], kind=SITE_KIND, grade=row['grade'],
                           reference_firmware=row['reference_firmware'],
                           reference_address=row['reference_address'], reference_unit=row['reference_unit'],
                           locator=row['locator'], evidence=dict(again_of=published, site=row['address']))
        if 'reference_name' in row:
            again[name]['reference_name'] = row['reference_name']
    return again


def published_rows(symbols):
    """{published name: row} of located rows, with the `_again` sites of their further compares."""
    rows = dict(published_row(name, row) for name, row in symbols.items())
    for published, row in list(rows.items()):
        rows.update(published_again_rows(published, row))
    return rows


def published_refusal(name, reason, references=siblings.REVIEWED_SIBLINGS):
    declaring = [ref for ref in references if name in siblings.reviewed_symbols(ref)]
    published = neutral_name(name, declaring[0], siblings.reviewed_symbols(declaring[0])[name]) \
        if len(declaring) == 1 else name
    return published, UNRESOLVED_PREFIX + reason


def superseded_refusals(facts, references=siblings.REVIEWED_SIBLINGS):
    """This locator's refusals for names it no longer offers (`candidate_names`): another locator
    binds them, under the name or its body-neutral name."""
    elsewhere = located_elsewhere(facts)
    unresolved = ((facts.get('mod_symbols') or {}).get('value') or {}).get('unresolved', {})
    superseded = set()
    for name, reason in unresolved.items():
        if not str(reason).startswith(UNRESOLVED_PREFIX):
            continue
        neutral = {neutral_name(name, reference_id, siblings.reviewed_symbols(reference_id)[name])
                   for reference_id in references if name in siblings.reviewed_symbols(reference_id)}
        if name in elsewhere or neutral & elsewhere:
            superseded.add(name)
    return superseded


def publish(entry, located):
    """Merge the located rows and refusals into the body's mod-symbol fact, and drop this
    locator's refusals for names another locator now binds."""
    from ..mod_target import decomp_tools, located_symbol_path, publish_named_symbols
    mod, _, _, _ = decomp_tools()
    if siblings.processor_of(entry['id']) != siblings.PROCESSOR:
        raise ValueError(f"{entry['id']}: the link admits only main-unit X-Processor Pro sibling rows; "
                         'declare these as target stock addresses with their evidence')
    rows = published_rows(located['symbols'])
    refusals = dict(published_refusal(name, reason) for name, reason in located['unresolved'].items())
    stock = mod.build.read_symbols('app')
    shared = sorted(name for name in set(rows) | set(refusals) if name in stock)
    if shared:
        raise ValueError('X70 names publish through mod_target.symbols, not a sibling: ' + ', '.join(shared))
    facts = json.loads(located_symbol_path(entry).read_text())['facts']
    superseded = superseded_refusals(facts) - set(rows) - set(refusals)
    return publish_named_symbols(entry, set(rows) | set(refusals), dict(symbols=rows, unresolved=refusals),
                                 superseded=superseded)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('firmware', help='Target X-Processor 4 or X-Processor Pro firmware id')
    parser.add_argument('names', nargs='*', help='Reviewed names to locate')
    parser.add_argument('--all', action='store_true',
                        help='every reviewed name outside main that a non-main unit answers (see candidate_names)')
    parser.add_argument('--reference', action='append',
                        choices=siblings.REVIEWED_SIBLINGS + siblings.xpp_siblings()[1],
                        help="Reviewed sibling to locate from (default: every reviewed sibling of the target's processor)")
    parser.add_argument('--publish', action='store_true', help="Merge the result into the body's mod-symbol fact")
    args = parser.parse_args(argv)
    references = tuple(args.reference or siblings.reviewed_siblings(args.firmware))
    names, cache = list(args.names), {}
    if args.all:
        entry = registry.load(args.firmware)
        facts = json.loads((entry['_dir'] / 'facts.json').read_text())['facts']
        published = located_elsewhere(facts)
        for reference_id in references:
            if reference_id != args.firmware:
                names += candidate_names(reference_id, args.firmware, published, cache=cache)
    if not names:
        parser.error('name at least one reviewed name, or pass --all')
    located = locate(args.firmware, names, references, cache=cache)
    print(json.dumps(located, indent=2))
    if args.publish:
        # An X70 name binds through its X70 reference (mod_target.symbols), never as a sibling row,
        # so a located X70 name is reported here and left to that location run.
        from ..mod_target import decomp_tools
        stock = decomp_tools()[0].build.read_symbols('app')
        x70 = sorted(name for name in set(located['symbols']) | set(located['unresolved']) if name in stock)
        publishable = {key: {name: value for name, value in located[key].items() if name not in stock}
                       for key in ('symbols', 'unresolved')}
        print(json.dumps(dict(publish(registry.load(args.firmware), publishable), withheld_x70_names=x70)))
    return 0 if located['symbols'] else 1


if __name__ == '__main__':
    sys.exit(main())
