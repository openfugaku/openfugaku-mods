"""Checked display and VGLIB layouts consumed by the compositor library.

This locator proves static ABI relationships from complete stock bodies and
their data tables. It does not establish display latch timing or runtime
behavior.
"""
from hashlib import sha256
import struct

from .corpus import Corpus
from .instruction_contract import matched_routine
from . import menu_completion
from tools.corpus import open_index


SOURCE = 'x70-110'
TARGETS = {'xe2-411', 'xe2s-111', 'x30-103', 'x100t-111', 'xt1-552', 'xt10-131'}
# Bodies with the earlier VGLIB, whose layout differs (compositor_layout_early.py).
EARLY_TARGETS = {'x20-103'}
INPUT_STRIDE = 0x23c
SURFACE_TABLE_HASHES = {
    SOURCE: 'df7ba160f0be26a220912c176aead02feb2a306f213528e05b1b01f2e53ae6bb',
    'xe2-411': '0cb313a72ef4d62d3885b68c56ad990fd91c4feeca2db63d67f6c68637ceed7d',
    'xe2s-111': '0cb313a72ef4d62d3885b68c56ad990fd91c4feeca2db63d67f6c68637ceed7d',
    'x30-103': '0cb313a72ef4d62d3885b68c56ad990fd91c4feeca2db63d67f6c68637ceed7d',
    'x100t-111': '0cb313a72ef4d62d3885b68c56ad990fd91c4feeca2db63d67f6c68637ceed7d',
    'xt1-552': 'b20ba16a158aaadde57d713ae6707d0bfeced4e8a41d02f454dbf503e721d38d',
    'xt10-131': '0cb313a72ef4d62d3885b68c56ad990fd91c4feeca2db63d67f6c68637ceed7d',
}
PARAMETER_TABLE_HASHES = {
    SOURCE: '5ae968448ff15b20136510c02b5b8a2a9c4dd90726bb954c61d9ffe6db68f6b3',
    'xe2-411': '2071c1fa6d1f9c954842990901500bcbcd67956434c53f2be0009b23ebe2e6be',
    'xe2s-111': '2071c1fa6d1f9c954842990901500bcbcd67956434c53f2be0009b23ebe2e6be',
    'x30-103': 'c99c5afce390f0f2c05786cd5ecda7fe9c162ddf5f45e438eb0aab310b7c5452',
    'x100t-111': '2a777e3492004c0e3d6e8afd6658e6a6f12a162745938f16559fc41503dfde83',
    'xt1-552': 'f1b35b948f34ac16320594897c912c17aad6737076b55f2edd1c1a403f4875f0',
    'xt10-131': '769c8f929d2e1bc7f77c4018f85ee793cde6155ee5440f640c3706fbfbe1b990',
}
DISPLAY_FUNCTIONS = (
    'display_set_item_configuration',
    'display_write_range_packet',
    'display_set_range_enabled',
    'display_adjust_coordinates',
    'display_write_group_options',
    'display_save_context',
    'display_read_output_dimensions',
    'display_load_output_preset',
)
RENDER_FUNCTIONS = (
    'render_manage_surface',
    'vglib_task',
    'render_dispatch_transition',
    'render_stage_index',
    'render_next_buffer',
)
MMIO_BASES = (0xfff6b000, 0xfff6e000)
WINDOW_REGISTERS = (0x44, 0x54, 0x64, 0x74, 0x94, 0xa4, 0xb4, 0xc4)
PUBLICATION_REGISTERS = (
    0x00, 0x04, 0x08, 0x34, 0x40, 0xe0, 0xe4,
    0x44, 0x54, 0x64, 0x74, 0x94, 0xa4, 0xb4, 0xc4,
)
_RANGE = 0x20000000
EXPECTED_STOCK_OUTPUT_MAXIMA = {
    SOURCE: (1280, 720),
    'xe2-411': (1280, 768),
    'xe2s-111': (1280, 768),
    'x30-103': (1280, 768),
    'x100t-111': (1280, 768),
    'xt1-552': (1280, 768),
    'xt10-131': (1280, 768),
}
EXPECTED_PRESET_DIMENSION_STORES = {
    SOURCE: 6,
    'xe2-411': 7,
    'xe2s-111': 7,
    'x30-103': 7,
    'x100t-111': 7,
    'xt1-552': 7,
    'xt10-131': 7,
}
OUTPUT_MODE_TABLE_HASHES = {
    SOURCE: '75feeb52b9b6f83fb5056bac4fc452d4afb849d40cc2036ddcd9d7aabf40028f',
    'xe2-411': '437e9a316fce48a6378a3cfe846fe4cba9a8bb732d632610ec135e600134497f',
    'xe2s-111': '437e9a316fce48a6378a3cfe846fe4cba9a8bb732d632610ec135e600134497f',
    'x30-103': '0005f926f1fd50894f3de3e88e290ba55bf8ed631999ff983f43d42726df9aec',
    'x100t-111': '4a6beada90ea07bfa1334cbbaf7d68253db369e10d500cb03cbf70e6b41bff71',
    'xt1-552': '5d56250826e7ad08a9928cc34f127597049f3512d289a2cb444f6a10dfbb2ae8',
    'xt10-131': 'e7301ddae0ecd6035c258dbb4644dafd1f0e2c41d9a2d001be154736da70f587',
}
ALPHA_DISPATCH_TABLE_HASHES = {
    SOURCE: 'daabf09776ce212a2a82e968a68b87b4d9195ed958f794d135c0d514044eb857',
    'xe2-411': '087bd912ce3e78ddd60b6b52ea0c55158d18c0d95de4bfc3c69edd1c11a38791',
    'xe2s-111': '087bd912ce3e78ddd60b6b52ea0c55158d18c0d95de4bfc3c69edd1c11a38791',
    'x30-103': '73eb82263b89e710d425dda29e1c957009ef1a7d6538947fdf7b648489f03215',
    'x100t-111': 'eced9264c609df1ededf0ac1c46da9333ec5e26a0272bdaa9fdba7ae4bc12827',
    'xt1-552': '6b5d9df9dc96781a2877fd5d0282ea7adf632eeeaeae4015e47d686035e78792',
    'xt10-131': '99caa2f2bf19b0cc1c3f7663cadd7a5f0db41a65f0899cd8e4316a8415734443',
}
OUTPUT_PRESET_TABLE_HASHES = {
    SOURCE: '12bbeec952b89a1f9280585bc87c9076e55f01d0d51b6e24dc4b2c995e0f5eba',
    'xe2-411': 'c9344620228e183df4a0032b367eed16200e7cf5c9ca6ff0e2320e4084cd62a7',
    'xe2s-111': 'c9344620228e183df4a0032b367eed16200e7cf5c9ca6ff0e2320e4084cd62a7',
    'x30-103': '82985e8d0d41bd50c1fb455fe8047731e23c88fc81bfdc93ffdce9678daff4df',
    'x100t-111': '9799272fd42e6148af654b26f9e2a99f93260f16077daece8c569e1e24ec267e',
    'xt1-552': '696a54c3047c64c20d31a4397ef776534ab6fdeca658fcb4fd44ca5a4058026d',
    'xt10-131': '9a8f3edc9802153f2fc06b89dcca92f4359635c07d42f1fb08d59722bb75c676',
}


def _pin(view, entry, label):
    ranges = tuple(view.function_ranges(entry))
    if (not ranges or ranges[0][0] != entry
            or any(lo >= hi for lo, hi in ranges)
            or any(left[1] > right[0] for left, right in zip(ranges, ranges[1:]))):
        raise ValueError(label + ' has no complete, ordered function body')
    raw = b''.join(view.read(lo, hi - lo) for lo, hi in ranges)
    return dict(entry=entry, ranges=[list(row) for row in ranges], size=len(raw),
                sha256=sha256(raw).hexdigest())


def _source_member(source, name):
    rows = source.families.find(name, firmware=SOURCE, unit='main')
    if len(rows) != 1:
        raise ValueError('Compositor source function is not uniquely indexed: ' + name)
    return rows[0]


def _peer_entry(source, target_id, name):
    source_row = _source_member(source, name)
    peers = [row for row in source.families.members(source_row['family'], firmware=target_id)
             if row['key']['unit'] == 'main']
    if len(peers) != 1:
        raise ValueError('Compositor function has no unique target peer: ' + name)
    return source_row['key']['address'], peers[0]['key']['address']


def _match_ranges(source, target, source_entry, target_entry, label):
    source_ranges = tuple(source.function_ranges(source_entry))
    target_ranges = tuple(target.function_ranges(target_entry))
    if len(source_ranges) != len(target_ranges):
        raise ValueError(label + ' source and target body boundaries differ')
    for (source_lo, source_hi), (target_lo, target_hi) in zip(source_ranges, target_ranges):
        if source_hi - source_lo != target_hi - target_lo:
            raise ValueError(label + ' source and target body lengths differ')
        found, _ = matched_routine(target, target.regions, source_lo, source_hi - source_lo)
        if found != target_lo:
            raise ValueError(label + ' source instruction contract differs from target')


def _paired(source, target, name, *, compare=True):
    source_entry, target_entry = _peer_entry(source, target.entry['id'], name)
    source_pin = _pin(source, source_entry, 'Source ' + name)
    target_pin = _pin(target, target_entry, 'Target ' + name)
    if compare:
        _match_ranges(source, target, source_entry, target_entry, name)
    return source_entry, target_entry, source_pin, target_pin


def _reg(ins, index=0):
    if len(ins.operands) <= index or ins.operands[index].type != 1:
        return None
    return ins.reg_name(ins.operands[index].reg)


def _imm(ins, index=1):
    if len(ins.operands) <= index or ins.operands[index].type != 2:
        return None
    return ins.operands[index].imm


