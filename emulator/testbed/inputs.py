"""Guest-context input and call injection through the stock key-scanner callback.

One stub in unused heap wraps the scanner callback word (0xca7d00 -> 0x941948).
Each scanner invocation runs at most one queued request (function pointer plus
four arguments) from the scanner's own context, stores r0, advances the head
and only then marks it done, then jumps to the stock scanner. DONE is the
stub's last queue store: a wait stops on it, and the scanner task can be
preempted there and resume after guest_call has written a fresh block for its
next call, so a head store after DONE would skip that call's slot 0. A debug-shell key is request 0x11eb51c(event,0),
as in tools/verify_debug_key_s1_emulator.py. The USB-task context of the real
debug shell is not modeled; the stub is declared emulator machinery.
"""
from functools import lru_cache
import struct

from . import events
from .memory import watch
from .patch import install_ram_patch, word

# The block lies in gap D, 0x1987160..0x19a0000,
# below the located-2 mod region that starts at 0x1988000
# (decomp/mods/targets/x70-110.json), so a mod linked there never overlaps it. Stock code has no static reference
# there, outside every BSS descriptor range (the second ends at 0x1987160), and the
# stock loaders write this area only at or above the overlay stream base 0x19a0000.
# Emulator write-watch runs found it untouched through NAND and SD boots, the film
# menu, S1, PLAY and idle REC. Do not use the stock heap tail below 0xf586a0 for
# this: the linear heap grows into it with use (a display period change moved the
# first stock store there at virtual tick 54M), so a power-on-fill check is not ownership.
# Layout: code at +0, literal pool at the end of the code, head index at DATA,
# eight 32-byte request entries from DATA+0x10 (the last ends at BASE+0x210).
BASE, BLOCK = 0x1987200, 0x300
DATA = BASE + 0x100                 # +0 head index; entries at +0x10, 32 bytes each
SLOTS, ENTRY = 8, 32
SCANNER_WORD, SCANNER = 0xca7d00, 0x941948
EMIT_KEY = 0x11eb51c
from tools.x70_buttons import KEY_EVENTS  # sole firmware-1.10 parser table
EMPTY, PENDING, DONE = 0, 1, 2

# From its DONE store on, the stub runs with interrupts masked, and `rfe` leaves
# it and restores them in one step. A call's owner takes the block back once no
# core's PC is in it; an interrupt in that tail would keep a return address into
# the block on the task's stack, where the owner cannot see it.
SOURCE = f"""
    .syntax unified
    .arm
    .text
stub:
    sub sp, sp, #8
    push {{r0-r6, lr}}
    ldr r4, scanner_addr
    mrs r5, cpsr
    and r6, r4, #1
    orr r5, r5, r6, lsl #5
    str r4, [sp, #32]
    str r5, [sp, #36]
    ldr r4, data_addr
    ldr r5, [r4]
    add r6, r4, #0x10
    add r6, r6, r5, lsl #5
    ldr r0, [r6]
    cmp r0, #{PENDING}
    bne 1f
    ldr r12, [r6, #4]
    ldr r0, [r6, #8]
    ldr r1, [r6, #12]
    ldr r2, [r6, #16]
    ldr r3, [r6, #20]
    blx r12
    str r0, [r6, #24]
    ldr r5, [r4]
    add r5, r5, #1
    and r5, r5, #{SLOTS - 1}
    str r5, [r4]
    cpsid i
    mov r0, #{DONE}
    str r0, [r6]
1:
    pop {{r0-r6, lr}}
    rfeia sp!
data_addr: .word {DATA:#x}
scanner_addr: .word {SCANNER:#x}
"""


