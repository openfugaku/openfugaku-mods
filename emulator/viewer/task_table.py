"""Find tasks by entry point in a stock EXR II task table held in RAM."""
import struct


class TaskTable:
    """Cache decoding, while inspecting all task identities at every pause.

    Pointer columns are sliced in C; status and scheduler bookkeeping do not
    invalidate the topology. Descriptor spans are compared as bytes before
    reusing their decoded entries. Restores and host writes need no special
    invalidation, even when they reuse the same instruction and tick counts.

    `roles` maps an entry point to the names of its task. `resolve` returns the
    readable address of a descriptor pointer, or None for a row without a task.

    After `selected`, `identities` holds the (address, size) of every row's
    descriptor pointer and every descriptor's entry point.
    """
    def __init__(self, roles, resolve, *, stride=0x38, descriptor_offset=8, entry_offset=8):
        self.roles, self.resolve = roles, resolve
        self.stride, self.descriptor_offset, self.entry_offset = stride, descriptor_offset, entry_offset
        self.topology = None
        self.contents = None

    def selected(self, table, rows, inspect):
        """Every (role, task address, descriptor) of the table bytes `rows`,
        reading descriptors with `inspect`."""
        first = self.descriptor_offset
        topology = (table, *(rows[offset::self.stride] for offset in range(first, first + 4)))
        if topology != self.topology:
            candidates = [(row, self.resolve(struct.unpack_from('<I', rows, row + first)[0]))
                          for row in range(0, len(rows), self.stride)]
            self.candidates = [(row, descriptor) for row, descriptor in candidates if descriptor is not None]
            addresses = sorted({descriptor + self.entry_offset for _, descriptor in self.candidates})
            self.spans = []
            for address in addresses:
                if self.spans and self.spans[-1][0] >> 12 == address >> 12:
                    self.spans[-1][1] = address + 4
                else:
                    self.spans.append([address, address + 4])
            self.identities = [(table + row + first, 4) for row in range(0, len(rows), self.stride)]
            self.identities += [(address, 4) for address in addresses]
            self.topology, self.contents = topology, None
        contents = tuple(inspect(lo, hi - lo) for lo, hi in self.spans)
        if contents != self.contents:
            entries = {}
            for (lo, hi), values in zip(self.spans, contents):
                entries.update((descriptor, struct.unpack_from('<I', values, descriptor + self.entry_offset - lo)[0])
                    for _, descriptor in self.candidates if lo <= descriptor + self.entry_offset < hi)
            self.tasks = [(role, table + row, descriptor) for row, descriptor in self.candidates
                          for role in self.roles.get(entries[descriptor], ())]
            self.contents = contents
        return self.tasks