def _pair_at(view, entry, offset, register, description):
    code = view.instructions(entry + offset, 8)
    if (len(code) != 2 or code[0].mnemonic != 'movw' or code[1].mnemonic != 'movt'
            or _reg(code[0]) != register or _reg(code[1]) != register
            or _imm(code[0]) is None or _imm(code[1]) is None):
        raise ValueError(description + ' pointer construction differs')
    return _imm(code[0]) | (_imm(code[1]) << 16), [code[0].address, code[1].address]


def _memory_offset(ins, mnemonic, base, offset):
    if ins.mnemonic != mnemonic or len(ins.operands) != 2 or ins.operands[1].type != 3:
        return False
    mem = ins.operands[1].mem
    return ins.reg_name(mem.base) == base and mem.disp == offset and not mem.index


def _has_memory(view, ranges, mnemonic, base, offset):
    return any(_memory_offset(ins, mnemonic, base, offset)
               for lo, hi in ranges for ins in view.instructions(lo, hi - lo))


def _has_base_add(view, ranges, destination, base, offset):
    for lo, hi in ranges:
        for ins in view.instructions(lo, hi - lo):
            if (ins.mnemonic == 'add' and len(ins.operands) == 3
                    and [_reg(ins, index) for index in range(2)] == [destination, base]
                    and _imm(ins, 2) == offset):
                return True
    return False


def _wide_constant(view, entry, ranges, *, register, stride, base_register):
    candidates = []
    for lo, hi in ranges:
        code = view.instructions(lo, hi - lo)
        for index in range(len(code) - 3):
            low, high, scale, multiply = code[index:index + 4]
            if (low.mnemonic != 'movw' or high.mnemonic != 'movt'
                    or _reg(low) != base_register or _reg(high) != base_register
                    or _reg(scale) != register or scale.mnemonic != 'mov'
                    or _imm(scale) != stride or multiply.mnemonic != 'mla'
                    or [_reg(multiply, i) for i in range(4)]
                    != [register, register, 'r7', base_register]):
                continue
            candidates.append((_imm(low) | (_imm(high) << 16), low.address))
    if len(candidates) != 1:
        raise ValueError('Display saved-bank base/stride construction is ambiguous')
    return candidates[0]


def _display_contexts(view, entry, *, input_stride=INPUT_STRIDE):
    ranges = tuple(view.function_ranges(entry))
    runtime, runtime_sites = _pair_at(view, entry, 0x10, 'r3', 'Display runtime bank')
    runtime_code = view.instructions(entry + 0x18, 8)
    if (len(runtime_code) != 2 or runtime_code[0].mnemonic != 'mov'
            or _reg(runtime_code[0]) != 'r8' or _imm(runtime_code[0]) != 0x58
            or runtime_code[1].mnemonic != 'mla'
            or [_reg(runtime_code[1], i) for i in range(4)] != ['r8', 'r8', 'r0', 'r3']
            or not _has_memory(view, ranges, 'ldr', 'r8', 0x0c)):
        raise ValueError('Display runtime context stride/processing field differs')

    inputs, input_sites = _pair_at(view, entry, 0x34, 'r3', 'Display input bank')
    input_code = view.instructions(entry + 0x3c, 8)
    if (len(input_code) != 2 or input_code[0].mnemonic != 'mov'
            or _reg(input_code[0]) != 'sl' or _imm(input_code[0]) != input_stride
            or input_code[1].mnemonic != 'mla'
            or [_reg(input_code[1], i) for i in range(4)] != ['sl', 'sl', 'r0', 'r3']):
        raise ValueError('Display input context stride differs')
    if not _has_base_add(view, ranges, 'r0', 'sl', 0x14):
        raise ValueError('Display input group-values field is not consumed by native apply')
    for offset in (0x34, 0x38, 0x3c):
        if not _has_memory(view, ranges, 'ldr', 'sl', offset):
            raise ValueError(f'Display input field {offset:#x} is not consumed by native apply')

    saved, saved_site = _wide_constant(view, entry, ranges, register='r4',
                                       stride=0x1a4, base_register='r3')
    if not (0 < runtime < _RANGE and 0 < inputs < _RANGE and 0 < saved < _RANGE):
        raise ValueError('Display bank base escapes mapped RAM')
    if len({runtime, inputs, saved}) != 3:
        raise ValueError('Display context banks alias one another')
    return dict(banks={
        'runtime': dict(base=runtime, stride=0x58,
                        fields=dict(processing=0x0c, initialized=0x54)),
        'input': dict(base=inputs, stride=input_stride,
                      fields=dict(group_values=0x14, vertical_offset=0x34,
                                  horizontal_offset=0x38, flags=0x3c)),
        'saved': dict(base=saved, stride=0x1a4,
                      fields=dict(graphics_words=[0, 4, 8], group_base=0x50,
                                  group_stride=0x4c, enabled_mask=0x54,
                                  item_configuration=0x64, item_stride=0x10)),
    }, sites=dict(runtime=runtime_sites, input=input_sites, saved=saved_site))


def _surface_table_pointer(view, entry, *, instructions=None):
    if instructions is None:
        ranges = view.function_ranges(entry)
        instructions = [ins for lo, hi in ranges for ins in view.instructions(lo, hi - lo)]
    candidates = []
    for index in range(len(instructions) - 2):
        low, high, row = instructions[index:index + 3]
        if (low.mnemonic == 'movw' and high.mnemonic == 'movt'
                and _reg(low) == 'r3' and _reg(high) == 'r3'
                and len(row.operands) == 3 and row.operands[2].type == 1
                and row.mnemonic == 'add'
                and [_reg(row, i) for i in range(3)] == ['r6', 'r3', 'r5']
                and row.operands[2].shift.value == 4):
            candidates.append((_imm(low) | (_imm(high) << 16), low.address))
    if len(candidates) != 1:
        raise ValueError('VGLIB surface table pointer is missing or ambiguous')
    return candidates[0]


def _surface_table(view, entry):
    ranges = tuple(view.function_ranges(entry))
    code = [ins for lo, hi in ranges for ins in view.instructions(lo, hi - lo)]
    table, pointer_site = _surface_table_pointer(view, entry, instructions=code)
    if (not any(ins.mnemonic == 'ldrh' and _reg(ins) == 'r1' and
                _memory_offset(ins, 'ldrh', 'r6', 0) for ins in code)
            or not any(ins.mnemonic == 'ldrh' and _reg(ins) == 'r2' and
                _memory_offset(ins, 'ldrh', 'r6', 2) for ins in code)
            or not any(_memory_offset(ins, 'ldr', 'r6', 0x0c) for ins in code)
            or not any(_memory_offset(ins, 'ldr', 'r3', 4) and _reg(ins) == 'sl' for ins in code)
            or not any(ins.mnemonic == 'add' and _reg(ins) == 'r4'
                       and _reg(ins, 1) == 'r4' and _imm(ins, 2) == 4 for ins in code)
            or not any(ins.mnemonic == 'cmp' and _reg(ins) == 'r4'
                       and _imm(ins, 1) == 8 for ins in code)):
        raise ValueError('VGLIB surface consumer field/stride contract differs')
    raw = view.read(table, 6 * 16)
    table_hash = sha256(raw).hexdigest()
    if table_hash != SURFACE_TABLE_HASHES[view.entry['id']]:
        raise ValueError('VGLIB surface table bytes differ from the checked model table')
    records = [struct.unpack_from('<HHIII', raw, index * 16) for index in range(6)]
    if any(not width or not height for width, height, *_ in records):
        raise ValueError('VGLIB surface table has an empty dimension record')
    if not 0 < table < _RANGE or table & 3:
        raise ValueError('VGLIB surface table is outside mapped RAM')
    return dict(address=table, count=6, stride=16, size=96,
                fields=dict(width=0, height=2, buffers=[4, 8], allocation=12),
                records=[dict(width=row[0], height=row[1], buffers=list(row[2:4]),
                              allocation=row[4]) for row in records],
                sha256=table_hash, pointer_site=pointer_site)


def _parameter_table(view, task_entry):
    ranges = tuple(view.function_ranges(task_entry))
    code = [ins for lo, hi in ranges for ins in view.instructions(lo, hi - lo)]
    choices = []
    for index in range(len(code) - 3):
        compare, branch = code[index:index + 2]
        if compare.mnemonic != 'cmp' or _reg(compare) != 'r3' or _reg(compare, 1) != 'r2':
            continue
        if index == 0 or code[index - 1].mnemonic != 'movw' or _reg(code[index - 1]) != 'r2' or _imm(code[index - 1]) != 0x5902:
            continue
        if branch.mnemonic != 'beq' or not branch.operands or branch.operands[0].type != 2:
            continue
        destination = branch.operands[0].imm
        block = [ins for ins in code if destination <= ins.address < destination + 0x40]
        for pos in range(len(block) - 2):
            low, high, store = block[pos:pos + 3]
            if (low.mnemonic == 'movw' and high.mnemonic == 'movt'
                    and _reg(low) == 'r0' and _reg(high) == 'r0'
                    and store.mnemonic == 'str' and _reg(store) == 'r0'
                    and _memory_offset(store, 'str', 'r4', 0x48)):
                choices.append((_imm(low) | (_imm(high) << 16), low.address,
                                compare.address, destination))
    if len(choices) != 1:
        raise ValueError('VGLIB parameter-transition table selection is missing or ambiguous')
    address, pointer_site, compare_site, branch_target = choices[0]
    raw = view.read(address, 24)
    table_hash = sha256(raw).hexdigest()
    if table_hash != PARAMETER_TABLE_HASHES[view.entry['id']]:
        raise ValueError('VGLIB parameter-transition table bytes differ from the checked model table')
    command, state, action, *terminator = struct.unpack('<6I', raw)
    if (command != 0x5902 or state != 0 or terminator != [0xffffffff, 0xffffffff, 0]):
        raise ValueError('VGLIB parameter-transition table rows differ')
    return dict(address=address, size=24, sha256=table_hash,
                action=action, action_slot=8, record_stride=12,
                sites=dict(pointer=pointer_site, command_compare=compare_site,
                           command_branch=branch_target))


