"""Scoped guest calls: the scanner-context call and the UI-task call.

`guest_call` runs a function from the existing testbed scanner stub, on the
task that runs the stock key scanner (the device timer task, a 3 KiB stack on
every EXR II body). Use it only for short calls with shallow stacks.

`task_call` runs a function the way the camera runs Focal's menu-tree reads:
posted to the UI task (`x70_menu_post`) and run there on Focal's host stack
(`FM_FocalHostProvider_runOnStack`), which the runtime holds for its frame
step and key dispatch. It takes no time from the scanner's timer callback.

Both calls watch a guard band below their stack. A store there while the
stack pointer is below the stack's base stops the call at once with the
function's name and depth, instead of letting it overwrite the memory below.
A frame larger than the band that stores only below it is not caught.

The callers wait through passive store stops. No EventBus, RAM MMIO observer
or scanner object stays attached to the board, so strict portable checkpoints
remain available after the verified patches have been removed.
"""
import contextlib
import functools
import re
import struct
import weakref
from pathlib import Path

# Bytes watched below a stack's base. Mod frames are far smaller.
GUARD_BYTES = 512
# Core 0's running-task TCB pointer in the kernel's TCM. Every body menu_completion
# accepts has the X70 1.10 kernel's exact bytes. On the X70 it held the
# scanner task's TCB at every scanner-stub completion store and main_ui's at
# every UI-task completion store.
CURRENT_TASK = 0xfff00428
CPSR_IRQ_DISABLED = 1 << 7
# X70 1.10's device timer task, which runs the key scanner 0x941948 that
# the scanner stub wraps (kernel task entry).
# Another body's is the one copy of the same 60-byte routine.
SCANNER_TASK_ENTRY, SCANNER_TASK_BYTES = 0x943a90, 0x3c
# The UI-task trampoline's block follows the scanner stub's block. On the X70 that
# is gap D's 0x1987500, below the located-2 mod region at 0x1988000, the range
# inputs.py documents as unused by stock; another body's scanner_context.scratch
# reserves both blocks in the mod region's unused tail.
TASK_BLOCK, TASK_RECORD_OFFSET = 0x100, 0x80
EMPTY, DONE = 0, 2
# DONE is the trampoline's own last store, after the worker and Focal's stack
# switch have returned, and it leaves with interrupts masked, as inputs.py's stub does.
# Record: +0 state, +4 function, +8..+20 arguments, +24 result, +28 stack top,
# +32 FM_FocalHostProvider_runOnStack.
TASK_SOURCE = f"""
    .syntax unified
    .arm
    .text
trampoline:
    sub sp, sp, #8
    push {{r4, lr}}
    ldr r4, record_addr
    ldr r0, [r4, #28]
    adr r1, worker
    mov r2, r4
    ldr r12, [r4, #32]
    blx r12
    ldr r1, [sp, #4]
    mrs r2, cpsr
    and r3, r1, #1
    orr r2, r2, r3, lsl #5
    str r1, [sp, #8]
    str r2, [sp, #12]
    cpsid i
    mov r0, #{DONE}
    str r0, [r4]
    pop {{r4, lr}}
    rfeia sp!
worker:
    push {{r4, lr}}
    mov r4, r0
    ldr r12, [r4, #4]
    ldr r0, [r4, #8]
    ldr r1, [r4, #12]
    ldr r2, [r4, #16]
    ldr r3, [r4, #20]
    blx r12
    str r0, [r4, #24]
    pop {{r4, pc}}
record_addr: .word 0
"""
FOCAL_LIMITS = (Path(__file__).resolve().parents[2]
                / 'decomp/mods/lib/focal-host/include/fm_focal_host_limits.h')


def build_trampoline(record):
    """The UI-task trampoline's words; only the record literal varies."""
    return bytes.fromhex(
        '08d04de210402de964409fe51c0094e534108fe20420a0e120c094e53cff2fe1'
        '04109de500200fe1013001e2832282e108108de50c208de580000cf10200a0e3'
        '000084e51040bde8000abdf810402de90040a0e104c094e5080094e50c1094e5'
        '102094e5143094e53cff2fe1180084e51080bde8') + struct.pack('<I', record)


