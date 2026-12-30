"""Shared native resource contributions and guarded pointer emission.

Host-side only. Emit relocatable MOVW/MOVT hook records; preserve the stock
word guard in the manifest. Generated files belong in a mod's ignored out/.
"""
from dataclasses import dataclass
from enum import StrEnum
from functools import lru_cache
from pathlib import Path
import bisect
import re
import sys

def numbers(values):
    return '{' + ','.join(hex(v) if v >= 2**31 else str(v) for v in values) + '}'


@dataclass(frozen=True)
class StockSite:
    symbol: str
    offset: int
    address: int

    @property
    def expression(self):
        return self.symbol+(f'+{self.offset:#x}' if self.offset else '')


@lru_cache(maxsize=1)
def source_index():
    # This is the mod source's reference namespace, not a target address map.
    from decomp.tools import build
    from decomp.tools import mod_symbols
    symbols=build.read_symbols('app')
    bodies=mod_symbols.corpus_functions(mod_symbols.registry.load('x70-110'))
    return symbols,bodies


def instruction_site(address):
    """Resolve one aligned instruction through a unique named source body."""
    symbols,bodies=source_index()
    entries=[entry for entry,ranges in bodies.items() if any(lo<=address and address+4<=hi for lo,hi in ranges)]
    if address%4 or len(entries)!=1:raise ValueError(f'No unique source instruction at {address:#x}')
    entry=entries[0]
    names=[name for name,base in symbols.items() if base==entry and re.fullmatch(r'[A-Za-z_]\w*',name)
           and not name.startswith('FUN_')]
    if len(names)!=1:raise ValueError(f'No unique canonical function name at {entry:#x}: {names}')
    return StockSite(names[0],address-entry,address)


def function_entry(address):
    """The unique source body containing one aligned instruction.

    Aliased functions can carry several canonical names; callers that only need
    the body (call ordinals, per-function grouping) use this instead.
    """
    if address%4:raise ValueError(f'No unique source instruction at {address:#x}')
    spans=_body_spans()
    index=bisect.bisect_right([lo for lo,_,_ in spans],address)-1
    if index<0 or not address+4<=spans[index][1]:
        raise ValueError(f'No unique source instruction at {address:#x}')
    return spans[index][2]


@lru_cache(maxsize=1)
def _body_spans():
    _,bodies=source_index()
    return sorted((lo,hi,entry) for entry,ranges in bodies.items() for lo,hi in ranges)


def data_site(symbol,offset=0):
    """An explicitly selected data base/offset, never a nearest-address guess."""
    symbols,bodies=source_index()
    address=symbols[symbol]
    if address in bodies or offset<0 or (address+offset)%4:
        raise ValueError('Expected an aligned named stock data site')
    return StockSite(symbol,offset,address+offset)


def word_hook(fw,assembly,guards,prefix,site,value,expected,target_offset=None, *, phase=None):
    if phase not in (None, 'startup', 'main', 'overlays'):
        raise ValueError(f'Invalid data hook phase: {phase!r}')
    expected_word=expected.address if isinstance(expected,StockSite) else expected
    if fw.u32(site.address)!=expected_word:raise ValueError(f'Stock word guard changed at {site.address:#x}')
    name=f'{prefix}_word_{site.address:x}'
    expected_expression=expected.expression if isinstance(expected,StockSite) else hex(expected)
    assembly.extend(['.pushsection .x70mod.strings,"a"',name+':',
                     f'.asciz "{prefix} {site.expression}"','.popsection',
                     '.pushsection .x70mod.hooks,"a"','.balign 4',
                     *([f'.L{name}:'] if target_offset is not None or phase is not None else []),
                     f'.word 3, {site.expression}, {value}, {expected_expression}, {name}', '.popsection'])
    if phase is not None:
        assembly.extend(['.pushsection .x70mod.hook_phases,"a"', '.balign 4',
                         f'.word .L{name}, FM_PHASE_{phase.upper()}', '.popsection'])
    if target_offset is not None:
        # Same named data symbol at a target-selected field offset (x70mod.h FM_HOOK_WORD_AT).
        assembly.extend(['.pushsection .x70mod.word_sites,"a"','.balign 4',
                         f'.word .L{name}, {site.symbol}+{target_offset:#x}','.popsection'])
    guards.append(dict(address=hex(site.address),site=site.expression,expected=hex(expected_word),value=value))