def _direct_calls(view, entry):
    return [ins.operands[0].imm for lo, hi in view.function_ranges(entry)
            for ins in view.instructions(lo, hi - lo)
            if ins.mnemonic == 'bl' and len(ins.operands) == 1 and ins.operands[0].type == 2]


def _dispatch_contract(view, entry, render_base):
    ranges = tuple(view.function_ranges(entry))
    code = [ins for lo, hi in ranges for ins in view.instructions(lo, hi - lo)]
    base_candidates = []
    for i in range(len(code) - 3):
        low, high, transitions, count = code[i:i + 4]
        if (low.mnemonic == 'movw' and high.mnemonic == 'movt'
                and _reg(low) == 'r3' and _reg(high) == 'r3'
                and transitions.mnemonic == 'ldr' and _reg(transitions) == 'r8'
                and _memory_offset(transitions, 'ldr', 'r3', 0x48)
                and count.mnemonic == 'ldr' and _reg(count) == 'r7'
                and _memory_offset(count, 'ldr', 'r3', 0x44)):
            base_candidates.append(_imm(low) | (_imm(high) << 16))
    if base_candidates != [render_base]:
        raise ValueError('VGLIB dispatcher transition fields disagree with render-state proof')
    loads = [ins for ins in code if ins.mnemonic == 'ldr' and _reg(ins) == 'r3'
             and _memory_offset(ins, 'ldr', 'r4', 8)]
    calls = [ins for ins in code if ins.mnemonic == 'blx' and _reg(ins) == 'r3']
    advances = [ins for ins in code if ins.mnemonic == 'add' and _reg(ins) == 'r4'
                and _reg(ins, 1) == 'r4' and _imm(ins, 2) == 0x0c]
    if len(loads) != 1 or len(calls) != 1 or len(advances) != 1:
        raise ValueError('VGLIB dispatcher action slot or record stride differs')
    return dict(render_state=render_base, transition_table_offset=0x48,
                transition_count_offset=0x44, action_offset=8, record_stride=12,
                action_load=loads[0].address, action_call=calls[0].address,
                record_advance=advances[0].address)