class StackOverflow(RuntimeError):
    """A guest call went below its task's stack."""


class StackGuard:
    """Fail a call whose task stores below `base` with its stack pointer there.

    Until the call's task stores in the bottom GUARD_BYTES of its own stack,
    which it reaches only when nearly full, only that band is watched. Then
    the band below `base` is watched too. That band may hold another task's
    top frames, so a store there counts only while the call's own task
    (`tcb`) is running with interrupts enabled. The kernel's dispatcher runs
    with them disabled, and between moving SP to the next task's stack and
    updating the running-task word it stores there under the previous task's
    name. A real overflow keeps storing once interrupts are enabled again."""

    def __init__(self, board, function, tcb, base, top, stack):
        from fujimod.emulator.processor import Processor
        self.board, self.function, self.tcb = board, function, tcb
        self.base, self.top, self.stack = base, top, stack
        self.cpu = Processor(board, 0)
        self.bottom = self.read(self.base)
        self.below = None

    def read(self, start):
        return bytes(self.board.read_memory(start, GUARD_BYTES, 0))

    def check(self):
        """Read the watched bands (so the wait watches them); raise when this call overflowed."""
        from fujimod.emulator import registers
        if self.below is None:
            if self.read(self.base) == self.bottom:
                return
            self.below = self.read(self.base - GUARD_BYTES)
            # The stores that reached the bottom may already be past it.
        below = self.read(self.base - GUARD_BYTES)
        running = struct.unpack('<I', bytes(self.board.read_memory(CURRENT_TASK, 4, 0)))[0]
        sp = self.cpu.reg_read(registers.SP) & 0x1fffffff
        enabled = not self.cpu.reg_read(registers.CPSR) & CPSR_IRQ_DISABLED
        if running == self.tcb and enabled and self.base - 0x10000 <= sp < self.base:
            pc, lr = self.cpu.reg_read(registers.PC), self.cpu.reg_read(registers.LR)
            raise StackOverflow(
                f'guest call {self.function:#x} overflowed {self.stack}: SP {sp:#x} is '
                f'{self.top - sp} bytes deep, {self.base - sp} below the '
                f'{self.top - self.base}-byte stack at {self.base:#x} (PC {pc:#x}, LR {lr:#x})')
        self.below = below


def _tasks(board, firmware):
    """Kernel task rows: (TCB, entry, stack base, stack bytes) from each descriptor."""
    from tools.bringup.locators.menu_completion import locate
    layout = locate(firmware)['tasks']
    for table in layout['tables']:
        for index in range(table['count']):
            tcb = table['base'] + index * table['stride']
            descriptor = struct.unpack('<I', bytes(board.read_memory(
                tcb + layout['descriptor_offset'], 4, 0)))[0]
            if not 0x1000 < (descriptor & 0x1fffffff) < 0x10000000:
                continue
            words = struct.unpack('<10I', bytes(board.read_memory(descriptor, 40, 0)))
            yield tcb, words[2], words[5] & 0x1fffffff, words[4]


# Kernel tasks and their stacks are created once at boot and never move.
_TASK_STACKS = weakref.WeakKeyDictionary()


def task_stack(board, entry, firmware='x70-110'):
    """(TCB, stack base, stack top) of the one task started at `entry`."""
    known = _TASK_STACKS.setdefault(board, {})
    if entry not in known:
        rows = [(tcb, base, size) for tcb, found, base, size in _tasks(board, firmware) if found == entry]
        if len(rows) != 1:
            raise RuntimeError(f'{firmware}: task {entry:#x} is not once in the kernel task table')
        tcb, base, size = rows[0]
        known[entry] = tcb, base, base + size
    return known[entry]


