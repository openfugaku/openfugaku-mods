#!/usr/bin/env python3
"""Byte-check the selected body's core-1 job submitter and read its worker inputs.

`cpu_submit_async` (X70 0x951fac) is matched whole against the X70 body: every
word equals X70's except BL offsets, MOVW/MOVT immediates and the two
semaphore IDs it waits on (`moveq r0,#core0; movne r0,#core1`; kernel object
IDs are numbered per body, X30 one lower) and the job request's service code
(`mov r2,#code` at +0x110: X70 0x6a00, X20 0x6700). Its calls must reach the
located dispatch routines. From it come:

- the job request code,
- the core-1 worker-slot semaphore (`movne`, +0x24),
- the worker-slot table (MOVW/MOVT at +0x60 and +0xc4; the literal its slot
  scan loads, +0x158, is the table's +4 field),
- the worker buffers (MOVW/MOVT at +0xa4 and +0xe8),
- the stock completion it hands the worker (MOVW/MOVT at +0x100), itself
  matched whole: it frees the same slot table and signals the same
  semaphores through `dispatch_signal_reserved_wait`.
"""
from hashlib import sha256
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

SUBMIT, SUBMIT_BYTES = 'cpu_submit_async', 0x158
RELEASE_BYTES = 0x4c
# Masked bodies of X70 1.10 (cpu_submit_async 0x951fac, its completion 0x951b1c).
SUBMIT_SHA256 = 'ad77c173e5a77f959748f97adec7ad8c7a982dcc6582262c9bb2248f686aee94'
RELEASE_SHA256 = '7ae6eb3670dfaba0db623b8a023669c124ccc8d76be2f68ffccbcab750d0510f'
SUBMIT_SEMAPHORES = (0x20, 0x24)
SUBMIT_REQUEST = 0x110
RELEASE_SEMAPHORES = (0x3c, 0x40)
SUBMIT_CALLS = {0x3c: 'dispatch_enter_nested_critical', 0x78: 'dispatch_leave_nested_critical',
                0xbc: 'app_copy_bytes', 0xc0: 'dispatch_current_task',
                0x138: 'dispatch_send_message', 0x148: 'dispatch_leave_nested_critical'}
RELEASE_CALLS = {0x0c: 'dispatch_enter_nested_critical', 0x34: 'dispatch_leave_nested_critical',
                 0x44: 'dispatch_signal_reserved_wait'}
SLOTS_AT, BUFFERS_AT, RELEASE_AT = (0x60, 0xc4), (0xa4, 0xe8), 0x100
SLOT_LITERAL_LOAD, RELEASE_SLOTS_AT = 0x40, 0x10


def bl_target(address, word):
    if word >> 24 != 0xeb:
        return None
    offset = word & 0xffffff
    return (address + 8 + 4 * (offset - (offset & 0x800000) * 2)) & 0xffffffff


def wide(words, offset):
    low, high = words[offset // 4], words[offset // 4 + 1]
    if low & 0x0ff00000 != 0x03000000 or high & 0x0ff00000 != 0x03400000 or (low ^ high) & 0xf000:
        raise StockInputError(f'No MOVW/MOVT pair at +{offset:#x}')
    return ((high >> 4) & 0xf000 | high & 0xfff) << 16 | (low >> 4) & 0xf000 | low & 0xfff


def masked(words, semaphores, request=None):
    out = []
    for n, word in enumerate(words):
        if word >> 24 == 0xeb:
            word &= 0xff000000
        elif word & 0x0fb00000 == 0x03000000:            # MOVW/MOVT: immediate free
            word &= 0xfff0f000
        elif n * 4 in semaphores:
            word &= 0xffffff00
        elif n * 4 == request:                           # mov r2,#code: rotated immediate free
            word &= 0xfffff000
        out.append(word)
    return sha256(struct.pack(f'<{len(out)}I', *out)).hexdigest()


def body(firmware, address, size, digest, semaphores, calls, request=None):
    words = struct.unpack(f'<{size // 4}I', firmware.read(address, size))
    if masked(words, semaphores, request) != digest:
        raise StockInputError(f'{address:#x}: body differs from the X70 core-1 contract')
    for offset, name in calls.items():
        if bl_target(address + offset, words[offset // 4]) != firmware.symbol(name):
            raise StockInputError(f'{address:#x}+{offset:#x}: call does not reach {name}')
    ids = []
    for offset in semaphores:
        word = words[offset // 4]
        if word & 0x0fffff00 != 0x03a00000:
            raise StockInputError(f'{address:#x}+{offset:#x}: semaphore is not mov r0,#id')
        ids.append(word & 0xff)
    return words, tuple(ids)


def contract(firmware):
    submit = firmware.symbol(SUBMIT)
    words, semaphores = body(firmware, submit, SUBMIT_BYTES, SUBMIT_SHA256, SUBMIT_SEMAPHORES, SUBMIT_CALLS,
                             SUBMIT_REQUEST)
    code = words[SUBMIT_REQUEST // 4]
    if code & 0xfffff000 != 0xe3a02000:
        raise StockInputError(f'{submit:#x}+{SUBMIT_REQUEST:#x}: request code is not mov r2,#code')
    rotate, request = 2 * (code >> 8 & 15), code & 0xff
    request = (request >> rotate | request << (32 - rotate)) & 0xffffffff if rotate else request
    slots = {wide(words, at) for at in SLOTS_AT}
    buffers = {wide(words, at) for at in BUFFERS_AT}
    if len(slots) != 1 or len(buffers) != 1:
        raise StockInputError('Submitter builds more than one slot table or buffer array')
    slots, buffers = slots.pop(), buffers.pop()
    load = words[SLOT_LITERAL_LOAD // 4]
    if load & 0xfffff000 != 0xe59f3000:
        raise StockInputError('Submitter slot scan does not load its table literal')
    if firmware.word(submit + SLOT_LITERAL_LOAD + 8 + (load & 0xfff)) != slots + 4:
        raise StockInputError('Submitter slot scan literal is not the slot table +4')
    release = wide(words, RELEASE_AT)
    released, release_semaphores = body(firmware, release, RELEASE_BYTES, RELEASE_SHA256,
                                        RELEASE_SEMAPHORES, RELEASE_CALLS)
    if wide(released, RELEASE_SLOTS_AT) != slots or release_semaphores != semaphores:
        raise StockInputError('Completion frees another slot table or signals other semaphores')
    return dict(SEMAPHORE=semaphores[1], REQUEST=request, SLOTS=slots, BUFFERS=buffers, RELEASE=release)


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    values = contract(firmware)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'core1_target.h').write_text(
        '/* Generated by core1_target.py from the selected firmware bytes. */\n'
        '#ifndef CORE1_TARGET_H\n#define CORE1_TARGET_H\n'
        + ''.join(f'#define CORE1_{key} {value:#x}u\n' for key, value in values.items())
        + '#endif\n')
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