def _render_consumer_contract(view, task_entry, action_entry, render_manage_entry,
                              render_next_entry, render_base,
                              surface_objects_field):
    """Prove the render-state fields used by the action compositor ABI.

    The parameter-table action is the native consumer for the staged surface
    rows and waiter retirement. Keep its complete function body in the caller's
    proof and bind these offsets to the actual action's register/dataflow shape.
    """
    task_ranges = tuple(view.function_ranges(task_entry))
    task_code = [ins for lo, hi in task_ranges for ins in view.instructions(lo, hi - lo)]
    task_constants = [row for row in view.constants(
        task_entry, sum(hi - lo for lo, hi in task_ranges))
        if row['value'] == render_base]
    task_bindings = []
    for row in task_constants:
        if row['register'] != 'r3' or len(row['instructions']) != 1:
            continue
        load_address = row['instructions'][0]
        load_indices = [index for index, ins in enumerate(task_code)
                        if ins.address == load_address and ins.mnemonic == 'ldr'
                        and _reg(ins) == 'r3']
        copy_indices = [index for index, ins in enumerate(task_code)
                        if ins.mnemonic == 'mov' and _reg(ins) == 'r4'
                        and _reg(ins, 1) == 'r3' and ins.address > load_address]
        for load_index in load_indices:
            for copy_index in copy_indices:
                if copy_index <= load_index:
                    continue
                span = task_code[load_index + 1:copy_index]
                writes_r3 = any('r3' in {ins.reg_name(reg)
                                         for reg in ins.regs_access()[1]}
                                for ins in span)
                transfers = [ins for ins in span
                             if 'pc' in {ins.reg_name(reg)
                                         for reg in ins.regs_access()[1]}]
                interior = {ins.address for ins in task_code[load_index + 1:copy_index + 1]}
                incoming = any(
                    'pc' in {ins.reg_name(reg) for reg in ins.regs_access()[1]}
                    and ins.operands and ins.operands[0].type == 2
                    and ins.operands[0].imm in interior
                    for ins in task_code)
                contiguous = all(right.address == left.address + 4
                                for left, right in zip(task_code[load_index:copy_index],
                                                       task_code[load_index + 1:copy_index + 1]))
                if not writes_r3 and not transfers and not incoming and contiguous:
                    task_bindings.append((load_index, copy_index))
    if len(task_bindings) != 1:
        raise ValueError('VGLIB task does not bind its render-state base to the checked bank')
    task_base_copy = task_code[task_bindings[0][1]]
    task_r4_writes = [ins for ins in task_code
                      if 'r4' in {ins.reg_name(reg) for reg in ins.regs_access()[1]}]
    if task_r4_writes != [task_base_copy]:
        raise ValueError('VGLIB task changes its render-state base register after binding')
    task_requested = [ins for ins in task_code if ins.mnemonic == 'str'
                      and _reg(ins) == 'r0'
                      and _memory_offset(ins, 'str', 'r4', 0x7c)]
    task_completion_reads = [ins for ins in task_code if ins.mnemonic == 'ldr'
                             and _memory_offset(ins, 'ldr', 'r4', 0x4c)]
    task_completion_writes = [ins for ins in task_code if ins.mnemonic == 'str'
                              and _memory_offset(ins, 'str', 'r4', 0x4c)]
    task_waiter_copy = _field_sequence(view, task_entry, [
        ('add', 'r0, r4, #0x118'), ('add', 'r1, r4, #0xc'),
        ('mov', 'r2, #0x18'),
    ], 'VGLIB task display-waiter input')
    if (not task_requested or not task_completion_reads or
            not task_completion_writes or not task_waiter_copy):
        raise ValueError('VGLIB task render-state requested/completion/waiter fields differ')

    ranges = tuple(view.function_ranges(action_entry))
    code = [ins for lo, hi in ranges for ins in view.instructions(lo, hi - lo)]
    size = sum(hi - lo for lo, hi in ranges)
    # Require one actual state-base construction followed by paired requested
    # and current source loads. Their comparison is the stock mode transition.
    source_loads = []
    for index in range(len(code) - 4):
        low, high, requested, current, compare = code[index:index + 5]
        if (low.mnemonic != 'movw' or high.mnemonic != 'movt'
                or _reg(low) != _reg(high)
                or (_imm(low) | (_imm(high) << 16)) != render_base):
            continue
        base = _reg(low)
        if (requested.mnemonic != 'ldr' or current.mnemonic != 'ldr'
                or requested.operands[1].type != 3 or current.operands[1].type != 3
                or not _memory_offset(requested, 'ldr', base, 0x7c)
                or not _memory_offset(current, 'ldr', base, 0x80)
                or compare.mnemonic != 'cmp' or _reg(compare) != _reg(requested)
                or _reg(compare, 1) != _reg(current)):
            continue
        source_loads.append((index, base, requested, current, compare))
    if len(source_loads) != 1:
        raise ValueError('VGLIB action requested/current source fields are missing or ambiguous')
    load_index, state_register, requested_load, current_load, source_compare = source_loads[0]

    requested_modes = []
    for index in range(load_index + 5, len(code) - 3):
        compare8, branch8, compare10, branch10 = code[index:index + 4]
        if (compare8.mnemonic == 'cmp' and _reg(compare8) == _reg(requested_load)
                and _imm(compare8) == 8 and branch8.mnemonic == 'beq'
                and compare10.mnemonic == 'cmp'
                and _reg(compare10) == _reg(requested_load) and _imm(compare10) == 10
                and branch10.mnemonic == 'beq'):
            requested_modes.append((compare8, branch8, compare10, branch10))
    if len(requested_modes) != 1:
        raise ValueError('VGLIB action requested live-view source dispatch differs')
    requested_mode_sites = requested_modes[0]
    address_to_index = {ins.address: index for index, ins in enumerate(code)}
    requested_path_addresses = []
    for branch in (requested_mode_sites[1], requested_mode_sites[3]):
        if (not branch.operands or branch.operands[0].type != 2
                or branch.operands[0].imm not in address_to_index):
            raise ValueError('VGLIB requested-source branch leaves its complete action')
        path = code[address_to_index[branch.operands[0].imm]:]
        if (len(path) < 3 or path[0].mnemonic != 'mov' or _reg(path[0]) != 'r0'
                or _imm(path[0]) != 0 or path[1].mnemonic != 'mov'
                or _reg(path[1]) != 'r1' or _imm(path[1]) != 1
                or path[2].mnemonic != 'bl' or path[2].operands[0].type != 2
                or path[2].operands[0].imm != render_manage_entry):
            raise ValueError('VGLIB requested live-view branch no longer manages its dedicated surface')
        requested_path_addresses.append(path[0].address)
    if len(set(requested_path_addresses)) != 2:
        raise ValueError('VGLIB requested live-view sources share an ambiguous surface path')

    current_modes = []
    for index in range(len(code) - 6):
        low, high, current, compare8, branch8, compare10, branch10 = code[index:index + 7]
        if (low.mnemonic == 'movw' and high.mnemonic == 'movt'
                and _reg(low) == _reg(high) == state_register
                and (_imm(low) | (_imm(high) << 16)) == render_base
                and current.mnemonic == 'ldr'
                and _memory_offset(current, 'ldr', state_register, 0x80)
                and compare8.mnemonic == 'cmp' and _reg(compare8) == _reg(current)
                and _imm(compare8) == 8 and branch8.mnemonic == 'beq'
                and compare10.mnemonic == 'cmp' and _reg(compare10) == _reg(current)
                and _imm(compare10) == 10 and branch10.mnemonic == 'beq'):
            current_modes.append((current, compare8, branch8, compare10, branch10))
    if len(current_modes) != 1:
        raise ValueError('VGLIB action current live-view source dispatch differs')
    current_mode_sites = current_modes[0]
    current_path_addresses = []
    for branch in (current_mode_sites[2], current_mode_sites[4]):
        if (not branch.operands or branch.operands[0].type != 2
                or branch.operands[0].imm not in address_to_index):
            raise ValueError('VGLIB current-source branch leaves its complete action')
        path = code[address_to_index[branch.operands[0].imm]:]
        if (not path or path[0].mnemonic != 'bl' or path[0].operands[0].type != 2
                or path[0].operands[0].imm != render_next_entry):
            raise ValueError('VGLIB current live-view branch no longer uses its dedicated frame path')
        current_path_addresses.append(path[0].address)
    if len(set(current_path_addresses)) != 2:
        raise ValueError('VGLIB current live-view sources share an ambiguous frame path')

    # The stock action obtains a buffer index from render_next_buffer, then
    # indexes six two-buffer surface rows: 0x24 words is byte offset 0x90.
    surface_accesses = []
    for index in range(len(code) - 5):
        call, low, high, stage_index, row_offset, surface_load = code[index:index + 6]
        if (call.mnemonic != 'bl' or call.operands[0].type != 2
                or low.mnemonic != 'movw' or high.mnemonic != 'movt'
                or _reg(low) != _reg(high)
                or (_imm(low) | (_imm(high) << 16)) != render_base
                or stage_index.mnemonic != 'add'
                or stage_index.op_str != 'r2, r0, r4, lsl #1'
                or row_offset.mnemonic != 'add' or row_offset.op_str != 'r2, r2, #0x24'
                or surface_load.mnemonic != 'ldr' or _reg(surface_load) != 'r0'
                or len(surface_load.operands) != 2 or surface_load.operands[1].type != 3):
            continue
        memory = surface_load.operands[1].mem
        if (call.operands[0].imm != render_next_entry
                or surface_load.reg_name(memory.base) != _reg(low)
                or surface_load.op_str !=
                    f'r0, [{_reg(low)}, r2, lsl #2]'
                or memory.disp != 0):
            continue
        surface_accesses.append((call, stage_index, row_offset, surface_load))
    if len(surface_accesses) != 1:
        raise ValueError('VGLIB action two-buffer surface row access is missing or ambiguous')
    surface_call, stage_index, row_offset, surface_load = surface_accesses[0]

    if surface_objects_field != 0xc0:
        raise ValueError('Checked surface-object observer does not match its native array')

    waiter_end = []
    for index in range(len(code) - 5):
        low, high, copy, end_low, end_high, end_store = code[index:index + 6]
        if (low.mnemonic == 'movw' and high.mnemonic == 'movt'
                and _reg(low) == _reg(high) == 'r4'
                and (_imm(low) | (_imm(high) << 16)) == render_base
                and copy.mnemonic == 'mov' and _reg(copy) == 'r5'
                and _reg(copy, 1) == 'r4'
                and end_low.mnemonic == 'movw' and _reg(end_low) == 'r3'
                and end_high.mnemonic == 'movt' and _reg(end_high) == 'r3'
                and end_store.mnemonic == 'str' and _reg(end_store) == 'r3'
                and end_store.op_str == 'r3, [r5, #0x130]!'):
            waiter_end.append((low, high, copy, end_low, end_high, end_store))
    if len(waiter_end) != 1:
        raise ValueError('VGLIB action display-waiter end pointer differs')
    waiter_loops = []
    for index in range(len(code) - 8):
        block = code[index:index + 9]
        if ([ins.mnemonic for ins in block] ==
                ['add', 'mov', 'ldr', 'cmp', 'beq', 'str', 'blx', 'cmp', 'bne']
                and [ins.op_str for ins in block[:4]] ==
                ['r4, r4, #0x118', 'r6, #0', 'r3, [r4], #4', 'r3, #0']
                and block[5].op_str == 'r6, [r4, #-4]'
                and block[6].op_str == 'r3' and block[7].op_str == 'r4, r5'
                and block[4].operands[0].imm == block[7].address
                and block[8].operands[0].imm == block[2].address):
            waiter_loops.append(block)
    if len(waiter_loops) != 1:
        raise ValueError('VGLIB action display-waiter retirement loop differs')
    end_block = waiter_end[0]
    waiter_end_store = end_block[-1]
    waiter_end_start = end_block[0]
    waiter_loop = waiter_loops[0]
    loop_start = waiter_loop[0]
    end_start_index = next(index for index, ins in enumerate(code)
                           if ins.address == waiter_end_start.address)
    end_index = next(index for index, ins in enumerate(code)
                     if ins.address == waiter_end_store.address)
    loop_index = next(index for index, ins in enumerate(code)
                      if ins.address == loop_start.address)
    if end_index >= loop_index:
        raise ValueError('VGLIB action waiter end pointer does not precede its retirement loop')
    if not all(right.address == left.address + 4
               for left, right in zip(code[end_start_index:loop_index],
                                      code[end_start_index + 1:loop_index + 1])):
        raise ValueError('VGLIB action waiter endpoint and retirement loop are not one code path')
    live_span = code[end_index + 1:loop_index]
    for ins in live_span:
        written = {ins.reg_name(reg) for reg in ins.regs_access()[1]}
        if written & {'r4', 'r5'}:
            raise ValueError('VGLIB action clobbers its waiter range before retirement')
        if ('pc' in written and not (
                ins.mnemonic == 'bl' and len(ins.operands) == 1
                and ins.operands[0].type == 2)):
            raise ValueError('VGLIB action branches between waiter endpoint and loop')
    live_addresses = {ins.address for ins in live_span}
    for ins in code:
        written = {ins.reg_name(reg) for reg in ins.regs_access()[1]}
        if 'pc' not in written:
            continue
        if (ins.operands and ins.operands[0].type == 2
                and (ins.operands[0].imm in live_addresses
                     or ins.operands[0].imm == loop_start.address
                     or waiter_end_start.address < ins.operands[0].imm
                     <= waiter_end_store.address)):
            raise ValueError('VGLIB action branches into the live waiter range')
    status_resets = []
    for index in range(len(code) - 3):
        low, high, zero, store = code[index:index + 4]
        if (low.mnemonic == 'movw' and high.mnemonic == 'movt'
                and _reg(low) == _reg(high) == 'r3'
                and (_imm(low) | (_imm(high) << 16)) == render_base
                and zero.mnemonic == 'mov' and _reg(zero) == 'r4' and _imm(zero) == 0
                and store.mnemonic == 'str' and _reg(store) == 'r4'
                and _memory_offset(store, 'str', 'r3', 0x4c)):
            status_resets.append((low, high, zero, store))
    if len(status_resets) != 1:
        raise ValueError('VGLIB action completion-status reset differs')

    waiter_start, waiter_base_high, waiter_base_copy = end_block[:3]
    status_reset = status_resets[0]
    waiter_count = (0x130 - 0x118) // 4
    if waiter_count != 6:
        raise ValueError('VGLIB action waiter count differs from the checked ABI')
    return dict(
        requested_source=0x7c, current_source=0x80, surfaces=0x90,
        surface_stage_stride=8, surface_buffer_stride=4,
        surface_objects=surface_objects_field, display_waiters=0x118,
        completion_status=0x4c, waiter_count=waiter_count,
        offscreen_excluded_sources=[8, 10],
        sites=dict(requested_source=requested_load.address,
                   current_source=current_load.address,
                   requested_source_branches=[ins.address for ins in requested_mode_sites],
                   current_source_branches=[ins.address for ins in current_mode_sites],
                   requested_source_paths=requested_path_addresses,
                   current_source_paths=current_path_addresses,
                   surface_index=[surface_call.address, stage_index.address,
                                  row_offset.address, surface_load.address],
                   waiter_base=[waiter_start.address, waiter_base_high.address,
                                waiter_base_copy.address],
                   waiter_end=waiter_end_store.address,
                   waiter_loop=[ins.address for ins in waiter_loop],
                   completion_reset=status_reset[-1].address))


def _field_matches(view, entry, patterns):
    ranges = view.function_ranges(entry)
    code = [ins for lo, hi in ranges for ins in view.instructions(lo, hi - lo)]
    matches = []
    for start in range(len(code) - len(patterns) + 1):
        if all(ins.mnemonic == mnemonic and ins.op_str == op_str
               for ins, (mnemonic, op_str) in zip(code[start:], patterns)):
            matches.append(code[start:start + len(patterns)])
    return code, matches


def _field_sequence(view, entry, patterns, description):
    _, matches = _field_matches(view, entry, patterns)
    if len(matches) != 1:
        raise ValueError(description + ' native field sequence is missing or ambiguous')
    return matches[0]


