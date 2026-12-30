"""EXR II loader+mods card: the stock first stage plus the mod payload, patched into RAM as it loads.

The full-image card (card.py dual-boot with --mods) holds the whole resident
RAM image. This card holds only what differs from what the update's own loader
puts in RAM from internal flash (read only):

- H0, reached through the loader's reset vector literal, runs before the stock
  loader: it copies the startup indicator, the mod regions (zero-filled, then
  their nonzero runs) and the resident hooks into place (resident_address),
  then enters the indicator, which continues at the stock loader entry.
- H1 replaces the loader's jump to the kernel (update-load-map.json handoff.branch,
  ``mov pc, r3``): it writes both kernels' and section 4's mod words and the
  H2/H3 call words, then jumps to the kernel. The stock loader has read all
  three units by then (KERNEL_JUMP_UNITS), and no kernel instruction has run.
- H2/H3 replace the application's waiting NAND reads of section 5 and of the
  overlay arena (located by tools/bringup/locators/section_loader.py from the
  checked preloaded-reader facts): each makes the stock read, then writes its
  unit's mod words. The read is complete on return (emulator evidence in
  tools/sd_boot/README.md).

The words come from the difference between the stock full image and the full
mods image, so this card reproduces the full card's code and constants. Every
hook site and every changed word is checked against firmware bytes; any
difference outside the classified ranges refuses. Static construction only.
"""
from __future__ import annotations

import json
from pathlib import Path
import struct

from decomp.tools import build_toolchain
from fujimod.recovery import RamImage
from tools import firmware_registry as registry
from . import image
from .xpp_segment_loader import assemble, branch, word

KERNEL_JUMP = 0xe1a0f003   # mov pc, r3
LINE = 64
# The units the stock loader reads before its kernel jump (locate.exr2_reload_edits: kernel0, kernel1,
# then section 4), so the kernel-jump hook writes their words. A Thumb-2 mod build changes the kernels'
# exception-return status writes (decomp/tools/mod_thumb.KERNEL_STATUS_WRITES).
KERNEL_JUMP_UNITS = ('kernel0', 'kernel1', 'section4')
ZERO, COPY = 1, 2
# Run coalescing for sparse region copies: a shorter zero gap is copied.
GAP = 32


def toolchain_directory():
    """The camera-native GNU binutils the mod builder compiles with."""
    return build_toolchain.native_root(registry.ROOT) / 'binutils/bin'


def _assemble(source, base, toolchain):
    return assemble(source, base, toolchain or toolchain_directory(),
                    prefix='arm-linux-gnueabi-', cpu='cortex-r4')


def _const(register, value):
    return f'movw {register}, #{value & 0xffff}\n    movt {register}, #{value >> 16}'


def h0_source(continue_at):
    """Power-on copier: no stack; every register and the flags are restored."""
    return f"""
h0:
    str r0, h0_r0
    adr r0, h0_regs
    stmia r0, {{r1-r12, lr}}
    mrs r1, cpsr
    str r1, h0_cpsr
    adr r4, h0_table
h0_next:
    ldmia r4!, {{r5, r6, r7}}
    cmp r5, #{ZERO}
    beq h0_zero
    cmp r5, #{COPY}
    beq h0_copy
    ldr r1, h0_cpsr
    msr cpsr_f, r1
    adr r0, h0_regs
    ldmia r0, {{r1-r12, lr}}
    ldr r0, h0_r0
    ldr pc, h0_continue
h0_zero:
    mov r0, #0
1:  subs r7, r7, #4
    strpl r0, [r6], #4
    bpl 1b
    b h0_next
h0_copy:
2:  subs r7, r7, #4
    ldrpl r0, [r4], #4
    strpl r0, [r6], #4
    bpl 2b
    b h0_next
h0_r0: .word 0
h0_cpsr: .word 0
h0_continue: .word {continue_at:#x}
h0_regs: .space 52
h0_table:
"""


