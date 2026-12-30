"""Guest RAM patches: code in an unused block plus aligned word swaps.

`board.write_memory` between runs invalidates native translations for both
cores and both RAM aliases and flushes pending maintenance, so written code and
swapped code words are honored on the next run. Patching while the board is
mid-run is not supported. Removal is host-side: it restores the swapped words,
then runs the guest until no core executes inside the block before restoring
its power-on contents. A board paused on a store the patch makes (a completion
flag) is still inside the patch's code; clearing the block there turns it into
whatever the fill decodes as, sliding into the data that follows.

An unused block still holds the RAM's power-on contents: the byte the
processor's DRAM region declares (0xff on EXR II, `power_on_ram_fill`) or
the body's own measurement, or zero on boards whose RAM starts zeroed.
"""
import struct

CORES = (0, 1)
PC = '{"Arm32":{"R":15}}'
LEAVE_SLICE, LEAVE_STEPS = 1_000, 1_000


def power_on_fill(board):
    """The byte untouched RAM holds on this board. Boards built by the
    catalog runtime report the processor DRAM region's measured fill or the
    body's own measurement; the older native board starts RAM zeroed and has
    no such property."""
    native = board.native
    fill = native.power_on_ram_fill if hasattr(native, 'power_on_ram_fill') else None
    return 0 if fill is None else fill


def word(board, address):
    return int.from_bytes(bytes(board.read_memory(address, 4, cpu_id=0)), 'little')


class PatchHandle:
    def __init__(self, board, base, reserve, swaps, previous=None):
        self.board, self.base, self.reserve, self.swaps, self.active = board, base, reserve, swaps, True
        self.previous = previous

    def remove(self, force=False):
        """Restore swapped words (refused if the guest changed them unless force),
        let the guest leave the block, then restore its power-on contents, or
        the bytes a borrowed block held."""
        if not self.active:
            return
        for address, old, new in self.swaps:
            if word(self.board, address) != new and not force:
                raise RuntimeError(f'Word {address:#x} no longer holds {new:#x}; not restoring')
        for address, old, new in reversed(self.swaps):
            self.board.write_memory(address, struct.pack('<I', old))
        self._leave_block()
        previous = self.previous
        if previous is None:
            previous = bytes([power_on_fill(self.board)]) * self.reserve
        self.board.write_memory(self.base, previous)
        self.active = False

    def _inside(self):
        """Cores whose PC lies in the block, through either RAM alias."""
        inside = []
        for core in CORES:
            pc = self.board.native.reg_read(core, PC) & 0x3fffffff
            if self.base <= pc < self.base + self.reserve:
                inside.append(core)
        return inside

    def _leave_block(self, steps=LEAVE_STEPS):
        """Run in short slices until no core executes the block's code. The
        restored words admit no new entry, so this is the tail of a call that
        was already running. Only live PCs are seen: a block reporting that its
        call is done masks interrupts from that store until it has left."""
        for _ in range(steps):
            if not self._inside():
                return
            self.board.run(self.board.instructions + LEAVE_SLICE, pause_after=self.board.instructions + LEAVE_SLICE)
        raise RuntimeError(f'Guest still executes patch block {self.base:#x} on cores {self._inside()}')


def install_ram_patch(board, code, base, word_swaps=(), reserve=None, borrow=False):
    """Write `code` at `base` (the block must hold the power-on fill or zeros), then swap words.

    word_swaps: (address, expected_old, new) aligned 32-bit words, verified first.
    reserve: bytes of unused block to claim (default len(code) rounded to 4).
    borrow: the block is data no code runs while the patch is installed, such
    as a canary fill over the image's unused region; its bytes are saved and
    written back on removal instead of the power-on fill.

    A loaded RAM image starts its unowned bytes zeroed, so a block written by
    that image and a block the catalog left at the power-on fill are both
    unused here.
    """
    reserve = max(reserve or 0, (len(code) + 3) & ~3)
    if base & 3 or base < 0 or base + reserve > len(board.ram) or not code:
        raise ValueError('Patch block must be word aligned, nonempty and inside RAM')
    fill = power_on_fill(board)
    current = bytes(board.read_memory(base, reserve, cpu_id=0))
    if not borrow and current != bytes([fill]) * reserve and current != bytes(reserve):
        raise RuntimeError(f'Block {base:#x}+{reserve:#x} is not unused (not all {fill:#04x})')
    swaps = [(int(a), int(old), int(new)) for a, old, new in word_swaps]
    for address, old, _ in swaps:
        if address & 3:
            raise ValueError(f'Swap address {address:#x} is not word aligned')
        if base <= address < base + reserve:
            raise ValueError('Swap address lies inside the patch block')
        if word(board, address) != old:
            raise RuntimeError(f'Word {address:#x} is {word(board, address):#x}, expected {old:#x}')
    board.write_memory(base, bytes(code))
    for address, _, new in swaps:
        board.write_memory(address, struct.pack('<I', new))
    return PatchHandle(board, base, reserve, swaps, current if borrow else None)