def _display_fields(view, display_pairs, *, input_stride=INPUT_STRIDE):
    item = display_pairs['display_set_item_configuration']
    _field_sequence(view, item, [
        ('mov', 'ip, #0x4c'), ('mul', 'r1, ip, r1'),
        ('add', 'r2, r1, r2, lsl #4'), ('add', 'r2, r0, r2'),
        ('ldr', 'r1, [r2, #0x64]'), ('bfi', 'r1, r3, #0, #0x1e'),
        ('str', 'r1, [r2, #0x64]'),
    ], 'Display item configuration')

    packet = display_pairs['display_write_range_packet']
    _field_sequence(view, packet, [
        ('mov', 'r4, #0x4c'), ('mla', 'r4, r4, r1, ip'),
        ('add', 'r4, r4, #0x50'),
    ], 'Display range packet saved group')
    _field_sequence(view, packet, [
        ('mov', f'r5, #{input_stride:#x}'), ('mla', 'r0, r5, r0, ip'),
        ('add', 'r0, r0, #0x14'),
    ], 'Display range packet')
    _field_sequence(view, packet, [
        ('add', 'r1, r2, r1, lsl #2'), ('ldr', 'ip, [r0, r1, lsl #2]'),
        ('ldrh', 'r5, [r3]'), ('bfi', 'ip, r5, #0x10, #0xe'),
        ('str', 'ip, [r0, r1, lsl #2]'),
    ], 'Display input group stride and item width')

    enabled = display_pairs['display_set_range_enabled']
    _field_sequence(view, enabled, [
        ('mov', 'r4, #0x58'), ('mla', 'ip, r4, r0, ip'),
        ('ldrb', 'ip, [ip, #0x54]'),
    ], 'Display range initialization')
    _field_sequence(view, enabled, [
        ('mov', 'r5, #0x1a4'), ('mla', 'r0, r5, r0, ip'),
        ('mov', 'ip, #0x4c'), ('mla', 'r1, ip, r1, r0'),
        ('add', 'r1, r1, #0x54'),
    ], 'Display saved enabled mask')
    _field_sequence(view, enabled, [
        ('mov', f'r5, #{input_stride:#x}'), ('mla', 'r0, r5, r0, ip'),
        ('add', 'r1, r0, r1, lsl #2'), ('add', 'r1, r1, #4'),
    ], 'Display input enabled mask')

    adjust = display_pairs['display_adjust_coordinates']
    if (not _has_memory(view, view.function_ranges(adjust), 'ldr', 'r3', 0x34)
            or not _has_memory(view, view.function_ranges(adjust), 'ldr', 'r3', 0x38)):
        raise ValueError('Display coordinate adjustments use different input fields')
    return dict(saved_group_base=0x50, saved_group_stride=0x4c,
                saved_item_configuration=0x64, item_stride=0x10,
                saved_enabled_mask=0x54, input_group_values=0x14,
                input_group_stride=0x10, input_enabled_mask=4,
                input_flags=0x3c, vertical_offset=0x34, horizontal_offset=0x38,
                runtime_processing=0x0c, runtime_initialized=0x54)


def _store_offsets(view, entry, *, base, mnemonic='str'):
    ranges = view.function_ranges(entry)
    return [ins for lo, hi in ranges for ins in view.instructions(lo, hi - lo)
            if ins.mnemonic == mnemonic and len(ins.operands) == 2
            and ins.operands[1].type == 3
            and ins.reg_name(ins.operands[1].mem.base) == base
            and not ins.operands[1].mem.index]


def _saved_window_fields(view, display_pairs):
    """Check the saved graphics groups and windows the native producers write."""
    options = display_pairs['display_write_group_options']
    _field_sequence(view, options, [
        ('mov', 'r4, #0x4c'), ('mul', 'r4, r4, r1'),
        ('add', 'r4, r4, #0x50'), ('ldr', 'ip, [r2]'),
        ('ldrb', 'r5, [r3, r4]'), ('bfi', 'r5, ip, #0, #3'),
        ('strb', 'r5, [r3, r4]'),
    ], 'Display group option control byte')
    for header_offset, expected in ((2, 'bfc r1, #4, #4'),
                                    (3, 'bfi r1, ip, #0, #4'),
                                    (8, 'bfi r1, r0, #6, #2'),
                                    (9, 'bfi r1, r0, #2, #2')):
        code = [ins for lo, hi in view.function_ranges(options)
                for ins in view.instructions(lo, hi - lo)]
        stores = [ins for ins in code if ins.mnemonic == 'strb'
                  and len(ins.operands) == 2 and ins.operands[1].type == 3
                  and ins.reg_name(ins.operands[1].mem.base) == 'r3'
                  and ins.operands[1].mem.disp == header_offset]
        if not stores:
            raise ValueError(f'Display group header byte {header_offset:#x} is not written')
        if header_offset == 2:
            preceding = any(ins.mnemonic == 'bfc' and
                            ins.op_str == expected.split(' ', 1)[1]
                            for ins in code)
            if not preceding:
                raise ValueError('Display group header byte 0x2 packing differs')
        else:
            packed = expected.split(' ', 1)[1]
            if not any(ins.mnemonic == 'bfi' and ins.op_str == packed for ins in code):
                raise ValueError(f'Display group header byte {header_offset:#x} packing differs')

    input_flag_stores = [ins for ins in _store_offsets(view, options, base='r0', mnemonic='strb')
                         if ins.operands[1].mem.disp == 0x3c]
    if not input_flag_stores or not any(
            ins.mnemonic == 'ldrb' and ins.op_str == 'r1, [r0, #0x3c]'
            for lo, hi in view.function_ranges(options)
            for ins in view.instructions(lo, hi - lo)):
        raise ValueError('Display input flag byte is not updated through group options')

    snapshot = display_pairs['display_save_context']
    snapshot_code = [ins for lo, hi in view.function_ranges(snapshot)
                     for ins in view.instructions(lo, hi - lo)]
    # The complete native snapshot copies graphics-group control words and
    # both window-register groups into the saved image. Each target engine
    # branch contributes one store at these offsets.
    saved_offsets = (0x50, 0x54, 0x58, 0x5c, 0x60, 0x64, 0x68,
                     0x9c, 0xa0, 0xa4, 0xa8, 0xac, 0xb0, 0xb4)
    saved_stores = _store_offsets(view, snapshot, base='r3')
    saved_stores += _store_offsets(view, snapshot, base='r1')
    found = {ins.operands[1].mem.disp for ins in saved_stores}
    if not set(saved_offsets) <= found:
        missing = sorted(set(saved_offsets) - found)
        raise ValueError('Native display snapshot omits compositor group/window fields: ' +
                         ', '.join(hex(value) for value in missing))
    # Ensure the status/enable word and the window-3 source address consumed
    # by bitmap ownership checks are real members of the same captured bank.
    if 0xa0 not in found or 0xb0 not in found:
        raise ValueError('Native display snapshot does not include window ownership fields')

    packet = display_pairs['display_write_range_packet']
    _field_sequence(view, packet, [
        ('add', 'r1, r4, r2, lsl #4'), ('ldrh', 'ip, [r3, #4]'),
        ('sub', 'ip, ip, #1'), ('ldrh', 'r0, [r1, #0x12]'),
        ('bfi', 'r0, ip, #0, #0xd'), ('strh', 'r0, [r1, #0x12]'),
    ], 'Native raw window packet stride and height field')
    _field_sequence(view, packet, [
        ('ldrh', 'ip, [r3, #8]'), ('sub', 'ip, ip, #1'),
        ('ldrh', 'r0, [r1, #0x10]'), ('bfi', 'r0, ip, #0, #0xd'),
        ('strh', 'r0, [r1, #0x10]'),
    ], 'Native raw window packet width field')
    _field_sequence(view, packet, [
        ('add', 'ip, r2, #1'), ('rsb', 'r1, r1, r0'),
        ('add', 'ip, r4, ip, lsl #4'), ('ldrh', 'r5, [ip, #8]'),
        ('bfi', 'r5, r1, #0, #0xc'), ('strh', 'r5, [ip, #8]'),
    ], 'Native raw window packet padding field')
    packet_code = [ins for lo, hi in view.function_ranges(packet)
                   for ins in view.instructions(lo, hi - lo)]
    alpha_stores = [ins for ins in packet_code if ins.mnemonic == 'strb'
                    and ins.op_str.startswith('r3, [r4, #')
                    and ins.operands[1].type == 3]
    alpha_offsets = sorted(ins.operands[1].mem.disp for ins in alpha_stores)
    if alpha_offsets != [8, 9, 10, 11]:
        raise ValueError('Native range packet alpha slots differ from four-window layout')

    return dict(saved_graphics_group=dict(base=0x50, size=0x98, group_stride=0x4c),
                saved_graphics_header_bytes=[2, 3, 8, 9],
                saved_window=dict(enabled_mask=0xa0, packet_base=0xa8,
                                  alpha_base=0xa4, configuration_base=0xb0,
                                  item_stride=0x10, item_count=4,
                                  stock_frame_geometry=0xdc,
                                  stock_frame_address=0xe0,
                                  stock_frame_padding=0xe4,
                                  stock_frame_position=0x30,
                                  stock_frame_alpha=0xa7),
                input=dict(flags=0x3c, group_values=0x14, group_stride=0x10),
                snapshot_store_offsets=sorted(set(saved_offsets) & found))