def resident_source(read, tables):
    """H1/H2/H3 and the word writer; a branch vector at the start."""
    kernel, section5, overlays = tables
    def read_hook(name, table):
        return f"""
{name}:
    push {{r4, r5, r6, lr}}
    ldr r4, [sp, #16]
    sub sp, sp, #8
    str r4, [sp]
    {_const('r12', read)}
    blx r12
    add sp, sp, #8
    mov r5, r0
    {_const('r4', table)}
    bl apply
    mov r0, r5
    pop {{r4, r5, r6, pc}}
"""
    return f"""
    b hook_kernel
    b hook_section5
    b hook_overlays
hook_kernel:
    push {{r0-r4, lr}}
    {_const('r4', kernel)}
    bl apply
    pop {{r0-r4, lr}}
    mov pc, r3
{read_hook('hook_section5', section5)}
{read_hook('hook_overlays', overlays)}
apply:
    ldr r1, [r4], #4
1:  subs r1, r1, #1
    bmi 2f
    ldr r2, [r4], #4
    ldr r3, [r4], #4
    str r3, [r2]
    mcr p15, 0, r2, c7, c10, 1
    b 1b
2:  dsb
    mov r0, #0
    mcr p15, 0, r0, c7, c5, 0
    dsb
    isb
    bx lr
"""


def words_table(rows):
    return struct.pack('<I', len(rows)) + b''.join(struct.pack('<II', a, v) for a, v in rows)


def runs(data, gap=GAP):
    """Word-aligned [start, end) runs of nonzero bytes, joining zero gaps shorter than gap."""
    out = []
    for at in range(0, len(data), 4):
        if not any(data[at:at + 4]):
            continue
        if out and at - out[-1][1] < gap:
            out[-1][1] = at + 4
        else:
            out.append([at, at + 4])
    return [(lo, hi) for lo, hi in out]


def operation(op, destination, length, payload=b''):
    if destination % 4 or length % 4 or len(payload) not in (0, length):
        raise ValueError('Unaligned power-on copy operation')
    return struct.pack('<III', op, destination, length) + payload


def check_in_place(table, at):
    """Refuse power-on operations that write a byte of the stream H0 has still to read: the stream is
    read in place from RAM `at` onward (the ROM loads the card at RAM 0)."""
    end, offset = at + len(table), 0
    while True:
        op, destination, length = struct.unpack_from('<III', table, offset)
        offset += 12
        if op not in (ZERO, COPY):
            return
        payload = at + offset
        written = (destination, destination + length)
        after = payload + (length if op == COPY else 0)
        if written[0] < end and after < written[1]:
            raise ValueError(f'Power-on operation to {destination:#x}+{length:#x} overwrites the unread '
                             f'operations at {after:#x}..{end:#x}')
        if op == COPY and payload < destination < payload + length:
            raise ValueError(f'Power-on copy to {destination:#x} overwrites its own unread payload')
        if op == COPY:
            offset += length


def _layout(manifest, name):
    rows = [r for r in manifest['layout'] if r['name'] == name]
    if len(rows) != 1:
        raise ValueError('Image layout lacks one ' + name + ' row')
    return int(rows[0]['ram'], 16), int(rows[0]['end'], 16)


def mod_target(name):
    return json.loads((registry.ROOT / 'decomp/mods/targets' / f'{name}.json').read_text())


def lent_ranges(target):
    """The fixed ranges lib/memory lends to mods at run time (its EXR II provider's memory_spare fields)."""
    rows = [(int(target.get(f'memory_spare_start_{i}', '0'), 0), int(target.get(f'memory_spare_end_{i}', '0'), 0))
            for i in range(3)]
    return [(lo, hi) for lo, hi in rows if hi > lo]


def resident_address(size, tail, target, occupied):
    """Where the resident hooks go: the unused tail (start, end) of the mod region, or another region the
    target declares when lib/memory lends the tail. The lender skips only what the mod build linked, so a
    mod's block would overwrite hooks there before they run (X70: section 5 loads after mods start).
    lib/memory-guard's fill of an unlent tail is no conflict: it arms at FM_BootBackground, after the overlay
    loader's only call (section_loader.locate refuses a second caller) has returned from the last hook.
    occupied: the (start, end) ranges the image, its BSS and the emitted mod regions use."""
    taken = [*occupied, *lent_ranges(target)]
    declared = [(int(r['address'], 0), int(r['address'], 0) + int(r['size'], 0)) for r in target['regions']]
    for lo, hi in [tail, *declared]:
        if lo + size <= hi and not any(a < lo + size and lo < b for a, b in taken):
            return lo
    raise ValueError(f'No unlent region of the target holds the {size:#x}-byte resident hooks')


