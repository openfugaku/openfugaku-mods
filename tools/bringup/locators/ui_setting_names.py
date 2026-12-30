"""Locate the stock setting-name table from checked comparison instructions.

The routine is the one that returns ``UI_SETP_NONE`` for ID zero. ARM32 chains
use ``menu_layout.enum_names``; AArch64 chains use menu_core's chain walker
from the CBZ guard of the zero case, since UI_SETP_NONE is that case. No function-family or donor addresses are
used, and no guest code is executed.
"""
import struct

from tools import firmware_registry as registry
from . import menu_core, menu_layout
from .facts import fact

ANCHOR = 'UI_SETP_NONE'
PREFIX = 'UI_SETP_'
MAX_ID = 0x10000


def offsets(data, needle):
    start = 0
    while (start := data.find(needle, start)) >= 0:
        yield start
        start += 1


def aarch64_chain(view):
    """The complete AArch64 chain whose CBZ zero case returns UI_SETP_NONE."""
    targets = {base + match for base, data in view.regions
               for match in offsets(data, ANCHOR.encode() + b'\0')}
    accepted, errors = [], []
    for base, data in view.regions:
        for index, (word,) in enumerate(struct.iter_unpack('<I', data[:len(data) // 4 * 4])):
            guard = base + index * 4
            found = menu_core.a64_guard(view, guard, word)
            if found is None or menu_core.a64_block_pointer(view, found[1], 'x0') not in targets:
                continue
            try:
                cases, proof = menu_core.a64_chain(view, guard, *found)
                if cases.get(ANCHOR) != 0:
                    raise ValueError('Setting chain zero case is not UI_SETP_NONE')
                accepted.append((cases, proof))
            except (ValueError, IndexError) as error:
                errors.append(f'{guard:#x}: {error}')
    if len(accepted) != 1:
        raise ValueError(f'{ANCHOR}: {len(accepted)} verified AArch64 setting-name chains'
                         + (': ' + '; '.join(errors) if errors else ''))
    return accepted[0]


def chain(corpus):
    """Locate exactly one checked setting-name chain across every image unit."""
    candidates, errors, pools = [], [], 0
    for unit in registry.unit_names(corpus.entry):
        view = corpus.in_unit(unit)
        if not any(ANCHOR.encode() + b'\0' in data for _, data in view.regions):
            continue
        pools += 1
        try:
            if view.arch == 'aarch64':
                cases, proof = aarch64_chain(view)
            else:
                cases = menu_layout.enum_names(view, ANCHOR)
                proof = next(row for row in reversed(view.diagnostics)
                             if row.get('locator') == 'menu_layout.enum_names'
                             and row['anchor'] == ANCHOR)
                high = max(proof['exit'] + 12,
                           *[row['address'] + row['size'] for row in proof['cases']])
                proof = dict(proof, function=menu_layout.witness(
                    view, proof['entry'], high - proof['entry']))
            if not 0 <= min(cases.values()) <= max(cases.values()) < MAX_ID:
                raise ValueError('Setting-name ID bound exceeds the supported range')
            identity = (proof['entry'], proof['function']['sha256'])
            if not any(identity == item[0] for item in candidates):
                candidates.append((identity, view, cases, proof))
        except (ValueError, OSError) as error:
            errors.append(f'{unit}: {error}')
    if not pools:
        raise ValueError('UI_SETP_NONE is absent from every mapped firmware unit')
    if len(candidates) != 1:
        raise ValueError(f'{len(candidates)} verified setting-name functions; '
                         + '; '.join(errors))
    _, view, cases, proof = candidates[0]
    return view, cases, proof


def locate(corpus):
    view, names, proof = chain(corpus)
    if names.get(ANCHOR) != 0:
        raise ValueError('Setting-name chain does not assign zero to UI_SETP_NONE')
    for name in names:
        if (not name or any(not (char.isupper() or char.isdigit() or char == '_')
                            for char in name)):
            raise ValueError(f'Invalid stock setting name: {name!r}')
    corpus.diagnostics.append(dict(locator='ui_setting_names.locate', unit=view.unit,
        function=proof['function'], end_id=max(names.values()), count=len(names)))
    return fact(dict(sorted(names.items())), 'ui_setting_names.locate')
