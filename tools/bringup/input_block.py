"""Locate a body's stock `$INPUT` settings block from the setters that log it.

X-Processor Pro firmware stores each shooting setting through a short setter that
logs `$INPUT <field> %s->%s` and then stores the new value once. The log names the
field and the store gives its address and width, so the block needs no comparison
with the X70 layout, whose fields are words at other offsets.

Fields are named as in the X70's `ui_input_settings.h`, whose names come from the
same labels (`eModeRecShadow` is `rec_shadow`). A label with no X70 name, a setter
that stores more than one field and a field two setters store are left out or refused,
never guessed. Static inspection only; nothing executes guest code.

usage: python -m tools.bringup.input_block FIRMWARE [--write]
"""
import argparse
from functools import cache
import json
from pathlib import Path
import re

from tools import stock_facts
from tools.bringup.input_settings_layout import reference_field_names

ROOT = Path(__file__).resolve().parents[2]
DOCUMENT = 'input-block.generated.json'
LABEL = re.compile(r'\$INPUT ([A-Za-z0-9_.()]+) %[sdx]->%[sdx]')
PUSH_LR = 0xe92d4000            # stmdb sp!, {..., lr}
WIDTHS = {'strb': 1, 'strh': 2, 'str': 4}
MAX_SETTER_BYTES = 0x100
TYPE_PREFIX = re.compile(r'^(?:e|bo|b|ub|uba|uh|uw|w)(?=[A-Z])')


def _plain(name):
    return re.sub(r'[^a-z0-9]', '', name.lower())


def field_name(label, names):
    """The X70 field `label` logs, or None. `names` maps a plain name to the X70's."""
    short = TYPE_PREFIX.sub('', label)
    for candidate in (label, short, short.removeprefix('Mode')):
        if (name := names.get(_plain(candidate))) is not None:
            return name
    return None


def x70_names():
    return {_plain(name): name for names in reference_field_names().values() for name in names
            if not name.startswith('field_')}


def _setter(image, entry, end):
    """(label, address, width) of the setter at `entry`, or None."""
    registers, labels, stores = {}, [], []
    for instruction in image.instructions(entry, end - entry):
        mnemonic, operands = instruction.mnemonic, instruction.op_str
        if mnemonic in ('movw', 'movt'):
            register, value = operands.split(', #')
            value = int(value, 0)
            registers[register] = (value if mnemonic == 'movw'
                                   else registers.get(register, 0) & 0xffff | value << 16)
            if mnemonic == 'movt':
                try:
                    text = image.read(registers[register], 64).split(b'\0', 1)[0].decode('ascii')
                except (ValueError, UnicodeDecodeError):
                    continue
                labels += LABEL.findall(text)
        elif mnemonic in WIDTHS:
            target = re.fullmatch(r'\w+, \[(\w+)(?:, #(\w+))?\]', operands)
            if target and target[1] in registers:
                stores.append((registers[target[1]] + int(target[2] or '0', 0), WIDTHS[mnemonic]))
    if len(labels) != 1 or len(set(stores)) != 1:
        return None
    return labels[0], *stores[0]


def _wide_immediate(word):
    return (word >> 4 & 0xf000) | (word & 0xfff)


def _setters(image):
    """(entry, end) of each routine that loads the address of an `$INPUT` label."""
    labels = {base + match.start() for base, data in image.regions
              for match in re.finditer(rb'(?<=\0)[^\0]{0,4}\$INPUT ', data)}
    lows = {address & 0xffff for address in labels}
    for base, data in image.regions:
        words = memoryview(data)[:len(data) & ~3].cast('I')
        found = set()
        for index in range(len(words) - 1):
            low, high = words[index], words[index + 1]
            if (low & 0xfff00000 == 0xe3000000 and high & 0xfff00000 == 0xe3400000
                    and low & 0xf000 == high & 0xf000 and _wide_immediate(low) in lows
                    and _wide_immediate(low) | _wide_immediate(high) << 16 in labels):
                entry = index
                while entry >= 0 and words[entry] & 0xffffc000 != PUSH_LR:
                    entry -= 1
                if entry >= 0:
                    found.add(entry)
        for entry in sorted(found):
            end = entry + 1
            while (end < min(len(words), entry + MAX_SETTER_BYTES // 4)
                   and words[end] & 0xffffc000 != PUSH_LR):
                end += 1
            yield base + 4 * entry, base + 4 * end


def locate(image, names=None):
    """field name -> dict(address, width, setter, label) for every setter of the block."""
    names = x70_names() if names is None else names
    fields = {}
    for entry, end in _setters(image):
        found = _setter(image, entry, end)
        name = field_name(found[0], names) if found else None
        if name is None:
            continue
        if name in fields:
            raise ValueError(f'Two setters store {name}: {fields[name]["setter"]} and {entry:#x}')
        fields[name] = dict(address=hex(found[1]), width=found[2], setter=hex(entry), label=found[0])
    if not fields:
        raise ValueError('No setter logs and stores one $INPUT field')
    return dict(sorted(fields.items(), key=lambda row: int(row[1]['address'], 16)))


def derive(firmware):
    from tools.bringup.locators.firmware_image import FirmwareImage
    image = FirmwareImage(firmware)
    return dict(schema=1, firmware=firmware, firmware_sha256=image.entry['source']['sha256'],
                method='each stock setter that logs `$INPUT <label>` and stores one field; '
                       'field names are the X70 names of the same labels',
                fields=locate(image))


def document_path(firmware):
    return ROOT / 'decomp/firmwares' / firmware / DOCUMENT


@cache
def fields(firmware):
    """The checked-in block: field name -> (address, width), or None for a body without one."""
    path = stock_facts.ledger_file(firmware, DOCUMENT)
    if not path.is_file():
        return None
    document = json.loads(path.read_text())
    if document.get('schema') != 1 or document.get('firmware') != firmware:
        raise ValueError(f'{path} does not describe {firmware}')
    return {name: (int(row['address'], 16), row['width']) for name, row in document['fields'].items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('firmware')
    parser.add_argument('--write', action='store_true', help='write ' + DOCUMENT)
    args = parser.parse_args()
    text = json.dumps(derive(args.firmware), indent=2) + '\n'
    if args.write:
        document_path(args.firmware).write_text(text)
        print(document_path(args.firmware))
    else:
        print(text, end='')


if __name__ == '__main__':
    main()
