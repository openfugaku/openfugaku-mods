#!/usr/bin/env python3
"""Discover the dials of an EXR II body from its firmware.

Writes decomp/firmwares/<firmware id>/control-mod.generated.json, the control catalog the
controls mod compiles against (decomp/mods/controls/DESIGN.md).

Identity, behavior, bindings and event keys come only from the shared body
PhysicalControls and firmware FirmwareControlIds documents. Exclusive UI flag
groups and numeric notch values are read from the selected ROM. Assignment
settings and their stock choice records come from its native menu tree.
Execution observations have a separate writer and document.
"""
import argparse
import json
from pathlib import Path
import struct

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
from capstone.arm import ARM_CC_AL, ARM_CC_EQ, ARM_OP_IMM, ARM_OP_REG, ARM_REG_R0

ROOT = Path(__file__).resolve().parents[1]
from tools import firmware_registry as registry  # noqa: E402
from tools import stock_facts  # noqa: E402
from decomp.tools import mod_port  # noqa: E402

FORMAT_VERSION = 2
GROUPS = [f'ui_flag_group_{index}' for index in range(9)]
NUMERIC_GROUPS = ['ui_numeric_flag_group_a', 'ui_numeric_flag_group_b']



class Firmware:
    def __init__(self, target):
        # All mapped rows, including call-site matches: each table read here is
        # checked structurally, so unreviewed names are acceptable.
        self.target, _, _, self.rows = mod_port.load_target(target)
        self.entry = registry.load(self.target['firmware'])
        self.regions = registry.regions(self.entry)

    def symbol(self, name):
        row = self.rows.get(name)
        return None if row is None else int(row['other_address'], 0)

    def menu_descriptor(self):
        """The located stock menu node descriptor (facts menu_tree)."""
        facts = json.loads(stock_facts.firmware_file(self.entry, 'facts.json').read_text())
        return facts['facts']['menu_tree']['value']['descriptor']

    def read(self, address, length):
        for base, data in self.regions:
            if base <= address and address + length <= base + len(data):
                return data[address - base:address - base + length]
        raise KeyError(f'{address:#x} is not mapped')

    def word(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def find_words(self, words):
        """Aligned addresses of an exact word sequence.

        Several copies are narrowed to those a literal pool references; code
        that loads the address with movw/movt has no literal, so a single copy
        is accepted as it is.
        """
        needle = struct.pack(f'<{len(words)}I', *words)
        hits = []
        for base, data in self.regions:
            start = data.find(needle)
            while start >= 0:
                if start % 4 == 0:
                    hits.append(base + start)
                start = data.find(needle, start + 4)
        return hits if len(hits) < 2 else [hit for hit in hits if self.referenced(hit)]

    def referenced(self, address):
        literal = struct.pack('<I', address)
        return any(data.find(literal) >= 0 for _, data in self.regions)



def c_string(firmware, address):
    data = firmware.read(address, 64)
    return data[:data.index(b'\0')].decode('ascii')


def names_from_switch(firmware, function):
    """Decode a compare chain: cmp r0, id; r0 = name if equal; return.

    The X70 generation compiles its enum-name lookups (ui_key_debug_name,
    ui_name_ui_setup_id) this way. Constants come
    from cmp immediates or registers built with movw/movt/add; the name from
    conditional movw/movt, a pc-relative ldr or a register copy.
    """
    disassembler = Cs(CS_ARCH_ARM, CS_MODE_ARM)
    disassembler.detail = True
    registers, names = {}, {}
    key = name = None
    address = function
    for _ in range(20000):
        insn = next(disassembler.disasm(firmware.read(address, 4), address))
        mnemonic, operands = insn.mnemonic, insn.operands
        equal = insn.cc == ARM_CC_EQ
        destination = operands[0].reg if operands and operands[0].type == ARM_OP_REG else None
        source = operands[1] if len(operands) > 1 else None

        def value(operand):
            return operand.imm if operand.type == ARM_OP_IMM else registers.get(operand.reg)
        if mnemonic == 'cmp' and destination == ARM_REG_R0:
            key, name = value(source), None
        elif mnemonic.startswith('movw'):
            if equal and destination == ARM_REG_R0:
                name = source.imm
            elif not equal:
                registers[destination] = source.imm
        elif mnemonic.startswith('movt'):
            if equal and destination == ARM_REG_R0 and name is not None:
                name |= source.imm << 16
            elif not equal and destination in registers:
                registers[destination] = registers[destination] & 0xffff | source.imm << 16
        elif mnemonic.startswith('add') and not equal and len(operands) == 3:
            registers[destination] = (registers.get(operands[1].reg) or 0) + value(operands[2])
        elif mnemonic.startswith('ldr') and equal and destination == ARM_REG_R0:
            name = firmware.word(insn.address + 8 + source.mem.disp)
        elif mnemonic in ('cpyeq', 'moveq') and destination == ARM_REG_R0 and source.type == ARM_OP_REG:
            name = registers.get(source.reg)
        elif mnemonic == 'bx':
            break
        if key is not None and name is not None and name > 0xffff and (mnemonic == 'beq' or mnemonic in ('cpyeq', 'moveq')):
            names.setdefault(key, c_string(firmware, name))
        if mnemonic == 'b' and insn.cc == ARM_CC_AL:
            address = operands[0].imm
        else:
            address += 4
    return names


def key_names_from_records(firmware):
    """Find a (sequence, key, name) record table, as the X-M1 generation keeps."""
    anchor = None
    for base, data in firmware.regions:
        index = data.find(b'KEY_CMDL_RIGHT\0')
        if index >= 0:
            anchor = base + index
            break
    if anchor is None:
        return {}
    for slot in firmware.find_words([anchor]):
        def record(address):
            try:
                key, pointer = firmware.word(address - 4), firmware.word(address)
                text = c_string(firmware, pointer)
            except (KeyError, ValueError, UnicodeDecodeError):
                return None
            return (key, text) if text.startswith('KEY') and key < 0x1000 else None
        if record(slot + 12) is None or record(slot - 12) is None:
            continue
        names = {}
        for step in (-12, 12):
            address = slot
            while (entry := record(address)) is not None:
                names.setdefault(*entry)
                address += step
        return names
    return {}


def key_names(firmware):
    """This firmware's key enum names, from its own key-name lookup."""
    function = firmware.symbol('ui_key_debug_name')
    names = names_from_switch(firmware, function) if function is not None else {}
    return names if len(names) > 50 else key_names_from_records(firmware)


def zero_terminated(firmware, address, stride=4):
    words, offset = [], 0
    while True:
        value = firmware.word(address + offset)
        if value == 0:
            return words
        words.append(value if stride == 4 else (value, firmware.word(address + offset + 4)))
        offset += stride


def x70_groups():
    """Group lists as X70 1.10 holds them; the needles for other firmwares."""
    x70 = Firmware('x70-110')
    plain = {name: zero_terminated(x70, x70.symbol(name)) for name in GROUPS}
    numeric = {name: zero_terminated(x70, x70.symbol(name), 8) for name in NUMERIC_GROUPS}
    return plain, numeric


def _aligned(data, needle):
    start = data.find(needle)
    while start >= 0:
        if start % 4 == 0:
            yield start
        start = data.find(needle, start + 1)


def pooled_block(firmware, first):
    """Start and list count of the block whose later lists one literal pool names.

    Firmwares keep a second copy of some lists in another order (X70 0xa17d94,
    X30 0xa1e4dc) whose lists code loads one at a time. The exclusive groups
    are the copy whose lists 1.. are consecutive words of one literal pool
    (X70 0x1068fbc, X30 0x10a3294), with list 0 immediately before list 1.
    """
    needle = struct.pack(f'<{len(first) + 1}I', *first, 0)
    found = []
    for base, data in firmware.regions:
        start = data.find(needle)
        while start >= 0:
            if start % 4 == 0:
                address, lists = base + start + len(needle), 1
                literal = struct.pack('<I', address)
                pool = [b + i for b, d in firmware.regions for i in _aligned(d, literal)]
                if len(pool) == 1:
                    slot = pool[0]
                    while firmware.word(slot) == address:
                        lists += 1
                        address += 4 * (len(zero_terminated(firmware, address)) + 1)
                        slot += 4
                    if lists > 2:
                        found.append((base + start, lists))
            start = data.find(needle, start + 4)
    return found[0] if len(found) == 1 else None


def locate_groups(firmware):
    """The exclusive groups are one block of consecutive zero-terminated lists.

    The block is found by its first two lists, then read list by list, so a
    body whose later lists differ from the X70's is still read as it is.
    A body whose second list differs is found by its pooled list addresses.
    """
    plain, numeric = x70_groups()
    found = {}
    start, count = firmware.symbol(GROUPS[0]), len(GROUPS)
    if start is None:
        needle = plain[GROUPS[0]] + [0] + plain[GROUPS[1]] + [0]
        hits = firmware.find_words(needle)
        start = hits[0] if len(hits) == 1 else None
    if start is None:
        start, count = pooled_block(firmware, plain[GROUPS[0]]) or (None, 0)
    if start is not None:
        address = start
        for name in GROUPS[:count]:
            keys = zero_terminated(firmware, address)
            found[name] = dict(address=address, keys=keys, values=None)
            address += 4 * (len(keys) + 1)
    for name, pairs in numeric.items():
        address = firmware.symbol(name)
        hits = [address] if address is not None else firmware.find_words(
            [pairs[0][0], pairs[0][1], pairs[1][0]])
        if len(hits) == 1:
            rows = zero_terminated(firmware, hits[0], 8)
            found[name] = dict(address=hits[0], keys=[key for key, _ in rows],
                               values=[value for _, value in rows])
    return found


# Stock settings that assign a function to a physical control, by setting
# name: the control ring and command control functions, and the Fn button
# function list. Which control each one drives is confirmed in the emulator.
ASSIGNMENT_SETTINGS = ('UI_SETP_CTLRING_SET', 'UI_SETP_CMD_DIAL', 'UI_SETP_FUNC_SET')
MENU_END = 0x7ffffffe


def assignment_settings(firmware, notes):
    """Choice lists of the stock assignment settings, from the menu tree.

    The tree is static data: root descriptors with a setting id at +8, a
    (key, child) table at +0x18 ending with 0x7ffffffe and 32-byte records at
    +0x1c whose words hold caption and icon resource ids.
    """
    function, roots = firmware.symbol('ui_name_ui_setup_id'), firmware.symbol('menu_tree_roots')
    if function is None or roots is None:
        notes.append('setting names or menu tree not mapped: assignment settings unknown')
        return []
    setting_names = names_from_switch(firmware, function)
    # Node field offsets come from the located menu descriptor: X70-family nodes
    # are 36 bytes (children +0x18, records +0x1c), X30/X100T nodes 44 (+0x20, +0x24).
    descriptor = firmware.menu_descriptor()
    size, setting_at = descriptor['size'], descriptor['fields']['setting_id']
    children_at, records_at = descriptor['children_offset'], descriptor['records_offset']
    found = {}
    for index in range(0x400):
        try:
            pointer = firmware.word(roots + 4 * index)
        except KeyError:
            break
        try:
            node = firmware.read(pointer, size) if pointer else None
        except KeyError:
            continue
        if node is None:
            continue
        setting, children, records = (struct.unpack_from('<I', node, at)[0]
                                      for at in (setting_at, children_at, records_at))
        if setting_names.get(setting) not in ASSIGNMENT_SETTINGS or setting in found:
            continue
        choices = []
        while True:
            key, _ = struct.unpack('<2I', firmware.read(children + 8 * len(choices), 8))
            if key == MENU_END:
                break
            record = struct.unpack('<8I', firmware.read(records + 32 * len(choices), 32))
            choices.append(dict(value=key, record=[f'{word:#x}' for word in record[:4]]))
        found[setting] = dict(setting=f'{setting:#x}', name=setting_names[setting], choices=choices)
    return [found[setting] for setting in sorted(found)]


def discover(target):
    from tools.bringup.control_mod import documents
    firmware = Firmware(target)
    physical, ids = documents(firmware.target['firmware'])
    names = {row['event']: row['name'] for row in ids['native_key_names']['rows']}
    groups = locate_groups(firmware)
    controls, notes = [], []
    inputs = ids['inputs']

    def key(binding, identifier):
        matches = [row for row in inputs if row['target'] == dict(kind='control', control_id=identifier)
                   and (row['debug_key'] == binding['name'] if binding['kind'] == 'debug_key'
                        else names.get(row['event']) == binding['name'])]
        if len(matches) != 1:
            raise ValueError(f'{identifier}: binding must resolve to one shared input: {binding}')
        row, = matches
        result = dict(key=row['event'], name=names[row['event']])
        if row['scanner'] is not None:
            result['record'] = hex(ids['scanner']['base'] + ids['scanner']['stride'] * row['scanner']['index'])
        return result

    from tools.bringup.control_mod import lens_controls
    lens = lens_controls(physical)
    for identifier, body in physical['controls'].items():
        behavior = body.get('behavior')
        # A mounted-lens ring reaches the firmware over the lens link, not as a key event.
        if body['mechanical'] or behavior is None or identifier in lens:
            continue
        motion = behavior.get('motion', behavior)
        if motion['kind'] == 'positions' or 'positions' in motion:
            notches = [key(position['key'], identifier) for position in motion['positions']
                       if position['asserted']]
            events = {n['key'] for n in notches}
            matching = [(name, group) for name, group in groups.items() if events <= set(group['keys'])]
            # A switch with a single assert/release event has no exclusive UI
            # group and cannot implement an absolute mod binding.
            if len(matching) != 1:
                notes.append(f'{identifier}: no unique exclusive UI flag group')
                continue
            name, group = matching[0]
            # Stock numeric/flag order is the mod's notch ABI; physical manual
            # order is independent (notably the aperture and Auto controls).
            notches.sort(key=lambda n: group['keys'].index(n['key']))
            if group['values'] is not None:
                for notch in notches:
                    notch['value'] = group['values'][group['keys'].index(notch['key'])]
            controls.append(dict(id=identifier, kind='position', bindable=len(events) > 1,
                flag_group=dict(symbol=name, address=hex(group['address'])), notches=notches))
        elif motion['kind'] in ('steps', 'rocker'):
            # A body document may leave rotation keys unlocated until its electrical decoder is proved.
            if motion['decrease'] is None or motion['increase'] is None:
                notes.append(f'{identifier}: rotation keys not located')
                continue
            control = dict(id=identifier, kind='turning', bindable=True,
                           decrease=key(motion['decrease'], identifier), increase=key(motion['increase'], identifier))
            if behavior.get('press'):
                control['push'] = key(behavior['press'], identifier)
            controls.append(control)
        elif behavior['kind'] == 'button':
            controls.append(dict(id=identifier, kind='button',
                bindable=key(behavior['press'], identifier)['name'] not in ('KEY_OK', 'KEY_DISP_BACK'), **key(behavior['press'], identifier)))
    return dict(format_version=FORMAT_VERSION, firmware_id=firmware.target['firmware'],
        firmware_sha256=firmware.entry['source']['sha256'], generator='tools/discover_controls.py',
        controls=sorted(controls, key=lambda control: (control['kind'], control['id'])),
        assignment_settings=assignment_settings(firmware, notes), notes=notes)


def output_path(catalog):
    from tools.bringup.control_mod import path
    return path(catalog['firmware_id'])


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('target', help='mod target name, e.g. x70-110 or xe2s-111')
    parser.add_argument('--write', action='store_true', help='write control-mod.generated.json')
    args = parser.parse_args()
    catalog = discover(args.target)
    text = json.dumps(catalog, indent=1) + '\n'
    if args.write:
        path = output_path(catalog)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        print(path.relative_to(ROOT))
    else:
        print(text, end='')


if __name__ == '__main__':
    main()
