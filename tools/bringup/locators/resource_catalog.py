"""The selected language catalog cell, from its bounded record accessors.

The stock language catalog (`ov48b_resource_catalog`) is a pointer cell the
firmware fills with the selected language's table; ordinary caption records are
eight bytes, indexed by resource ID. Every accessor checks the ID against the
body's own caption domain right before it loads the cell, so the bound differs
between bodies (X70 1.10 MOVW 0xde6, X20 1.03 MOVW 0x7fd) and an exact
instruction witness pairs with the reference only where the bound agrees. An
accessor here is the predicated sequence

    CMP r0, BOUND (immediate, or a register just set by MOVW)
    MOVW{c} rA, CELL_LO; MOVT{c} rA, CELL_HI; LDR{c} rA, [rA]
    ADD{c} r0, rA, r0, LSL #3                      (c is LO or LS)

and its exclusive bound must equal the checked supplementary domain
(menu_supplementary_resources): the first supplementary ID, where ordinary
records end, or one past the last caption ID. Two functions must load the same
cell this way and no other cell may qualify.
"""
import hashlib

import numpy as np

from tools import firmware_registry as registry
from . import supplementary_resources


CONTRACTS = {'ov48b_resource_catalog'}
CONDITIONS = {0x3: 'lo', 0x9: 'ls'}


def _immediate16(word):
    return (word >> 4) & 0xf000 | word & 0xfff


def _rotated(word):
    rotate, value = (word >> 8) & 15, word & 0xff
    return (value >> (2 * rotate) | value << (32 - 2 * rotate)) & 0xffffffff


def _bound(words, n, condition):
    """Exclusive ID bound of the CMP that immediately precedes the MOVW at n."""
    if n < 1:
        return None
    compare = words[n - 1]
    if compare & 0xfff0f000 == 0xe3500000 and (compare >> 16) & 15 == 0:  # cmp r0, #imm
        limit = _rotated(compare)
    elif compare & 0xfff0fff0 == 0xe1500000 and (compare >> 16) & 15 == 0 and n >= 2:  # cmp r0, rB
        movw = words[n - 2]
        if movw & 0xfff00000 != 0xe3000000 or (movw >> 12) & 15 != compare & 15:
            return None
        limit = _immediate16(movw)
    else:
        return None
    return limit + (condition == 'ls')


def scan(regions):
    """Yield (site, cell, bound) for every accessor in [(base, bytes)]."""
    for base, data in regions:
        words = np.frombuffer(data, dtype='<u4', count=len(data) // 4)
        for n in np.flatnonzero((words & 0x0ff0ffff) == 0x00800180):  # ADD r0, rA, r0, LSL #3
            n = int(n)
            add = int(words[n])
            code = add >> 28
            if code not in CONDITIONS or n < 3:
                continue
            register = (add >> 16) & 15
            load, movt, movw = (int(words[n - k]) for k in (1, 2, 3))
            if (load != code << 28 | 0x05900000 | register << 16 | register << 12
                    or movt & 0xfff0f000 != code << 28 | 0x03400000 | register << 12
                    or movw & 0xfff0f000 != code << 28 | 0x03000000 | register << 12):
                continue
            bound = _bound([int(w) for w in words[max(0, n - 5):n - 2]], min(n - 3, 2), CONDITIONS[code])
            if bound is not None:
                yield base + n * 4, _immediate16(movt) << 16 | _immediate16(movw), bound


def select(rows, domain):
    """The one cell two functions load under the checked caption domain."""
    bounds = {domain['first_id'], domain['last_id'] + 1}
    cells = {}
    for row in rows:
        if row['bound'] in bounds:
            cells.setdefault(row['cell'], {})[row['unit'], row['entry']] = row
    qualified = {cell: found for cell, found in cells.items() if len(found) >= 2}
    if len(qualified) != 1:
        raise ValueError(f'{len(qualified)} language catalog cells have two domain-bounded '
                         'record accessors; one is required')
    (cell, found), = qualified.items()
    return cell, sorted(found.values(), key=lambda row: (row['unit'], row['site']))


def locate(corpus):
    def operation():
        rows = []
        for unit in registry.unit_names(corpus.entry):
            view = corpus.in_unit(unit)
            for site, cell, bound in scan(registry.regions(corpus.entry, unit)):
                try:
                    entry, _ = view.function_at(site)
                except ValueError:
                    continue
                rows.append(dict(unit=unit, entry=entry, site=site, cell=cell, bound=bound,
                                 sha256=hashlib.sha256(view.read(site - 20, 24)).hexdigest()))
        domain = supplementary_resources.locate(corpus)
        cell, accessors = select(rows, domain)
        corpus.diagnostics.append(dict(locator='resource_catalog.locate', cell=cell,
            domain=dict(first_id=domain['first_id'], last_id=domain['last_id']), accessors=accessors))
        return dict(cell=cell, accessors=accessors)
    return corpus.cached('language catalog cell', operation)


def resolve(resolver, name, address):
    """Bind the target cell when the same contract names the source symbol."""
    if name not in CONTRACTS:
        raise ValueError('Language catalog contract selected for another symbol')
    source = locate(resolver.source)['cell']
    if source != address:
        raise ValueError(f'Language catalog contract names {source:#x} on the reference, not {address:#x}')
    target = locate(resolver.target)
    units = {row['unit'] for row in target['accessors']}
    unit = resolver.data_unit(units.pop() if len(units) == 1 else 'main', target['cell'])
    if unit is None:
        raise ValueError('Language catalog cell lies in more than one unit')
    return dict(address=target['cell'], unit=unit, reference_address=address,
                kind='data', grade='reference-verified')
