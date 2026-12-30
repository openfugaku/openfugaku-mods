"""Build the camera-tested X-Processor Pro segment loader from resident RAM differences.

Static construction only: stock stage 2 loads installed firmware from flash;
three hooks install the selected resident patches as their units arrive.
Firmware addresses and evidence live in segment-loader.json and update-load-map.json.
The hook implementation is ported from xpro-lab's lab.sd_loader.payload.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import io
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

from elftools.elf.elffile import ELFFile
from tools import stock_facts
from . import image

LINE = 64
PAGE = 0x1000
MAGIC = b'XLDR'


@dataclass(frozen=True)
class Patch:
    address: int
    data: bytes
    unit: int


@dataclass(frozen=True)
class Loader:
    ffboot: bytes
    hooks: dict[str, int]
    tables: dict[str, tuple[int, int]]
    state: int


def branch(source, target, link=False):
    delta = target - source - 8
    if source % 4 or target % 4 or not -(1 << 25) <= delta < (1 << 25):
        raise ValueError('Unaligned or out-of-range A32 branch')
    return (0xeb000000 if link else 0xea000000) | ((delta // 4) & 0xffffff)


def word(data, address):
    if address % 4:
        raise ValueError('Unaligned loader word')
    return struct.unpack('<I', image.extent(data, address, 4))[0]


def segment_map(document, facts):
    """Require both pinned loader inputs to belong to one update payload."""
    mapping = document['facts']['load_map']['value']
    if 'payloads' not in mapping:
        return mapping
    matches = [
        payload for payload in mapping['payloads']
        if all(payload['dat_start'] <= part['dat_offset']
               and part['size'] > 0
               and part['dat_offset'] + part['size'] <= payload['dat_end']
               for part in (facts['stage2'], facts['ffsys']))
    ]
    if len(matches) != 1:
        raise ValueError('Loader inputs must identify exactly one update payload')
    if matches[0]['device_selector'] != facts.get('device_selector'):
        raise ValueError('Loader inputs identify a different device selector')
    return matches[0]['facts']['load_map']['value']


def load(firmware_id):
    entry, document, inverted = image.load_facts(firmware_id)
    facts = json.loads(stock_facts.firmware_file(entry, 'segment-loader.json').read_text())
    if (facts['format_version'] != 1 or facts['firmware_id'] != firmware_id
            or facts['source_sha256'] != entry['source']['sha256']):
        raise ValueError('Segment-loader facts do not identify this registered update')
    stage2 = checked_source(inverted, facts['stage2'])
    ffsys = checked_source(inverted, facts['ffsys'])
    expected(stage2, facts['stage2']['kernel_jump']['address'], facts['stage2']['kernel_jump']['word'])
    flag = facts['stage2']['boot_source_flag']
    expected(stage2, flag['address'], flag['value'])
    return facts, segment_map(document, facts), stage2, ffsys


def checked_source(inverted, spec):
    data = image.extent(inverted, spec['dat_offset'], spec['size'])
    if image.sha(data) != spec['sha256']:
        raise ValueError('Segment-loader source SHA-256 differs')
    return data


def expected(data, address, wanted):
    if word(data, address) != wanted:
        raise ValueError(f'Loader hook/flag at {address:#x} differs from expected stock word')


def ranges(mapping, early_units):
    """Only initialized early/6 units and explicitly mapped unit-7 banks."""
    result = [(u['address'], u['address'] + u['source']['decoded_size'], u['id'])
              for u in mapping['units'] if u['id'] in (*early_units, 6)]
    result += [(b['address'], b['address'] + b['size'], 7) for b in mapping['overlay_banks']]
    return sorted(result)


def diff(stock, modded, spans, gap=8):
    """Coalesce nearby changed bytes, then split at pages and initialized extents."""
    if len(stock) != len(modded):
        raise ValueError('Stock and modded resident images differ in size')
    if gap < 1:
        raise ValueError('Patch merge gap must be positive')
    import numpy as np
    changed = np.flatnonzero(np.frombuffer(stock, np.uint8) != np.frombuffer(modded, np.uint8))
    runs = []
    for at in changed.tolist():
        if runs and at - runs[-1][1] < gap:
            runs[-1][1] = at + 1
        else:
            runs.append([at, at + 1])
    patches = []
    for lo, hi in runs:
        while lo < hi:
            matches = [(end, unit) for start, end, unit in spans if start <= lo < end]
            if len(matches) != 1:
                raise ValueError(f'Difference at {lo:#x} outside a unique initialized segment')
            limit, unit = matches[0]
            end = min(hi, (lo // PAGE + 1) * PAGE, limit)
            patches.append(Patch(lo, modded[lo:end], unit))
            lo = end
    return patches


def table(patches):
    return struct.pack('<I', len(patches)) + b''.join(
        struct.pack('<II', p.address, len(p.data)) + p.data + bytes(-len(p.data) % 4)
        for p in patches)


def assemble(source, base, toolchain=None, *, prefix='arm-none-eabi-', cpu='cortex-a7'):
    """Assemble/link A32 with an explicitly supplied GNU binutils bin directory or PATH."""
    def tool(name):
        found = str(Path(toolchain) / (prefix + name)) if toolchain else shutil.which(prefix + name)
        if not found or not Path(found).is_file():
            raise ValueError('Arm GNU assembler/linker required; supply --toolchain BIN_DIRECTORY')
        return found
    assembler, linker = tool('as'), tool('ld')
    with tempfile.TemporaryDirectory(prefix='xpp-segment-loader-') as temporary:
        root = Path(temporary)
        src, obj, elf = root / 'loader.s', root / 'loader.o', root / 'loader.elf'
        src.write_text('.syntax unified\n.arch armv7-a\n.arm\n.text\n' + source)
        subprocess.run([assembler, '-mcpu=' + cpu, '-o', str(obj), str(src)], check=True, capture_output=True)
        subprocess.run([linker, '-Ttext', hex(base), '-e', hex(base), '-o', str(elf), str(obj)],
                       check=True, capture_output=True)
        parsed = ELFFile(io.BytesIO(elf.read_bytes()))
        text = parsed.get_section_by_name('.text')
        if (parsed['e_machine'] != 'EM_ARM' or text['sh_addr'] != base
                or any(s['sh_type'] in ('SHT_REL', 'SHT_RELA') and s.num_relocations()
                       for s in parsed.iter_sections())):
            raise ValueError('Unexpected loader architecture, address or unresolved relocation')
        return text.data()


def _code(early: int, seg6: int, state: int, flag: int, mapper: int) -> str:
    """Hook code, assembled in the payload reservation; starts with a branch vector (stage 2, seg6, seg7). Table addresses are absolute (identity-mapped low RAM)."""
    def const(reg, value):
        return f"movw {reg}, #{value & 0xFFFF}\n    movt {reg}, #{value >> 16}"
    return f"""
    b hook_stage2
    b hook_seg6
    b hook_seg7

