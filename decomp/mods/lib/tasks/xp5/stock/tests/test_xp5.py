"""The XP5 tasks provider's located facts, read from each selected body's stock image bytes.

The UI message sender takes a code and an argument, stores them as the first words of a zeroed
block and hands the block on. The posting code is one stock's event-name routine compares against
nothing. The task record layout is read from the kernel's own check of a task's stack pointer
against the record's bounds, and the running-task and delay routines from their bodies. A body
that selects the part adds its row to BODIES."""

import json
import re

import pytest

from decomp.tools import mod
from tools.bringup.locators.firmware_image import FirmwareImage

# Firmware: where its kernel checks a task's saved stack pointer against the task record's
# bounds, and the extent of the UI library's routine that names an event code for the log.
BODIES = {
    "xe5-112": {
        "stack_check": 0x0009c624,
        "event_names": (0x012232ac, 0x01225360),
        # The kernel's tick count, the routine that answers it in milliseconds, the creator of
        # the thread that runs functions for kernel timers, and the routine the UI message
        # sender's block goes to.
        "kernel_ticks": 0x000886fc,
        "kernel_milliseconds": 0x00090554,
        "timer_relay_create": 0x00096ff8,
        "ui_message_queue_send": 0x015fcbd8,
    },
}


class Body:
    def __init__(self, firmware):
        self.firmware = firmware
        self.target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
        self.image = FirmwareImage(firmware)
        self.facts = BODIES[firmware]

    def field(self, name):
        return int(self.target[name], 0)

    def code(self, address, count):
        return self.image.instructions(address, 4 * count)


@pytest.fixture(scope="module", params=[pytest.param(name, marks=pytest.mark.firmware(name)) for name in BODIES])
def body(request):
    return Body(request.param)


def test_the_sender_stores_code_and_argument_in_a_zeroed_block_and_passes_it_on(body):
    code = body.code(body.field("ui_event_send"), 26)
    text = [f"{i.mnemonic} {i.op_str}" for i in code]
    assert text[0].startswith("stp x29, x30, [sp, #-")
    assert "mov w19, w0" in text[:6] and "mov w20, w1" in text[:6]
    cleared = [line for line in text if line.startswith("stp xzr, xzr, [sp, #")]
    assert len(cleared) == 8 and cleared[0].endswith("#0x30]")
    store = text.index("str w19, [sp, #0x30]")
    assert text[store + 1] == "str w20, [sp, #0x34]"
    assert text[store + 2] == "add x0, sp, #0x30"
    assert text[store + 3].startswith("bl ")


def test_the_posting_code_is_below_the_key_limit_and_has_no_phase_bits(body):
    code = body.field("ui_event_post_code")
    # The input provider hands codes up to 0x5fff to the key filters and reads bits 10 and 11
    # as the key phase (lib/input/xp5).
    assert 0x300 <= code <= 0x5fff
    assert not code & 0xc00


def test_stock_names_no_event_with_the_posting_code(body):
    first, end = body.facts["event_names"]
    code = body.field("ui_event_post_code")
    constants = set()
    registers = {}
    for i in body.image.instructions(first, end - first):
        operands = [part.strip() for part in i.op_str.split(",")]
        if i.mnemonic in ("mov", "movz") and len(operands) == 2 and operands[1].startswith("#"):
            registers[operands[0]] = int(operands[1][1:], 0)
        elif i.mnemonic == "movk" and operands[1].startswith("#"):
            shift = int(operands[2].split("#")[1], 0) if len(operands) > 2 else 0
            value = registers.get(operands[0], 0)
            registers[operands[0]] = value & ~(0xffff << shift) | int(operands[1][1:], 0) << shift
        elif i.mnemonic in ("cmp", "cmn", "sub", "subs") and operands[-1].startswith("#") and "lsl" not in i.op_str:
            constants.add(int(operands[-1][1:], 0))
        elif i.mnemonic == "cmp" and len(operands) == 3 and operands[1].startswith("#"):
            constants.add(int(operands[1][1:], 0) << int(operands[2].split("#")[1], 0))
        elif i.mnemonic == "cmp" and operands[1] in registers:
            constants.add(registers[operands[1]])
    # The routine is the one that knows stock's codes: it compares against hundreds of them.
    assert len(constants) > 200
    assert 0x5000 in constants
    assert code not in constants
    # No named code shares the posting code's upper byte, so no range test covers it either.
    assert not {value for value in constants if value >> 8 == code >> 8}


def test_the_kernel_checks_the_saved_stack_pointer_against_the_records_bounds(body):
    code = body.code(body.facts["stack_check"], 13)
    text = [f"{i.mnemonic} {i.op_str}" for i in code]
    table, entry, bounds = (body.field("stock_task_table"), body.field("stock_task_entry_bytes"),
                            body.field("stock_task_stack_bounds"))
    assert text[1] == "sub x0, x0, #1"
    assert text[2] == f"adrp x1, #{table & ~0xfff:#x}" and text[3] == f"add x1, x1, #{table & 0xfff:#x}"
    assert text[4] == f"mov x2, #{entry:#x}" and text[5] == "madd x0, x0, x2, x1"
    assert text[6] == "ldr x1, [x0, #8]"
    assert text[7] == f"ldr x2, [x0, #{bounds:#x}]" and text[8] == f"ldr x0, [x0, #{bounds + 8:#x}]"
    assert text[9:12] == ["cmp x1, x2", "ccmp x1, x0, #2, hs", "cset w0, hi"]