@lru_cache(maxsize=4)
def build_stub(data=DATA, scanner=SCANNER):
    """Return the ARM words of the stock scanner wrapper.

    The checked-in words are position independent except for the two literal
    words at the end (the queue address and the stock scanner), which are
    supplied by the selected scanner context.
    """
    return bytes.fromhex("08d04de27f402de970409fe500500fe1016004e2865285e120408de524508de554409fe5005094e5106084e2856286e0000096e5010050e30d00001a04c096e5080096e50c1096e5102096e5143096e53cff2fe1180086e5005094e5015085e2075005e2005084e580000cf10200a0e3000086e57f40bde8000abdf8") + struct.pack('<2I', data, scanner)


def stub_block(data=DATA, scanner=SCANNER):
    """The whole claimed block: the stub's code, then its request queue
    zeroed (head index 0, every entry EMPTY). Untouched RAM may hold a
    nonzero power-on fill, so the queue is written rather than assumed."""
    return build_stub(data, scanner).ljust(BLOCK, bytes(1))


class Ticket:
    """One queued request; `done`/`result` read guest memory."""
    def __init__(self, stub, slot, function, args, auto_free):
        self.stub, self.slot, self.function, self.args, self.auto_free = stub, slot, function, args, auto_free
        self.freed = False

    @property
    def done(self):
        return not self.freed and word(self.stub.board, self.stub.entry(self.slot)) == DONE

    def result(self):
        if not self.done:
            raise RuntimeError('Request has not completed')
        return self.stub.free(self)


class ScannerStub:
    def __init__(self, board, *, data=DATA):
        self.data = data
        self.board, self.tail, self.tickets, self.handle, self.watches = board, 0, {}, None, []

    @staticmethod
    def for_board(board):
        stub = getattr(board, 'testbed_scanner_stub', None)
        if stub is None:
            stub = board.testbed_scanner_stub = ScannerStub(board)
        return stub

    def entry(self, slot):
        return self.data + 0x10 + slot * ENTRY

    def ensure_installed(self):
        if self.handle is not None:
            return
        board, code = self.board, build_stub()
        current = word(board, SCANNER_WORD)
        if current == SCANNER:
            self.handle = install_ram_patch(board, stub_block(), BASE, [(SCANNER_WORD, SCANNER, BASE)])
        elif current == BASE and bytes(board.read_memory(BASE, len(code), cpu_id=0)) == code:
            raise RuntimeError('Scanner stub already installed by another owner; reuse its Testbed')
        else:
            raise RuntimeError(f'Scanner callback word holds {current:#x}; neither stock nor our stub')
        self.tail = 0
        for slot in range(SLOTS):
            self.watches.append(watch(board, self.entry(slot), 4, name='testbed.queue'))
        events.bus_for(board).on('mem.write', self._on_write)

    def _on_write(self, record):
        if record['label'] != 'testbed.queue' or record['new'] != DONE:
            return
        slot = (record['address'] - self.entry(0)) // ENTRY
        ticket = self.tickets.get(slot)
        if ticket is not None:
            events.emit(self.board, 'input.done', slot=slot, function=ticket.function,
                        args=ticket.args, result=word(self.board, self.entry(slot) + 24))

    def submit(self, function, args=(), auto_free=False):
        if len(args) > 4:
            raise ValueError('At most four register arguments')
        self.ensure_installed()
        for ticket in [t for t in self.tickets.values() if t.auto_free and t.done]:
            self.free(ticket)
        slot = self.tail
        if slot in self.tickets:
            raise RuntimeError('Request queue full')
        args = tuple(a & 0xffffffff for a in args)
        base = self.entry(slot)
        body = struct.pack('<7I', 0, function & 0xffffffff, *args, *(0,) * (4 - len(args)), 0)
        self.board.write_memory(base, body)
        self.board.write_memory(base, struct.pack('<I', PENDING))     # state last
        ticket = self.tickets[slot] = Ticket(self, slot, function, args, auto_free)
        self.tail = (slot + 1) % SLOTS
        return ticket

    def free(self, ticket):
        base = self.entry(ticket.slot)
        result = word(self.board, base + 24)
        self.board.write_memory(base, bytes(ENTRY))
        ticket.freed = True
        del self.tickets[ticket.slot]
        return result