def read_sites(firmware_id, stock):
    """(read routine, section-5 read call, overlay read call), each a checked bl in the stock image."""
    from tools.bringup.locators.firmware_image import FirmwareImage
    from tools.bringup.locators.section_loader import locate
    roles = locate(FirmwareImage(firmware_id))
    calls = {}
    for name, site in (('section5', roles['section5_reader_site']), ('overlays', roles['reader_site'])):
        targets = {}
        at = site + 12
        branch_at = site + 8
        bne = word(stock, branch_at)
        if bne >> 24 != 0x1a:
            raise ValueError(f'{name} loader has no preloaded-path bne at {branch_at:#x}')
        end = branch_at + 8 + (((bne & 0xffffff) ^ 0x800000) - 0x800000) * 4
        while at < end:
            value = word(stock, at)
            if value >> 24 == 0xeb:
                target = at + 8 + (((value & 0xffffff) ^ 0x800000) - 0x800000) * 4
                targets.setdefault(target, []).append(at)
            at += 4
        calls[name] = targets
    common = set(calls['section5']) & set(calls['overlays'])
    if len(common) != 1:
        raise ValueError('Section-5 and overlay loaders share no unique flash read routine')
    read = common.pop()
    sites = []
    for name in ('section5', 'overlays'):
        if len(calls[name][read]) != 1:
            raise ValueError(f'{name} loader calls its flash read more than once')
        site = calls[name][read][0]
        # The waiting read passes 1 as its stack argument: mov r3, #1; str r3, [sp].
        if not any(word(stock, a) == 0xe3a03001 and word(stock, a + 4) == 0xe58d3000
                   for a in range(site - 32, site, 4)):
            raise ValueError(f'{name} read at {site:#x} is not the waiting form')
        sites.append(site)
    return read, *sites


def _hex(value):
    if isinstance(value, dict):
        return {k: _hex(v) for k, v in value.items()}
    if isinstance(value, list):
        return [_hex(v) for v in value]
    return hex(value) if isinstance(value, int) else value