def pointer(fw, assembly, guards, prefix, addr, register, symbol,
            expected_low, expected_high, condition=''):
    assembly.append(f'.extern {symbol}')
    for at, insn, expected in [(addr, f'movw{condition} {register}, #:lower16:{symbol}', expected_low),
                               (addr+4, f'movt{condition} {register}, #:upper16:{symbol}', expected_high)]:
        if fw.u32(at) != expected:
            raise ValueError(f'Native pointer word guard changed at {at:#x}')
        name = f'{prefix}_pointer_{at:x}'
        assembly.extend(['.pushsection .x70mod.strings,"a"', name+':',
                         f'.asciz "{symbol} pointer {at:x}"', '.popsection',
                         '.pushsection .x70mod.hooks,"a"', '.balign 4', f'.word 3, {instruction_site(at).expression}',
                         insn, f'.word 0x{expected:x}, {name}', '.popsection'])
        guards.append(dict(address=hex(at), expected=hex(expected), value=insn))


class NativeCatalogOwner(StrEnum):
    """Shared-catalog contributors, named by their component; new owners go last."""
    FILMS = 'lib-films/picker'
    ADDED_PHOTOMETRY = 'lib-exposure/exr2/added-photometry'
    ASPECT_RATIO = 'lib-menu-stock-choices/image-size-xt3'


# One X70 catalog owner assigns stable, disjoint ranges, including standalone
# builds. Capacities are checked against every contributor; unused ranges stay
# empty. Changing a catalog changes this declaration and its contributor together.
CATALOG_ALLOCATIONS = {
    NativeCatalogOwner.FILMS: (256, 34),
    NativeCatalogOwner.ADDED_PHOTOMETRY: (8, 8),
    NativeCatalogOwner.ASPECT_RATIO: (0, 3),
}


REFERENCE_TEXT_LAST_ID = 0xde6
REFERENCE_BITMAP_LAST_INDEX = 0x6fe
BITMAP_RESOURCE_PREFIX = 0xff000000
MAX_TEXT_ID = 0xffff
# Current catalog-bound hooks encode the final index in one MOVW immediate.
MAX_BITMAP_INDEX = 0xffff


def plan_allocations(stock_text_last_id: int, stock_bitmap_last_index: int):
    """Plan disjoint catalog ranges after reference and target stock entries.

    Inputs are the getter-verified target's last supplementary text ID and
    final bitmap index. Bitmap allocations are returned as full resource IDs
    with the native ``0xff000000`` prefix; the target boundary is an index.
    The current catalog-bound hooks require each final index to fit a MOVW.
    """
    boundaries = (
        ('text ID', stock_text_last_id, MAX_TEXT_ID),
        ('bitmap index', stock_bitmap_last_index, MAX_BITMAP_INDEX),
    )
    for name, value, maximum in boundaries:
        if type(value) is not int or not 0 <= value <= maximum:
            raise ValueError(f'Invalid stock {name} boundary: {value!r}')

    text = max(REFERENCE_TEXT_LAST_ID, stock_text_last_id) + 1
    bitmap_index = max(REFERENCE_BITMAP_LAST_INDEX, stock_bitmap_last_index) + 1
    plan = {}
    for owner, (texts, bitmaps) in CATALOG_ALLOCATIONS.items():
        if text + texts - 1 > MAX_TEXT_ID:
            raise ValueError(f'Native text catalog allocation exceeds {MAX_TEXT_ID:#x}')
        if bitmap_index + bitmaps - 1 > MAX_BITMAP_INDEX:
            raise ValueError(f'Native bitmap catalog allocation exceeds {MAX_BITMAP_INDEX:#x}')
        plan[owner] = (text, BITMAP_RESOURCE_PREFIX | bitmap_index, texts, bitmaps)
        text += texts
        bitmap_index += bitmaps
    return plan


def allocation(owner: NativeCatalogOwner):
    plan = plan_allocations(REFERENCE_TEXT_LAST_ID, REFERENCE_BITMAP_LAST_INDEX)
    try:
        return plan[owner]
    except KeyError as error:
        raise ValueError(f'Undeclared native catalog contributor: {owner}') from error


def contribute(out, owner: NativeCatalogOwner, text, bitmaps, *, allocation_ids=None):
    import json
    _, _, texts, images = allocation(owner)
    if len(text) % 66 or len(text) > texts * 66 or len(bitmaps) > images:
        raise ValueError(f'Native catalog capacity mismatch for {owner}: capacity {texts} texts/{images} bitmaps, got {len(text)//66} texts/{len(bitmaps)} bitmaps')
    record = dict(owner=owner.value, text=text.hex(), bitmaps=bitmaps)
    if allocation_ids is not None:
        if (not isinstance(allocation_ids, dict)
                or set(allocation_ids) != {'text_first', 'bitmap_first'}
                or any(type(value) is not int or value < 0 for value in allocation_ids.values())):
            raise ValueError('Native catalog allocation metadata must name nonnegative text_first and bitmap_first IDs')
        record['allocation'] = dict(allocation_ids)
    (out/'native-catalog.json').write_text(json.dumps(record, indent=2)+'\n')