@functools.lru_cache(maxsize=None)
def scanner_task_entry(firmware):
    """The entry of the kernel task that runs the body's key scanner."""
    if firmware == 'x70-110':
        return SCANNER_TASK_ENTRY
    from tools.bringup.locators.firmware_image import FirmwareImage
    from tools.bringup.locators.instruction_contract import matched_routine
    view = FirmwareImage(firmware)
    return matched_routine(view, view.regions, SCANNER_TASK_ENTRY, SCANNER_TASK_BYTES)[0]


def _context(board):
    """(firmware, stub block, callback word, stock scanner) for guest calls on this board."""
    from emulator.testbed.inputs import BASE, SCANNER, SCANNER_WORD
    context = getattr(board, 'scoped_scanner_context', None)
    firmware = getattr(board, 'firmware_id', 'x70-110')
    if context is None and firmware != 'x70-110':
        # inputs.py's block and words are X70 1.10's; another body scopes its own (scanner_context.scoped).
        raise RuntimeError(f'{firmware}: the board scopes no scanner context for a guest call')
    base, callback_word, scanner = context or (BASE, SCANNER_WORD, SCANNER)
    if base is None:
        raise RuntimeError('The image has no unused mod arena for a scanner-context call')
    return firmware, base, callback_word, scanner


def _wait(board, address, done, guard, timeout_instructions, kind):
    from fujimod.emulator.waits import wait_until
    start, start_ticks = board.instructions, board.virtual_ticks
    numerator, denominator = getattr(board, 'tick_ratio', (1, 1))
    automatic = timeout_instructions is None
    if automatic:
        timeout_instructions = (2_000_000 * numerator + denominator - 1) // denominator

    def finished():
        if guard is not None:
            guard.check()
        return done()
    wait_until(board, finished, f'{kind} {address:#x}', instruction_limit=timeout_instructions,
               deadline=start_ticks + 2_000_000 if automatic else None)
    return dict(instructions=board.instructions - start, virtual_ticks=board.virtual_ticks - start_ticks,
                instruction_limit=timeout_instructions)


def ui_task_tcb(board, firmware='x70-110'):
    """The stock UI task's TCB (the task x70_menu_post's callbacks run on)."""
    known = _TASK_STACKS.setdefault(board, {})
    if 'main_ui' not in known:
        from tools.bringup.locators.menu_completion import locate
        known['main_ui'] = task_stack(board, locate(firmware)['tasks']['entries']['main_ui'], firmware)[0]
    return known['main_ui']


def guest_call(board,address,*args,timeout_instructions=None):
    from emulator.testbed.inputs import BASE, DATA, ScannerStub, stub_block
    from emulator.testbed.patch import install_ram_patch
    if getattr(board,'testbed_scanner_stub',None) is not None:
        raise RuntimeError('An existing scanner-context owner is active')
    firmware, base, callback_word, scanner = _context(board)
    tcb, stack_base, stack_top = task_stack(board, scanner_task_entry(firmware), firmware)
    guard = StackGuard(board, address, tcb, stack_base, stack_top, 'the scanner task stack')
    data = base + (DATA - BASE)
    stub = ScannerStub(board, data=data)
    # The installed handle avoids adding the persistent stub's queue watches.
    # The block is the image's region tail, which lib/memory-guard fills with
    # its canary once armed, so the call borrows it and restores those bytes.
    stub.handle = install_ram_patch(board, stub_block(data, scanner), base,
                                    [(callback_word, scanner, base)], borrow=True)
    try:
        ticket=stub.submit(address,args)
        spent=_wait(board, address, lambda: ticket.done, guard, timeout_instructions, 'guest call')
        result=ticket.result()
        board.record('Conformance scoped scanner-context call',function=hex(address),args=list(args),
                     result=result,**spent,
                     boundary='Existing testbed scanner stub; store-bound Ticket protocol; patch removed after call')
        return result
    finally:
        stub.handle.remove()


def focal_host_stack_bytes():
    """FM_FOCAL_HOST_STACK_BYTES, the frame step's stack (its input stack follows)."""
    text = FOCAL_LIMITS.read_text()
    found = re.search(r'#define FM_FOCAL_HOST_STACK_BYTES (\d+)u', text)
    if found is None:
        raise RuntimeError('FM_FOCAL_HOST_STACK_BYTES is not defined')
    return int(found.group(1))