def test_the_running_task_and_delay_routines_wrap_the_kernel(body):
    current = [f"{i.mnemonic} {i.op_str}" for i in body.code(body.field("stock_task_current"), 5)]
    assert current[0].startswith("stp x29, x30") and current[2].startswith("bl ")
    assert current[3].startswith("ldp x29, x30") and current[4].strip() == "ret"
    delay = [f"{i.mnemonic} {i.op_str}" for i in body.code(body.field("stock_task_delay"), 7)]
    assert delay[3] == "mov w19, w0" and delay[4].startswith("cbz w0, ")
    assert delay[6].startswith("bl ")


def test_the_delay_is_in_milliseconds_and_waits_their_ticks_and_one_more(body):
    """Stock's delay hands its argument on unchanged; the kernel routine divides it, plus 9, by
    10 (the multiply-and-shift form) and adds 1 for the wait in ticks."""
    delay = body.code(body.field("stock_task_delay"), 7)
    assert f"{delay[5].mnemonic} {delay[5].op_str}" == "mov w0, w0"
    kernel = int(delay[6].op_str.lstrip("#"), 0)
    text = [f"{i.mnemonic} {i.op_str}" for i in body.code(kernel, 60)]
    assert text[4] == "mov x21, x0"
    start = text.index("add w0, w21, #9")
    assert text[start + 1 : start + 7] == [
        "mov w21, #0xcccd",
        "movk w21, #0xcccc, lsl #16",
        "umull x0, w0, w21",
        "lsr x0, x0, #0x23",
        "add w0, w0, #1",
        "str w0, [x19, #0x78]",
    ]


def test_the_kernel_time_is_a_count_of_ten_millisecond_ticks(body):
    """The clock mods read (FM_TimerClock_milliseconds) and the park count in the same ticks:
    the kernel's own millisecond routine multiplies the tick count by 10."""
    ticks = [f"{i.mnemonic} {i.op_str}" for i in body.code(body.facts["kernel_ticks"], 11)]
    assert ticks[4].startswith("adrp x1, #") and ticks[5].startswith("ldr w19, [x1, #")
    assert ticks[7] == "mov w0, w19" and ticks[10].strip() == "ret"
    text = [f"{i.mnemonic} {i.op_str}" for i in body.code(body.facts["kernel_milliseconds"], 20)]
    call = text.index(f"bl #{body.facts['kernel_ticks']:#x}")
    assert text[call + 1 : call + 3] == ["mov w1, #0xa", "mul w1, w0, w1"]


def test_a_kernel_timer_cannot_post_to_the_ui_task(body):
    """Why this provider has no timers. A kernel timer's function runs on the kernel's timer
    thread, which stock's task services refuse, or relayed on a thread with a stack of 0x400
    bytes; stock's UI message sender alone takes 0x180 bytes of stack before the kernel's send."""
    create = [f"{i.mnemonic} {i.op_str}" for i in body.code(body.facts["timer_relay_create"], 36)]
    thread = next(n for n, line in enumerate(create) if line.startswith("bl ") and n > 14)
    assert "mov w5, #0x400" in create[thread - 12 : thread]
    sender = body.code(body.field("ui_event_send"), 26)
    assert f"{sender[0].mnemonic} {sender[0].op_str}" == "stp x29, x30, [sp, #-0xb0]!"
    hand_on = int(next(i for i in sender if i.mnemonic == "bl").op_str.lstrip("#"), 0)
    through = [f"{i.mnemonic} {i.op_str}" for i in body.code(hand_on, 7)]
    assert through[0] == "stp x29, x30, [sp, #-0x10]!" and through[4] == "blr x1"
    send = body.code(body.facts["ui_message_queue_send"], 2)
    assert f"{send[0].mnemonic} {send[0].op_str}" == "stp x29, x30, [sp, #-0xc0]!"
    # The delay routine answers an error on the timer thread before it does anything.
    delay = body.code(body.field("stock_task_delay"), 7)
    kernel = [f"{i.mnemonic} {i.op_str}" for i in body.code(int(delay[6].op_str.lstrip("#"), 0), 10)]
    assert kernel[5].startswith("bl ") and kernel[8] == "cmp x1, x0" and kernel[9].startswith("b.eq ")


def test_it_defines_every_function_the_other_xp5_part_does():
    """A body's wiring links one part or the other: a function only one of them has breaks the bodies on the other."""
    plain, stock = (set(re.findall(r"^\w[\w ]*[ *](FM_Tasks_provider\w+)\([^;{]*\)\s*\{",
                                   (mod.LIBS / "tasks" / part / "provider.c").read_text(), re.M))
                    for part in ("xp5", "xp5/stock"))
    assert "FM_Tasks_providerCore" in plain and not plain - stock