def build(firmware_id, mods, *, toolchain=None):
    """(RamImage of ffboot.bin, document, inverted) for card.write."""
    from . import card
    full, document, inverted = card.build(firmware_id, 'sd-boot-v1-dual-boot', mods=mods)
    stock, _, _ = image.build(firmware_id, 'full')
    facts = document['facts']
    loader_size = facts['load_map']['value']['loader_size']
    kernel_jump = facts['handoff']['value']['branch']
    if word(stock.data, kernel_jump) != KERNEL_JUMP:
        raise ValueError(f'Loader kernel jump at {kernel_jump:#x} is not mov pc, r3')
    reload = {e['address'] for e in facts['flash_reads']['value']['reload_edits']}
    reserved = full.manifest['reserved_ram']
    if len(reserved) != 1 or reserved[0]['name'] != 'SD startup indicator':
        raise ValueError('Expected exactly the SD startup indicator reservation')
    indicator = reserved[0]['address'], reserved[0]['end']
    read, section5_site, overlay_site = read_sites(firmware_id, stock.data)
    sections = {name: _layout(stock.manifest, name) for name in (*KERNEL_JUMP_UNITS, 'section5', 'overlays')}
    selection = full.manifest['mods']
    regions = [(int(r['address'], 16), r['size'] if isinstance(r['size'], int) else int(r['size'], 0))
               for r in selection['regions']]
    mod_manifest = json.loads((Path(mods) / 'manifest.json').read_text())
    region = mod_manifest['region']
    tail = (int(region['address'], 16) + int(region['used'], 16) + LINE - 1) // LINE * LINE
    tail_end = int(region['address'], 16) + int(region['size'], 16)

    # Classify every changed word of the full card against the stock full image.
    old, new = stock.data, full.data
    if len(new) < len(old):
        raise ValueError('Full card image is shorter than the stock image')
    old = old + bytes(len(new) - len(old))
    import numpy as np
    changed = np.flatnonzero((np.frombuffer(old, '<u4') != np.frombuffer(new, '<u4'))).tolist()
    loader_edits, words = [], {name: [] for name in sections}
    for index in changed:
        at = index * 4
        value = struct.unpack_from('<I', new, at)[0]
        if at in reload:
            raise ValueError(f'Mod build changes the reload-edit word at {at:#x}')
        if at < loader_size:
            loader_edits.append((at, value))
        elif indicator[0] <= at < indicator[1]:
            continue            # copied whole by H0
        elif any(lo <= at < lo + size for lo, size in regions):
            continue            # copied whole by H0
        else:
            unit = [name for name, (lo, hi) in sections.items() if lo <= at < hi]
            if len(unit) != 1:
                raise ValueError(f'Changed word at {at:#x} is outside every patched section')
            words[unit[0]].append((at, value))
    entry_edits = [(at, value) for at, value in loader_edits if value == indicator[0]]
    if len(entry_edits) != 1:
        raise ValueError('Loader has no unique startup-indicator entry literal')
    entry_literal = entry_edits[0][0]
    sites = (kernel_jump, section5_site, overlay_site)
    for name, rows in words.items():
        for at, _ in rows:
            if at in sites:
                raise ValueError(f'Mod word at {at:#x} conflicts with a loader hook')
    for site in (section5_site, overlay_site):
        if not sections['section4'][0] <= site < sections['section4'][1]:
            raise ValueError('Flash read hook site is outside section 4')

    # Resident blob: hooks then their word tables.
    probe = _assemble(resident_source(read, (0, 0, 0)), tail, toolchain)
    rows_count = sum(len(rows) for rows in words.values()) + 2          # and the two read-call hooks
    size = (len(probe) + 3) // 4 * 4 + 3 * 4 + 8 * rows_count
    occupied = [_layout(stock.manifest, row['name']) for row in stock.manifest['layout']]
    occupied += [indicator, *((lo, lo + length) for lo, length in regions)]
    tail = resident_address(size, (tail, tail_end), mod_target(mod_manifest['target']), occupied)
    tables_at = (tail + len(probe) + 3) // 4 * 4
    hook5, hook_overlay = tail + 4, tail + 8
    kernel_rows = [row for name in KERNEL_JUMP_UNITS for row in words[name]] + [
        (section5_site, branch(section5_site, hook5, True)),
        (overlay_site, branch(overlay_site, hook_overlay, True))]
    blobs = [words_table(kernel_rows), words_table(words['section5']), words_table(words['overlays'])]
    addresses, at = [], tables_at
    for blob in blobs:
        addresses.append(at)
        at += len(blob)
    if at != tail + size:
        raise ValueError(f'Resident hooks end at {at:#x}, not at the {tail + size:#x} their place was chosen for')
    code = _assemble(resident_source(read, addresses), tail, toolchain)
    if len(code) != len(probe):
        raise ValueError('Resident hook size depends on table addresses')
    resident = code + bytes(tables_at - tail - len(code)) + b''.join(blobs)

    # Power-on operations: each mod region (zero, then nonzero runs), resident hooks, then the indicator.
    # The ROM loads ffboot.bin at RAM 0 and H0 reads its operations in place, so an operation must never
    # write the operations still to be read: the indicator (0x103000 on the X30) lies inside a card past
    # about 1 MiB, so it is written last, from the end of the stream, and every destination is checked.
    table = b''
    for lo, size in regions:
        data = new[lo:lo + size]
        table += operation(ZERO, lo, (size + 3) // 4 * 4)
        for a, b in runs(data):
            table += operation(COPY, lo + a, b - a, data[a:b])
    table += operation(COPY, tail, len(resident), resident)
    table += operation(COPY, indicator[0], indicator[1] - indicator[0], new[indicator[0]:indicator[1]])
    table += struct.pack('<III', 0, 0, 0)
    h0 = _assemble(h0_source(indicator[0]), loader_size, toolchain)
    check_in_place(table, loader_size + len(h0))

    # The stock first stage (the loader plan: no reload edits) with the full card's other loader edits.
    first_stage = image.build(firmware_id, 'loader')[0].data
    if len(first_stage) != loader_size or any(word(first_stage, e['address']) != e['old'] for e in
                                              facts['flash_reads']['value']['reload_edits'] if e['address'] < loader_size):
        raise ValueError('Stock first stage differs from its located size or reload-edit words')
    data = bytearray(first_stage)
    for at, value in loader_edits:
        struct.pack_into('<I', data, at, value)
    struct.pack_into('<I', data, entry_literal, loader_size)
    struct.pack_into('<I', data, kernel_jump, branch(kernel_jump, tail))
    data += h0 + table
    hooks = dict(power_on=loader_size, entry_literal=entry_literal, kernel=dict(site=kernel_jump, hook=tail),
                 section5=dict(site=section5_site, hook=hook5), overlays=dict(site=overlay_site, hook=hook_overlay),
                 read=read, resident=[tail, tail + len(resident)],
                 tables=dict(zip(('kernel', 'section5', 'overlays'), addresses)))
    manifest = dict(full.manifest, bytes=len(data), sha256=image.sha(bytes(data)), variant='loader-mods',
                    loader_mods=dict(hooks=_hex(hooks),
                                     words={name: len(rows) for name, rows in words.items()},
                                     full_image_sha256=image.sha(full.data), stock_image_sha256=image.sha(stock.data),
                                     builder_sha256=image.sha(Path(__file__).read_bytes())))
    manifest.pop('loader_patches', None)
    return RamImage(bytes(data), manifest), document, inverted