def task_call(board, symbols, address, *args, timeout_instructions=None):
    """Run `address(*args)` on the UI task, on Focal's host stack, as Focal's
    menu-tree reads run on the camera. Focal must be started."""
    from emulator.testbed.inputs import BLOCK
    from emulator.testbed.patch import install_ram_patch
    firmware, base, _, _ = _context(board)
    base += BLOCK
    record = base + TASK_RECORD_OFFSET
    if len(args) > 4:
        raise ValueError('A UI-task call takes at most four arguments')
    host = struct.unpack('<I', bytes(board.read_memory(symbols['host_stack'], 4, 0)))[0]
    if not host:
        raise RuntimeError('Focal has no host stack: the runtime is not started')
    stack_base = host & 0x1fffffff
    stack_top = stack_base + focal_host_stack_bytes()
    words = [EMPTY, address, *args, *[0] * (4 - len(args)), 0, host + (stack_top - stack_base),
             symbols['FM_FocalHostProvider_runOnStack']]
    block = build_trampoline(record).ljust(TASK_RECORD_OFFSET, b'\0') + struct.pack('<9I', *words)
    handle = install_ram_patch(board, block.ljust(TASK_BLOCK, b'\0'), base, (), borrow=True)
    try:
        ui_task = ui_task_tcb(board, firmware)
        guard = StackGuard(board, address, ui_task, stack_base, stack_top, "Focal's host stack")
        posted = guest_call(board, symbols['x70_menu_post'], base)
        if posted:
            raise RuntimeError(f'x70_menu_post refused the UI-task call ({posted})')

        def done():
            return struct.unpack('<I', bytes(board.read_memory(record, 4, 0)))[0] == DONE
        spent = _wait(board, address, done, guard, timeout_instructions, 'UI-task call')
        result = struct.unpack('<I', bytes(board.read_memory(record + 24, 4, 0)))[0]
        board.record('Conformance UI-task call', function=hex(address), args=list(args), result=result,
                     **spent, boundary="Posted with x70_menu_post; run on Focal's host stack; patch removed after call")
        return result
    finally:
        handle.remove()



# mov r0, #argument; ldr pc, [pc, #-4]; the function's address follows.
MOV_R0, LOAD_PC = 0xe3a00000, 0xe51ff004


@contextlib.contextmanager
def tail_call(board, function, argument=0):
    """The address of code that calls `function(argument)` in place of a
    callback the firmware offers, whatever arguments the callback gets. For an
    event that has to come between two steps of the camera's own work, where a
    `guest_call`, which waits for the next key scan, comes too late.

    It lies in the UI-task call's block, so no `task_call` may run meanwhile."""
    from emulator.testbed.inputs import BLOCK
    from emulator.testbed.patch import install_ram_patch
    if not 0 <= argument <= 0xff:
        raise ValueError('A tail call takes one argument of 0 to 255')
    base = _context(board)[1] + BLOCK
    handle = install_ram_patch(board, struct.pack('<3I', MOV_R0 | argument, LOAD_PC, function), base, (), borrow=True)
    try:
        board.record('Conformance tail call', function=hex(function), args=[argument],
                     boundary='Called by the firmware through a callback it offers; patch removed afterwards')
        yield base
    finally:
        handle.remove()

def run_early_inits(board,manifest):
    early=[entry for entry in manifest.get('inits',[]) if entry.get('stage')=='early']
    if early:
        symbols={entry['name']:entry for entry in manifest['symbols']}
        first=min(int(entry['subscriber'],16) for entry in early)
        end=max(int(entry['subscriber'],16) for entry in early)+12
        called=guest_call(board,int(symbols['x70mod_run_boot_range']['address'],16),first,end,0)
        if called != len(early):
            raise AssertionError(f'Boot startup runner called {called} handlers; expected {len(early)}')
        board.record('Mod early inits executed by scoped guest call',inits=[entry['name'] for entry in early],
                     limits='Existing scanner stub removed after each call; no late init or retained observer')