def _snapshot_fields(view, display_pairs):
    """Check the native field producers used by compositor snapshots."""
    windows = _saved_window_fields(view, display_pairs)

    reader = display_pairs['display_read_output_dimensions']
    _field_sequence(view, reader, [
        ('mov', 'ip, #0x58'), ('mla', 'r3, ip, r0, r3'),
        ('ldrb', 'r3, [r3, #0x54]'), ('cmp', 'r3, #0'),
    ], 'Native output-dimensions runtime gate')
    _field_sequence(view, reader, [
        ('movne', 'ip, #0x23c'), ('mlane', 'r0, ip, r0, r3'),
        ('ldrne', 'r3, [r0, #0x234]'), ('strne', 'r3, [r1]'),
        ('ldrne', 'r3, [r0, #0x238]'), ('strne', 'r3, [r2]'),
    ], 'Native selected output dimensions')

    preset = display_pairs['display_load_output_preset']
    preset_stores = [ins for ins in _store_offsets(view, preset, base='r5')
                     if ins.operands[1].mem.disp in (0x234, 0x238)]
    width_stores = [ins for ins in preset_stores if ins.operands[1].mem.disp == 0x234]
    height_stores = [ins for ins in preset_stores if ins.operands[1].mem.disp == 0x238]
    expected_stores = EXPECTED_PRESET_DIMENSION_STORES[view.entry['id']]
    if len(width_stores) != expected_stores or len(height_stores) != expected_stores:
        raise ValueError('Native output preset selected width/height stores differ')
    preset_code = [ins for lo, hi in view.function_ranges(preset)
                   for ins in view.instructions(lo, hi - lo)]
    preset_dispatches = [ins for ins in preset_code if ins.mnemonic == 'ldrls' and
                         ins.op_str == 'pc, [pc, r2, lsl #2]']
    if len(preset_dispatches) != 1:
        raise ValueError('Native output preset selector is missing or ambiguous')
    preset_table_address = preset_dispatches[0].address + 8
    preset_table_hash = sha256(view.read(preset_table_address, 9 * 4)).hexdigest()
    if preset_table_hash != OUTPUT_PRESET_TABLE_HASHES[view.entry['id']]:
        raise ValueError('Native output preset selector table bytes differ')

    packet = display_pairs['display_write_range_packet']
    packet_code = [ins for lo, hi in view.function_ranges(packet)
                   for ins in view.instructions(lo, hi - lo)]
    alpha_offsets = [8, 9, 10, 11]
    alpha_dispatches = [ins for ins in packet_code if ins.mnemonic == 'ldrls' and
                        ins.op_str == 'pc, [pc, r2, lsl #2]']
    if len(alpha_dispatches) != 1:
        raise ValueError('Native range packet alpha dispatch is missing or ambiguous')
    alpha_table_address = alpha_dispatches[0].address + 8
    alpha_table = view.read(alpha_table_address, 16)
    alpha_table_hash = sha256(alpha_table).hexdigest()
    if alpha_table_hash != ALPHA_DISPATCH_TABLE_HASHES[view.entry['id']]:
        raise ValueError('Native range packet alpha table bytes differ')
    alpha_destinations = struct.unpack('<4I', alpha_table)
    for index, destination in enumerate(alpha_destinations):
        store = [ins for ins in packet_code if ins.address == destination]
        if (len(store) != 1 or store[0].mnemonic != 'strb' or
                len(store[0].operands) != 2 or store[0].operands[1].type != 3 or
                _reg(store[0]) != 'r3' or
                store[0].reg_name(store[0].operands[1].mem.base) != 'r4' or
                store[0].operands[1].mem.disp != 8 + index):
            raise ValueError('Native range packet alpha index-to-byte mapping differs')

    return dict(windows,
                output_geometry=dict(width=0x234, height=0x238,
                                     reader_width_sites=[ins.address for ins in
                                         view.instructions(reader, sum(hi-lo for lo, hi in
                                             view.function_ranges(reader)))
                                         if ins.mnemonic == 'ldrne' and
                                         ins.op_str == 'r3, [r0, #0x234]'],
                                     preset_width_store_count=len(width_stores),
                                     preset_height_store_count=len(height_stores),
                                     preset_table=dict(address=preset_table_address,
                                                       count=9, sha256=preset_table_hash)),
                snapshot_proof=dict(groups_and_windows='complete native display_save_context',
                                    range_packet='complete native display_write_range_packet',
                                    alpha_table=dict(address=alpha_table_address,
                                                     sha256=alpha_table_hash,
                                                     index_to_offset=list(alpha_offsets))))


def _apply_graphics_fields(view, entry):
    """Prove input positions are staged into and read back from saved windows."""
    ranges = view.function_ranges(entry)
    code = [ins for lo, hi in ranges for ins in view.instructions(lo, hi - lo)]
    _field_sequence(view, entry, [
        ('add', 'ip, r4, #0x50'), ('add', 'r0, sl, #0x14'),
    ], 'Native saved-group/input-position base')
    _field_sequence(view, entry, [
        ('add', 'r6, ip, #0x98'), ('mov', 'r5, #0'),
    ], 'Native two-group position span')
    _field_sequence(view, entry, [
        ('ldr', 'r1, [r0, r3]'), ('str', 'r1, [r2, #0xc]'),
        ('add', 'r3, r3, #4'), ('add', 'r2, r2, #0x10'),
        ('cmp', 'r3, #0x10'),
    ], 'Native group position copy')
    _field_sequence(view, entry, [
        ('add', 'r0, r0, #0x10'), ('add', 'ip, ip, #0x4c'),
    ], 'Native input/saved group strides')
    if not any(ins.mnemonic == 'mov' and ins.op_str == 'r2, ip' for ins in code):
        raise ValueError('Native group position destination does not start at saved group base')
    for offset in (0x5c, 0x60, 0x64, 0x68, 0xa8, 0xac, 0xb0, 0xb4):
        loads = [ins for ins in code if ins.mnemonic == 'ldr' and len(ins.operands) == 2
                 and ins.operands[1].type == 3
                 and ins.reg_name(ins.operands[1].mem.base) == 'r2'
                 and ins.operands[1].mem.disp == offset]
        if not loads:
            raise ValueError(f'Native display apply does not consume saved window field {offset:#x}')
    return dict(position_copy=dict(input_base=0x14, group_stride=0x10,
                                   saved_base=0x50, saved_group_stride=0x4c,
                                   row_offset=0x0c, window_stride=0x10, rows=8),
                saved_window_loads=[0x5c, 0x60, 0x64, 0x68,
                                    0xa8, 0xac, 0xb0, 0xb4])


def _conditioned_mnemonic(mnemonic):
    for condition in ('eq', 'ne'):
        if mnemonic.endswith(condition):
            base = mnemonic[:-len(condition)]
            if base in ('mov', 'movt', 'str'):
                return base, condition
    return mnemonic, 'al'


def _case_geometry(view, entry, start, end):
    block = [ins for lo, hi in view.function_ranges(entry)
             for ins in view.instructions(lo, hi - lo) if start <= ins.address < end]
    if not block or block[0].address != start:
        raise ValueError('Native output dimension case does not start at a decoded instruction')
    if any(ins.mnemonic.startswith('b') and ins.mnemonic not in ('b', 'bx')
           for ins in block):
        raise ValueError('Native output dimension case contains an unqualified branch')
    outcomes = {}
    for scenario in ('eq', 'ne'):
        registers = {}
        outputs = {}
        for ins in block:
            base, condition = _conditioned_mnemonic(ins.mnemonic)
            if condition not in ('al', scenario):
                continue
            if base in ('mov', 'movt') and len(ins.operands) == 2:
                destination = _reg(ins)
                immediate = _imm(ins)
                if destination is None or immediate is None:
                    continue
                if base == 'mov':
                    registers[destination] = immediate & 0xffffffff
                else:
                    registers[destination] = ((registers.get(destination, 0) & 0xffff) |
                                              ((immediate & 0xffff) << 16))
            elif base == 'str' and len(ins.operands) == 2 and ins.operands[1].type == 3:
                memory = ins.operands[1].mem
                source_reg = _reg(ins)
                if (memory.disp == 0 and not memory.index and source_reg in registers and
                        ins.reg_name(memory.base) in ('r2', 'r3')):
                    output = 'width' if ins.reg_name(memory.base) == 'r2' else 'height'
                    outputs[output] = registers[source_reg]
            if ins.mnemonic == 'b' or ins.mnemonic == 'bx':
                break
        if set(outputs) != {'width', 'height'}:
            raise ValueError('Native output dimension case does not publish both axes')
        dimensions = []
        for axis in ('width', 'height'):
            numeric = struct.unpack('<f', struct.pack('<I', outputs[axis]))[0]
            if not numeric.is_integer() or numeric <= 0:
                raise ValueError('Native output dimension is not a positive integer pixel count')
            dimensions.append(int(numeric))
        outcomes[scenario] = tuple(dimensions)
    distinct = sorted(set(outcomes.values()))
    if (len(distinct) > 1 and not any(ins.mnemonic == 'cmp' and
                                      ins.op_str == 'r1, #1' for ins in block)):
        raise ValueError('Native output-mode dimension variant lacks its selector comparison')
    return distinct