hook_stage2:
    push {{r0-r12, lr}}
    {const('r4', early)}
    bl apply
    pop {{r0-r12, lr}}
    mov pc, r3

hook_seg6:
    push {{r0-r12, lr}}
    {const('r4', seg6)}
    bl apply_clean
    {const('r0', flag)}
    mov r1, #0
    str r1, [r0]
    mcr p15, 0, r0, c7, c10, 1
    mov r0, #0
    dsb
    mcr p15, 0, r0, c7, c1, 0
    mcr p15, 0, r0, c7, c1, 6
    dsb
    isb
    pop {{r0-r12, lr}}
    pop {{r4, r5, r6, r7, r8, r11, pc}}

hook_seg7:
    push {{r0-r12, lr}}
    add r11, r0, r1
    mrs r10, cpsr
    cpsid if
    dsb
    mrc p15, 0, r9, c1, c0, 0
    bic r8, r9, #1
    mcr p15, 0, r8, c1, c0, 0
    isb
    {const('r12', state)}
    ldr r4, [r12]
    ldr r5, [r12, #4]
seg7_next:
    cmp r5, #0
    beq seg7_done
    ldr r6, [r4]
    ldr r7, [r4, #4]
    add r0, r6, r7
    cmp r0, r11
    bhi seg7_done
    add r4, r4, #8
seg7_copy:
    ldrb r0, [r4], #1
    strb r0, [r6], #1
    subs r7, r7, #1
    bne seg7_copy
    add r4, r4, #3
    bic r4, r4, #3
    sub r5, r5, #1
    ldr r0, [r12, #8]
    add r0, r0, #1
    str r0, [r12, #8]
    b seg7_next
seg7_done:
    str r4, [r12]
    str r5, [r12, #4]
    dsb
    mcr p15, 0, r9, c1, c0, 0
    isb
    msr cpsr_c, r10
    pop {{r0-r12, lr}}
    {const('r12', mapper)}
    bx r12

apply:
    ldr r5, [r4], #4
apply_next:
    subs r5, r5, #1
    bxmi lr
    ldr r6, [r4], #4
    ldr r7, [r4], #4
apply_copy:
    ldrb r0, [r4], #1
    strb r0, [r6], #1
    subs r7, r7, #1
    bne apply_copy
    add r4, r4, #3
    bic r4, r4, #3
    b apply_next

apply_clean:
    ldr r5, [r4], #4
clean_next:
    subs r5, r5, #1
    bxmi lr
    ldr r6, [r4], #4
    ldr r7, [r4], #4
    bic r8, r6, #{LINE - 1}
    add r9, r6, r7
clean_copy:
    ldrb r0, [r4], #1
    strb r0, [r6], #1
    subs r7, r7, #1
    bne clean_copy
clean_line:
    mcr p15, 0, r8, c7, c10, 1
    add r8, r8, #{LINE}
    cmp r8, r9
    blo clean_line
    add r4, r4, #3
    bic r4, r4, #3
    b clean_next
"""


def build(stage2, patches, facts, *, toolchain=None):
    kernel = facts['stage2']['kernel_jump']
    flag = facts['stage2']['boot_source_flag']
    if (kernel['word'] != 0xe1a0f003
            or facts['hooks']['unit6_loaded']['word'] != 0xe8bd89f0
            or facts['hooks']['unit6_loaded']['unit'] != 6
            or facts['hooks']['unit7_map']['unit'] != 7):
        raise ValueError('Unsupported segment-loader handoff instruction family')
    if len(stage2) != facts['stage2']['size']:
        raise ValueError('Unexpected stage-2 size')
    expected(stage2, kernel['address'], kernel['word'])
    expected(stage2, flag['address'], flag['value'])
    payload, end = facts['payload']['address'], facts['payload']['end']
    if not len(stage2) <= payload < end or payload % LINE:
        raise ValueError('Invalid loader payload reservation')
    hooks = dict(stage2=payload, seg6=payload + 4, seg7=payload + 8)
    sites = [facts['hooks']['unit6_loaded']['address'], facts['hooks']['unit7_map']['address']]
    mapper = facts['hooks']['unit7_map']['call']
    early_units = facts['early_units']
    previous_end = 0
    for patch in sorted(patches, key=lambda p: p.address):
        if (not patch.data or patch.unit not in (*early_units, 6, 7)
                or patch.address < previous_end or patch.address < end
                or patch.address + len(patch.data) > 1 << 32
                or patch.address // PAGE != (patch.address + len(patch.data) - 1) // PAGE):
            raise ValueError('Invalid, overlapping or non-page-bounded segment patch')
        if any(patch.address < site + 4 and site < patch.address + len(patch.data) for site in sites):
            raise ValueError('Resident patch conflicts with loader hook')
        previous_end = patch.address + len(patch.data)
    # Sorting also establishes the unit-7 cursor's monotonic chunk contract.
    patches = sorted(patches, key=lambda p: p.address)
    groups = dict(early=[p for p in patches if p.unit in early_units] + [
        Patch(sites[0], struct.pack('<I', branch(sites[0], hooks['seg6'])), 5),
        Patch(sites[1], struct.pack('<I', branch(sites[1], hooks['seg7'], True)), 5)],
        seg6=[p for p in patches if p.unit == 6], seg7=[p for p in patches if p.unit == 7])
    code_size = len(assemble(_code(0, 0, 0, flag['address'], mapper), payload, toolchain))
    state = (payload + code_size + LINE - 1) // LINE * LINE
    tables, blobs, pos = {}, {}, state + LINE
    for name, group in groups.items():
        tables[name] = (pos, len(group))
        blobs[name] = table(group)
        pos += len(blobs[name])
    if pos > end:
        raise ValueError(f'Loader payload ends at {pos:#x}, past {end:#x}')
    code = assemble(_code(tables['early'][0], tables['seg6'][0], state, flag['address'], mapper),
                    payload, toolchain)
    if len(code) != code_size:
        raise ValueError('Loader code size depends on table addresses')
    data = bytearray(stage2) + bytes(payload - len(stage2))
    struct.pack_into('<I', data, kernel['address'], branch(kernel['address'], hooks['stage2']))
    data += code + bytes(state - payload - len(code))
    data += struct.pack('<III', tables['seg7'][0] + 4, tables['seg7'][1], 0) + MAGIC + bytes(LINE - 16)
    data += b''.join(blobs.values())
    return Loader(bytes(data), hooks, tables, state)


def from_card(firmware_id, card, *, toolchain=None):
    """Use differences from an already audited full resident card; no mod construction."""
    facts, mapping, stage2, ffsys = load(firmware_id)
    card = Path(card)
    stock = (card / 'stock-ffboot.bin').read_bytes()
    modded = (card / 'ffboot.bin').read_bytes()
    spans = ranges(mapping, facts['early_units'])
    required_size = max(end for _, end, _ in spans)
    if len(stock) != required_size:
        raise ValueError('Resident image size differs from initialized load map')
    if (card / 'ffsys.bin').read_bytes() != ffsys:
        raise ValueError('Resident card ffsys.bin differs from registered source')
    hook6, hook7 = facts['hooks']['unit6_loaded'], facts['hooks']['unit7_map']
    expected(stock, hook6['address'], hook6['word'])
    expected(stock, hook7['address'], branch(hook7['address'], hook7['call'], True))
    patches = diff(stock, modded, spans)
    result = build(stage2, patches, facts, toolchain=toolchain)
    files = {'ffboot.bin': result.ffboot, 'ffsys.bin': ffsys}
    if (card / 'FFSERV.BIN').exists():
        files['FFSERV.BIN'] = (card / 'FFSERV.BIN').read_bytes()
    manifest = dict(firmware=firmware_id, source_sha256=facts['source_sha256'],
                    builder_sha256=image.sha(Path(__file__).read_bytes()),
                    resident_stock_sha256=image.sha(stock), resident_modded_sha256=image.sha(modded),
                    facts_sha256=image.sha(json.dumps(facts, sort_keys=True).encode()),
                    hooks=result.hooks, tables=result.tables, state=result.state,
                    patches=[dict(address=p.address, size=len(p.data), unit=p.unit,
                                  sha256=image.sha(p.data)) for p in patches])
    return files, manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware_id')
    parser.add_argument('--from-card', type=Path, help='Audited resident directory with stock-ffboot.bin and ffboot.bin')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--toolchain', type=Path, help='Arm GNU bin directory (otherwise use PATH)')
    args = parser.parse_args()
    if args.from_card:
        files, manifest = from_card(args.firmware_id, args.from_card, toolchain=args.toolchain)
    else:
        facts, _, stage2, ffsys = load(args.firmware_id)
        files = {'ffboot.bin': stage2, 'ffsys.bin': ffsys}
        manifest = dict(firmware=args.firmware_id, source_sha256=facts['source_sha256'], stage2_only=True)
    manifest['files'] = {name: dict(bytes=len(data), sha256=image.sha(data)) for name, data in files.items()}
    # Require a fresh directory so companion files from an older card cannot survive.
    args.output.mkdir(parents=True, exist_ok=False)
    for name, data in files.items():
        (args.output / name).write_bytes(data)
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(json.dumps(manifest['files'], indent=2))


if __name__ == '__main__':
    main()
