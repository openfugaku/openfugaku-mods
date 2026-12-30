"""Read lib/memory's free-memory canary back from an EXR II camera or emulator.

The image's ELF names the provider's lease table (`fm_memory_spare_leases`),
the places of its planned buffers, its guard state (`fm_memory_guard_state`)
and the link bounds; the target
names the fixed ranges. `gaps` repeats the provider's walk over them, so
`check` reads exactly the canary words the camera wrote and still owns, and
compares each with its value (`lib/memory-canary/include/fm_memory_canary.h`).

`read(address, size)` returns bytes of physical RAM; a camera reads it through
the uncached alias. Nothing here writes.
"""
from __future__ import annotations

import io
import json
import struct
from dataclasses import dataclass, replace
from pathlib import Path

from decomp.tools.mod_memory_plan import spill_ranges

KEY = 0xc3a5965a
STRIDE = 64
LEASES = 16
ALIAS = 0x40000000
CHUNK = 0x10000
ROOT = Path(__file__).resolve().parents[1]
GUARD_FIELDS = ('armed', 'checked_words', 'reserved_damaged', 'first_words', 'first_damaged', 'found')


def word(address: int) -> int:
    return (address ^ KEY) & 0xffffffff


def words(start: int, end: int) -> range:
    """The canary words of a free span, as the provider rounds it."""
    end = (end + 3) & ~3
    first = (start + STRIDE - 1) & ~(STRIDE - 1)
    return range(first, max(first, end - 3), STRIDE)


@dataclass(frozen=True)
class Image:
    ranges: tuple[tuple[int, int], ...]
    linked: tuple[tuple[int, int], ...]
    tail: tuple[int, int] | None
    leases: int
    guard: int
    places: tuple[int, int] = (0, 0)      # struct fm_memory_place[], start to end

    @classmethod
    def load(cls, mods: Path, target: str) -> 'Image':
        """mods: a build's mods/ directory (mods.elf)."""
        from elftools.elf.elffile import ELFFile
        data = (mods / 'mods.elf').read_bytes()
        symbols = {s.name: s for s in ELFFile(io.BytesIO(data)).get_section_by_name('.symtab').iter_symbols()}
        value = lambda name: symbols[name]['st_value'] & ~ALIAS
        for name, size in (('fm_memory_spare_leases', LEASES * 8), ('fm_memory_guard_state', 24)):
            if name not in symbols or symbols[name]['st_size'] != size:
                raise ValueError(f'{mods}/mods.elf has no {size}-byte {name}: not a guarded EXR II image')
        facts = json.loads((ROOT / 'decomp/mods/targets' / f'{target}.json').read_text())
        ranges = tuple((int(facts[f'memory_spare_start_{i}'], 0), int(facts[f'memory_spare_end_{i}'], 0))
                       for i in range(3))
        spills = ((start & ~ALIAS, end & ~ALIAS) for start, end in spill_ranges(data))
        linked = tuple((start, end) for start, end in
                       ((value('__x70mod_region_start'), value('__x70mod_region_end')), *spills) if end > start)
        tail = (value('__x70mod_region_end'), value('__x70mod_region_limit'))
        if not tail[0] or tail[1] <= tail[0] or any(s < tail[1] and tail[0] < e for s, e in ranges if e > s):
            tail = None
        return cls(tuple(r for r in ranges if r[1] > r[0]), linked, tail,
                   value('fm_memory_spare_leases'), value('fm_memory_guard_state'),
                   tuple(value(name) if name in symbols else 0 for name in
                         ('__x70mod_memory_places_start', '__x70mod_memory_places_end')))

    def lease_table(self, read) -> list[tuple[int, int]]:
        """Every held block: the unplanned leases, then the held planned places."""
        values = struct.unpack(f'<{LEASES * 2}I', bytes(read(self.leases, LEASES * 8)))
        leases = [(values[i], values[i + 1]) for i in range(0, len(values), 2) if values[i + 1]]
        first, last = self.places
        if last > first:
            leases += [(start, end) for start, end, held in
                       struct.iter_unpack('<3I', bytes(read(first, last - first))) if held]
        return leases

    def unowned(self, read) -> tuple[int, int]:
        """The largest span no planned buffer, held or not, and no lease has: what only an unplanned borrow could get."""
        first, last = self.places
        places = [(start, end) for start, end, _ in
                  struct.iter_unpack('<3I', bytes(read(first, last - first)))] if last > first else []
        gaps = replace(self, tail=None).gaps([*self.lease_table(read), *places])
        return max(gaps, key=lambda gap: gap[1] - gap[0], default=(0, 0))

    def guard_state(self, read) -> dict:
        state = dict(zip(GUARD_FIELDS, struct.unpack('<6I', bytes(read(self.guard, 24)))))
        state['first_damaged'] = hex(state['first_damaged'])
        state['found'] = hex(state['found'])
        return state

    def gaps(self, leases) -> list[tuple[int, int]]:
        """The provider's free gaps of its fixed ranges, then the image tail."""
        taken = sorted([*self.linked, *leases])
        found = []
        for start, end in self.ranges:
            cursor = start
            while cursor < end:
                owner = next(((s, e) for s, e in taken if s <= cursor < e), None)
                if owner:
                    cursor = owner[1]
                    continue
                following = min([s for s, _ in taken if cursor < s < end], default=end)
                found.append((cursor, following))
                cursor = following
        if self.tail:
            found.append(self.tail)
        return found

    def check(self, read) -> dict:
        """One read of every guarded span; changed canary words listed."""
        leases = self.lease_table(read)
        changed, total, guarded = [], 0, 0
        for start, end in self.gaps(leases):
            guarded += end - start
            data = b''.join(bytes(read(a, min(CHUNK, end - a))) for a in range(start, end, CHUNK))
            for address in words(start, end):
                total += 1
                found, = struct.unpack_from('<I', data, address - start)
                if found != word(address):
                    changed.append(dict(address=hex(address), found=hex(found), expected=hex(word(address))))
        return dict(guarded_bytes=guarded, words=total, changed=len(changed), first_changed=changed[:64],
                    leases=[(hex(s), hex(e)) for s, e in leases], guard=self.guard_state(read))