def _native_output_geometry(view, entry):
    ranges = tuple(view.function_ranges(entry))
    instructions = [ins for lo, hi in ranges for ins in view.instructions(lo, hi - lo)]
    dispatches = [ins for ins in instructions if ins.mnemonic == 'ldrls' and
                  ins.op_str == 'pc, [pc, r0, lsl #2]']
    if len(dispatches) != 1:
        raise ValueError('Native output-dimensions mode dispatch is missing or ambiguous')
    dispatch = dispatches[0]
    if (not any(ins.address == dispatch.address - 8 and ins.mnemonic == 'sub' and
                ins.op_str == 'r0, r0, #2' for ins in instructions)
            or not any(ins.address == dispatch.address - 4 and ins.mnemonic == 'cmp' and
                       ins.op_str == 'r0, #6' for ins in instructions)):
        raise ValueError('Native output-dimensions selector range differs')
    table = dispatch.address + 8
    default_branches = [ins for ins in instructions if ins.address == dispatch.address + 4]
    if (len(default_branches) != 1 or default_branches[0].mnemonic != 'b' or
            len(default_branches[0].operands) != 1 or default_branches[0].operands[0].type != 2):
        raise ValueError('Native output-dimensions default path is not a direct branch')
    destinations = struct.unpack('<7I', view.read(table, 28))
    table_hash = sha256(view.read(table, 28)).hexdigest()
    if table_hash != OUTPUT_MODE_TABLE_HASHES[view.entry['id']]:
        raise ValueError('Native output-dimensions mode table bytes differ')
    code_addresses = {ins.address for ins in instructions}
    if default_branches[0].operands[0].imm not in code_addresses:
        raise ValueError('Native output-dimensions default branch leaves its complete function')
    cases = {}
    for index, start in enumerate(destinations):
        if start not in code_addresses:
            raise ValueError('Native output-dimensions jump table leaves its complete function')
        position = next(pos for pos, ins in enumerate(instructions) if ins.address == start)
        end = None
        for ins in instructions[position:]:
            if ins.mnemonic == 'b' and ins.operands and ins.operands[0].type == 2:
                end = ins.address + ins.size
                break
            if ins.mnemonic == 'bx' or (ins.mnemonic == 'ldm' and 'pc' in ins.op_str):
                end = ins.address + ins.size
                break
        if end is None:
            raise ValueError('Native output-dimensions case has no checked exit')
        cases[index + 2] = _case_geometry(view, entry, start, end)
    maxima = (max(width for rows in cases.values() for width, _ in rows),
              max(height for rows in cases.values() for _, height in rows))
    if maxima != EXPECTED_STOCK_OUTPUT_MAXIMA[view.entry['id']]:
        raise ValueError('Native stock output viewport maxima differ from checked firmware facts')
    max_modes = dict(width=sorted(mode for mode, rows in cases.items()
                                  if any(width == maxima[0] for width, _ in rows)),
                     height=sorted(mode for mode, rows in cases.items()
                                   if any(height == maxima[1] for _, height in rows)))
    maxima_cooccur = any(width == maxima[0] and height == maxima[1]
                         for rows in cases.values() for width, height in rows)
    return dict(mode_dimensions={str(mode): [list(row) for row in rows]
                                 for mode, rows in cases.items()},
                maximum_viewport=dict(width=maxima[0], height=maxima[1],
                                      width_modes=max_modes['width'],
                                      height_modes=max_modes['height'],
                                      maxima_cooccur=maxima_cooccur),
                selector_table=dict(address=table, count=7, sha256=table_hash),
                limits=('These are stock VGLIB logical viewport dimensions from its mode '
                        'dispatcher. They do not independently bind physical panel maxima.'))


def _fixed_graphics_writes(view, entry):
    # display_apply_saved_state writes fixed graphics words and group fields
    # through literal MMIO bases. Check both engines' source fields and their
    # effective destinations.
    engine_patterns = {
        0xfff6b000: ('0x94000', ('-0xfff', '-0xffb', '-0xff7'),
                     ('-0xfcb', '-0xfbf', '-0xf1f')),
        0xfff6e000: ('0x91000', ('-0xfff', '-0xffb', '-0xff7'),
                     ('-0xfcb', '-0xfbf', '-0xf1f')),
    }
    ranges = view.function_ranges(entry)
    code = [ins for lo, hi in ranges for ins in view.instructions(lo, hi - lo)]
    native_stores = {}
    for base, (mvn_imm, disps, group_disps) in engine_patterns.items():
        actual_base = (~int(mvn_imm, 16)) & 0xffffffff
        engine_stores = {}
        controls = _field_sequence(view, entry, [
            ('ldr', 'r2, [r4]'), ('mvn', 'r3, #' + mvn_imm),
            ('str', 'r2, [r3, #' + disps[0] + ']'),
            ('ldr', 'r2, [r4, #4]'), ('str', 'r2, [r3, #' + disps[1] + ']'),
            ('ldr', 'r2, [r4, #8]'), ('str', 'r2, [r3, #' + disps[2] + ']'),
        ], 'Display graphics control publication')
        # The ARM immediate store offsets are signed in Capstone's memory
        # operand; the mnemonic sequence above pins their exact encodings.
        for source_offset, expected_offset, store_index in ((0, 0, 2), (4, 4, 4), (8, 8, 6)):
            store = controls[store_index]
            displacement = store.operands[1].mem.disp
            address = (actual_base + displacement) & 0xffffffff
            if address != base + expected_offset:
                raise ValueError('Display graphics control MMIO destination differs')
            engine_stores[source_offset] = address

        group_patterns = [
            ('ldr', 'r2, [r4, #0x50]'), ('str', 'r2, [r3, #' + group_disps[0] + ']'),
            ('ldr', 'r2, [r4, #0x54]'), ('str', 'r2, [r3, #' + group_disps[1] + ']'),
            ('ldr', 'r2, [r4, #0x58]'), ('str', 'r2, [r3, #' + group_disps[2] + ']'),
        ]
        all_code, groups = _field_matches(view, entry, group_patterns)
        if len(groups) != 2:
            raise ValueError('Display graphics group publication is missing or ambiguous')
        group = None
        for candidate in groups:
            first = candidate[0]
            before = [ins for ins in all_code if ins.address < first.address]
            base_writer = next((ins for ins in reversed(before) if _reg(ins) == 'r3'), None)
            if (base_writer is not None and base_writer.mnemonic == 'mvn'
                    and _imm(base_writer) == int(mvn_imm, 16)):
                if group is not None:
                    raise ValueError('Display graphics group MMIO base is ambiguous')
                group = candidate
        if group is None:
            raise ValueError('Display graphics group MMIO base construction differs')
        for source_offset, expected_offset, store_index in (
                (0x50, 0x34, 1), (0x54, 0x40, 3), (0x58, 0xe0, 5)):
            store = group[store_index]
            address = (actual_base + store.operands[1].mem.disp) & 0xffffffff
            if address != base + expected_offset:
                raise ValueError('Display graphics group MMIO destination differs')
            engine_stores[source_offset] = address

        literal_sites = []
        for index in range(len(code) - 2):
            low, high, branch = code[index:index + 3]
            if (low.mnemonic != 'movw' or high.mnemonic != 'movt'
                    or branch.mnemonic != 'b' or len(branch.operands) != 1
                    or branch.operands[0].type != 2
                    or _reg(low) != _reg(high)
                    or (_imm(low) | (_imm(high) << 16)) != base + 0xe4):
                continue
            sink_index = next((position for position, ins in enumerate(code)
                               if ins.address == branch.operands[0].imm), None)
            if sink_index is None or sink_index + 1 >= len(code):
                continue
            load, store = code[sink_index:sink_index + 2]
            if (load.mnemonic == 'ldr' and _reg(load) == 'r2'
                    and _memory_offset(load, 'ldr', 'r4', 0xa4)
                    and store.mnemonic == 'str' and _reg(store) == 'r2'
                    and _memory_offset(store, 'str', _reg(low), 0)):
                literal_sites.append((low.address, branch.operands[0].imm))
        if len(literal_sites) != 1:
            raise ValueError('Display graphics alpha MMIO destination is missing or ambiguous')
        engine_stores[0xa4] = base + 0xe4
        native_stores[base] = engine_stores
    return native_stores


def _absolute_register_constants(view, entry):
    ranges = view.function_ranges(entry)
    size = sum(hi - lo for lo, hi in ranges)
    return {item['value'] for item in view.constants(entry, size)
            if 0xfff60000 <= item['value'] < 0xfff70000}


def _publication_proof(source, target, source_apply_entry, target_apply_entry,
                       source_apply_pin, target_apply_pin):
    constants = _absolute_register_constants(target, target_apply_entry)
    fixed_stores = _fixed_graphics_writes(target, target_apply_entry)
    source_fixed_stores = _fixed_graphics_writes(source, source_apply_entry)
    expected_fixed = {
        0xfff6b000: {0: 0xfff6b000, 4: 0xfff6b004, 8: 0xfff6b008,
                     0x50: 0xfff6b034, 0x54: 0xfff6b040, 0x58: 0xfff6b0e0,
                     0xa4: 0xfff6b0e4},
        0xfff6e000: {0: 0xfff6e000, 4: 0xfff6e004, 8: 0xfff6e008,
                     0x50: 0xfff6e034, 0x54: 0xfff6e040, 0x58: 0xfff6e0e0,
                     0xa4: 0xfff6e0e4},
    }
    if fixed_stores != expected_fixed or source_fixed_stores != expected_fixed:
        raise ValueError('Native display apply fixed graphics writes differ')
    addresses_by_engine = {}
    checked_offsets = set(PUBLICATION_REGISTERS)
    for engine, base in enumerate(MMIO_BASES):
        found = sorted(offset for offset in checked_offsets if base + offset in constants)
        expected_constants = set(WINDOW_REGISTERS) | {0xe4}
        if not expected_constants <= set(found):
            raise ValueError('Native display apply lacks a checked graphics MMIO address field')
        addresses_by_engine[engine] = [base + offset for offset in sorted(checked_offsets)]
    source_constants = _absolute_register_constants(source, source_apply_entry)
    source_window = {base + offset for base in MMIO_BASES for offset in WINDOW_REGISTERS}
    source_window.update(base + 0xe4 for base in MMIO_BASES)
    if not source_window <= source_constants:
        raise ValueError('Source display apply lacks the graphics-window MMIO address set')
    return dict(bases=list(MMIO_BASES), compositor_register_offsets=list(PUBLICATION_REGISTERS),
                verified_native_offsets=sorted(checked_offsets),
                unresolved_native_offsets=[], fixed_graphics_source_to_mmio=fixed_stores,
                source_fixed_graphics_writes=source_fixed_stores,
                source_addresses=sorted(source_window), target_addresses=addresses_by_engine,
                source_apply=source_apply_pin, target_apply=target_apply_pin,
                limits=('Fixed control and group writes are checked from native load/store '
                        'sequences; graphics-window and 0xe4 destinations are checked '
                        'against native MMIO address constants.'))


def _apply_entry(source, target):
    source_row = _source_member(source, 'display_apply_saved_state')
    source_entry = source_row['key']['address']
    target_entry, _ = matched_routine(target, target.regions, source_entry, 32)
    if target.function_ranges(target_entry)[0][0] != target_entry:
        raise ValueError('Native display apply prefix does not start a complete function')
    return source_entry, target_entry


def _locate(source, target):
    target_id = target.entry['id']
    if target_id not in TARGETS or target.entry['generation']['processor'] != 'EXR Processor II':
        raise ValueError('Compositor layout is qualified only for XE2, XE2S, X30 and X-T1 EXR II bodies')

    display_pairs = {name: _paired(source, target, name,
                                   compare=name in {
                                       'display_set_item_configuration',
                                       'display_write_range_packet',
                                       'display_set_range_enabled',
                                       'display_adjust_coordinates'})
                     for name in DISPLAY_FUNCTIONS}
    render_pairs = {name: _paired(source, target, name)
                    for name in RENDER_FUNCTIONS if name != 'render_stage_index'}
    source_apply, target_apply = _apply_entry(source, target)
    source_apply_pin = _pin(source, source_apply, 'Source display apply')
    target_apply_pin = _pin(target, target_apply, 'Target display apply')
    source_context = _display_contexts(source, source_apply)
    target_context = _display_contexts(target, target_apply)
    source_apply_fields = _apply_graphics_fields(source, source_apply)
    target_apply_fields = _apply_graphics_fields(target, target_apply)
    if source_apply_fields != target_apply_fields:
        raise ValueError('Display apply source and target snapshot consumption differs')

    # The stock parameter task supplies the action table; that row, rather
    # than a copied function address, identifies the actual complete action.
    source_task, target_task = render_pairs['vglib_task'][0:2]
    source_parameter = _parameter_table(source, source_task)
    target_parameter = _parameter_table(target, target_task)
    source_action = source_parameter['action']
    target_action = target_parameter['action']
    source_action_pin = _pin(source, source_action, 'Source VGLIB update action')
    target_action_pin = _pin(target, target_action, 'Target VGLIB update action')

    source_render_check = menu_completion.locate(SOURCE)
    source_render_base = source_render_check['render']['base']
    render_check = menu_completion.locate(target_id)
    target_render_base = render_check['render']['base']
    source_dispatch = render_pairs['render_dispatch_transition'][0]
    target_dispatch = render_pairs['render_dispatch_transition'][1]
    source_dispatch_contract = _dispatch_contract(source, source_dispatch, source_render_base)
    target_dispatch_contract = _dispatch_contract(target, target_dispatch, target_render_base)

    # The action is the native consumer chain that chooses/allocates the
    # selected surface and publishes the render; require the checked direct
    # callees instead of inferring them from an address or a symbol alone.
    source_calls = set(_direct_calls(source, source_action))
    target_calls = set(_direct_calls(target, target_action))
    for name in ('render_manage_surface', 'render_stage_index', 'render_next_buffer'):
        source_entry, target_entry = render_pairs[name][0:2] if name in render_pairs else _peer_entry(source, target_id, name)
        if source_entry not in source_calls or target_entry not in target_calls:
            raise ValueError('VGLIB update action does not call checked native consumer: ' + name)

    source_fields = _display_fields(source, {name: row[0] for name, row in display_pairs.items()})
    target_fields = _display_fields(target, {name: row[1] for name, row in display_pairs.items()})
    if source_fields != target_fields:
        raise ValueError('Display source and target used field offsets differ')
    source_snapshot_fields = _snapshot_fields(
        source, {name: row[0] for name, row in display_pairs.items()})
    target_snapshot_fields = _snapshot_fields(
        target, {name: row[1] for name, row in display_pairs.items()})
    if (source_snapshot_fields['saved_graphics_group'] !=
            target_snapshot_fields['saved_graphics_group'] or
            source_snapshot_fields['saved_graphics_header_bytes'] !=
            target_snapshot_fields['saved_graphics_header_bytes'] or
            source_snapshot_fields['saved_window'] != target_snapshot_fields['saved_window'] or
            source_snapshot_fields['input'] != target_snapshot_fields['input'] or
            source_snapshot_fields['output_geometry']['width'] !=
            target_snapshot_fields['output_geometry']['width'] or
            source_snapshot_fields['output_geometry']['height'] !=
            target_snapshot_fields['output_geometry']['height']):
        raise ValueError('Display source and target compositor snapshot fields differ')

    source_dimensions_entry, target_dimensions_entry = _peer_entry(
        source, target_id, 'vglib_get_display_dimensions')
    source_dimensions_pin = _pin(source, source_dimensions_entry,
                                 'Source native output-dimensions dispatcher')
    target_dimensions_pin = _pin(target, target_dimensions_entry,
                                 'Target native output-dimensions dispatcher')
    source_output_geometry = _native_output_geometry(source, source_dimensions_entry)
    target_output_geometry = _native_output_geometry(target, target_dimensions_entry)

    source_manager, target_manager = render_pairs['render_manage_surface'][0:2]
    source_surfaces = _surface_table(source, source_manager)
    target_surfaces = _surface_table(target, target_manager)
    for label, output, surfaces in (
            ('source', source_output_geometry, source_surfaces),
            ('target', target_output_geometry, target_surfaces)):
        mode_dimensions = {tuple(dimensions) for rows in output['mode_dimensions'].values()
                          for dimensions in rows}
        surface_dimensions = {(row['width'], row['height']) for row in surfaces['records']}
        if mode_dimensions != surface_dimensions:
            raise ValueError('Native logical output modes and VGLIB surface rows differ for ' + label)
        output['surface_dimension_set_matches'] = True

    # Reuse the existing stage/current-source/buffer/dual-surface proofs. The
    # locally pinned helpers and render base must agree with that observer ABI.
    target_stage = menu_completion.stage_switch(target)
    target_render_proofs = render_check['proofs']
    if target_render_proofs['stage_switch']['sha256'] != target_stage['sha256']:
        raise ValueError('Menu completion and compositor stage-switch proofs disagree')
    if target_render_base != target_dispatch_contract['render_state']:
        raise ValueError('Compositor and menu-completion render-state bases disagree')

    source_native_contract = _render_consumer_contract(
        source, source_task, source_action,
        render_pairs['render_manage_surface'][0],
        render_pairs['render_next_buffer'][0], source_render_base,
        source_render_check['render']['surface_objects'])
    target_native_contract = _render_consumer_contract(
        target, target_task, target_action,
        render_pairs['render_manage_surface'][1],
        render_pairs['render_next_buffer'][1], target_render_base,
        render_check['render']['surface_objects'])
    native_contract_fields = (
        'requested_source', 'current_source', 'surfaces', 'surface_stage_stride',
        'surface_buffer_stride', 'surface_objects', 'display_waiters',
        'completion_status', 'waiter_count', 'offscreen_excluded_sources')
    if ({key: source_native_contract[key] for key in native_contract_fields} !=
            {key: target_native_contract[key] for key in native_contract_fields}):
        raise ValueError('Render-state consumer source and target ABI differs')

    # The MMIO list is compared against the exact native apply image. These
    # addresses are independent of the selected output's model-specific RAM.
    publication = _publication_proof(source, target, source_apply, target_apply,
                                     source_apply_pin, target_apply_pin)
    return dict(firmware_id=target_id, firmware_sha256=target.entry['source']['sha256'],
        display=dict(source=source_context['banks'], target=target_context['banks'],
                     used_fields=target_fields,
                     source_sites=source_context['sites'], target_sites=target_context['sites']),
        render=dict(source_base=source_render_base, target_base=target_render_base,
                    observer_fields=render_check['render'],
                    native_contract=dict(source=source_native_contract,
                                         target=target_native_contract),
                    current_source=target_render_proofs['current_source'],
                    current_buffer=target_render_proofs['buffer_flip'],
                    surface_objects=target_render_proofs['surface_object'],
                    source_stage_switch=source_render_check['proofs']['stage_switch'],
                    stage_switch=target_stage,
                    source_surfaces=source_surfaces, target_surfaces=target_surfaces,
                    parameter_transition=dict(source=source_parameter, target=target_parameter,
                        source_action=source_action_pin, target_action=target_action_pin,
                        source_dispatch=source_dispatch_contract,
                        target_dispatch=target_dispatch_contract)),
        publication=publication,
        snapshot_fields=target_snapshot_fields,
        apply_snapshot_fields=target_apply_fields,
        native_output_geometry=dict(source=source_output_geometry,
                                    target=target_output_geometry,
                                    source_matches_target_maxima=(
                                        source_output_geometry['maximum_viewport'] ==
                                        target_output_geometry['maximum_viewport'])),
        proofs=dict(display_functions={name:dict(source=pair[2], target=pair[3])
                                       for name, pair in display_pairs.items()},
                    render_functions={name:dict(source=pair[2], target=pair[3])
                                      for name, pair in render_pairs.items()},
                    display_apply=dict(source=source_apply_pin, target=target_apply_pin),
                    native_output_dimensions=dict(source=source_dimensions_pin,
                                                  target=target_dimensions_pin),
                    menu_completion=target_render_proofs),
        limits=('Static ABI evidence from complete bodies and table bytes. The six VGLIB '
                'surface records describe render staging surfaces; the native dimension '
                'dispatcher describes stock logical viewports. Neither independently '
                'binds the physical panel maximum or panel latch timing.'))


def locate(firmware_id):
    """Resolve one supported target from the checked source/target corpus."""
    if firmware_id in EARLY_TARGETS:
        from . import compositor_layout_early
        return compositor_layout_early.locate(firmware_id)
    if firmware_id not in TARGETS:
        raise ValueError('Compositor layout is qualified only for XE2, XE2S, X30 and X-T1 EXR II bodies')
    source = Corpus(SOURCE)
    target = Corpus(firmware_id)
    return _locate(source, target)
