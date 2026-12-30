"""Derive a body's ui_input_settings field layout from stock ui_apply_setting.

Stock `ui_apply_setting` dispatches each UI_SETP_* setting through a `case`
that calls short setters; each setter stores exactly one field of
`ui_input_settings`. Walking the X70 1.10 and a target body's dispatchers case
by case, keyed by setting name (`menu_setting_names`), and pairing their
setters in call order gives every X70 field, named by the decomp struct
asserts, its offset on the target. Corpus function names are not used: they
are wrong for several shifted X100T setters.

The result is evidence with its sources: each field lists the cases and setter
pairs that place it. A field placed at two different target offsets, or a case
whose setter counts differ, is reported as a conflict, never guessed.

usage: python -m tools.bringup.input_settings_layout FIRMWARE [--write]
"""
import argparse
import json
import re
import sys
from collections import defaultdict
from pathlib import Path

from tools import stock_facts
from tools import firmware_registry as registry
from tools.bringup.reference_inputs import firmware_document

ROOT = Path(__file__).resolve().parents[2]
REFERENCE = 'x70-110'
STRUCT_HEADER = stock_facts.header('ui/record/ui_input_settings.h')
CASE = re.compile(r'^\s*case (0x[0-9a-f]+|\d+):', re.M)
CALL = re.compile(r'\b([A-Za-z_]\w*)\(')
STORE = re.compile(r'\bstr(?:b|h)?\s+r\d+,\[r\d+,#(0x[0-9a-f]+|\d+)\]\s*;\s*WRITE ([0-9a-f]{8})')
MAX_SETTER_BYTES = 0x100


def facts(firmware):
    return firmware_document(registry.load(firmware))['facts']


def symbol(document, name):
    value = document['mod_symbols']['value']['symbols'].get(name) if 'mod_symbols' in document else None
    if value is None:
        raise ValueError(f'{name} is not located')
    return value['address']


class Corpus:
    """The exported main-unit corpus: function bodies, names and assembly."""

    def __init__(self, firmware):
        self.root = registry.path(registry.load(firmware), 'corpus')
        self.functions = {}
        self.by_name = {}
        rows = (self.root / 'functions.tsv').read_text().splitlines()
        header = rows[0].split('\t')
        for line in rows[1:]:
            row = dict(zip(header, line.split('\t')))
            entry = int(row['entry'], 16)
            self.functions[entry] = row
            self.by_name.setdefault(row['name'], entry)

    def text(self, entry, kind):
        return (self.root / self.functions[entry][kind]).read_text(errors='replace')

    def callee(self, name):
        match = re.fullmatch(r'FUN_([0-9a-f]{8})', name)
        return int(match.group(1), 16) if match else self.by_name.get(name)


def setter_offset(corpus, entry, base):
    """The one ui_input_settings field a short setter stores, or None."""
    row = corpus.functions.get(entry)
    if row is None or int(row['body_bytes']) > MAX_SETTER_BYTES:
        return None
    offsets = {int(address, 16) - base for _, address in STORE.findall(corpus.text(entry, 'asm'))
               if 0 <= int(address, 16) - base < 0x2000}
    return offsets.pop() if len(offsets) == 1 else None


def case_setters(corpus, dispatcher, base):
    """case value -> ordered distinct field offsets its direct setters store."""
    text = corpus.text(dispatcher, 'c')
    marks = [(int(m.group(1), 0), m.end()) for m in CASE.finditer(text)]
    result = {}
    for index, (value, start) in enumerate(marks):
        end = marks[index + 1][1] if index + 1 < len(marks) else len(text)
        block = text[start:end].split('break;', 1)[0]
        offsets = []
        for name in CALL.findall(block):
            entry = corpus.callee(name)
            offset = setter_offset(corpus, entry, base) if entry is not None else None
            if offset is not None and offset not in offsets:
                offsets.append(offset)
        if offsets:
            result.setdefault(value, offsets)
    return result


def reference_field_names():
    names = defaultdict(list)
    for name, offset in re.findall(
            r'_Static_assert\(offsetof\(struct shared_ui_input_settings, (\w+)\) == (0x[0-9a-f]+)',
            STRUCT_HEADER.read_text()):
        if not name.endswith('_word'):
            names[int(offset, 16)].append(name)
    return names


def derive(firmware):
    sides = {}
    for fw in (REFERENCE, firmware):
        document = facts(fw)
        corpus = Corpus(fw)
        dispatcher = symbol(document, 'ui_apply_setting')
        base = symbol(document, 'ui_input_settings')
        names = document['menu_setting_names']
        names = names.get('value', names)
        settings = {value: name for name, value in names.items() if isinstance(value, int)}
        cases = case_setters(corpus, dispatcher, base)
        sides[fw] = dict(dispatcher=dispatcher, base=base,
                         cases={settings[v]: (v, offs) for v, offs in cases.items() if v in settings})
    reference, target = sides[REFERENCE], sides[firmware]
    placements = defaultdict(lambda: defaultdict(list))
    skipped = []
    for setting in sorted(set(reference['cases']) & set(target['cases'])):
        x70_value, x70_offsets = reference['cases'][setting]
        body_value, body_offsets = target['cases'][setting]
        if len(x70_offsets) != len(body_offsets):
            skipped.append(dict(setting=setting, x70=[hex(o) for o in x70_offsets],
                                target=[hex(o) for o in body_offsets]))
            continue
        for x70_offset, body_offset in zip(x70_offsets, body_offsets):
            placements[x70_offset][body_offset].append(setting)
    names = reference_field_names()
    fields, conflicts = {}, []
    for x70_offset in sorted(placements):
        options = placements[x70_offset]
        label = names.get(x70_offset, [f'field_{x70_offset:04x}'])[0]
        if len(options) != 1:
            conflicts.append(dict(field=label, x70_offset=hex(x70_offset),
                                  targets={hex(o): s for o, s in options.items()}))
            continue
        body_offset, settings_ = next(iter(options.items()))
        fields[label] = dict(x70_offset=hex(x70_offset), offset=hex(body_offset), settings=sorted(settings_))
    return dict(
        schema=1, firmware=firmware, reference=REFERENCE, base_symbol='ui_input_settings',
        method=('ui_apply_setting cases paired by UI_SETP name; each case\'s short setters (one store into '
                'ui_input_settings) paired in call order; X70 field names from ui_input_settings.h asserts'),
        dispatchers={REFERENCE: hex(reference['dispatcher']), firmware: hex(target['dispatcher'])},
        fields=fields, conflicts=conflicts, unpaired_cases=skipped)


def _document(firmware, name, base_symbol):
    path = stock_facts.ledger_file(firmware, name)
    if not path.is_file():
        return None
    document = json.loads(path.read_text())
    if (document.get('schema') != 1 or document.get('firmware') != firmware
            or document.get('base_symbol') != base_symbol):
        raise ValueError(f'{path} does not describe {firmware} {base_symbol}')
    return document


def fields(firmware):
    """Every known ui_input_settings field: X70 struct name -> (offset, UI_SETP names).

    The generated layout supplies the fields stock ui_apply_setting writes; the
    reviewed input-setting-fields.json adds fields no setting case writes
    (media_write) and whole tables for bodies without an exported corpus. A
    field in both must agree."""
    result = {}
    generated = _document(firmware, 'ui-input-settings-layout.generated.json', 'ui_input_settings')
    if generated is not None:
        for name, row in generated['fields'].items():
            result[name] = (int(row['offset'], 16), frozenset(row['settings']))
    reviewed = _document(firmware, 'input-setting-fields.json', 'ui_input_settings')
    if reviewed is not None:
        for name, row in reviewed['fields'].items():
            field = (int(row['offset'], 16), frozenset(row.get('settings', ())))
            if name in result and result[name][0] != field[0]:
                raise ValueError(f'{firmware} {name}: reviewed offset differs from the generated layout')
            result.setdefault(name, field)
    if not result:
        raise ValueError(f'{firmware} has no ui_input_settings layout')
    return result


def storage(firmware):
    """Where the block lives and how its reviewed fields are stored: (target symbol, {name: (bytes, signed)}).

    X70-layout bodies keep every field as an unsigned word at
    ui_input_settings. A reviewed table may name another target symbol for the
    block and narrower or signed fields (X-T3 5.11 stores INPUT bytes at
    input_settings)."""
    reviewed = _document(firmware, 'input-setting-fields.json', 'ui_input_settings') or {}
    widths = {name: (row.get('bytes', 4), row.get('signed', False))
              for name, row in reviewed.get('fields', {}).items()}
    return reviewed.get('symbol', 'ui_input_settings'), widths


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('firmware')
    parser.add_argument('--write', action='store_true')
    args = parser.parse_args()
    layout = derive(args.firmware)
    text = json.dumps(layout, indent=2) + '\n'
    if args.write:
        path = ROOT / 'decomp/firmwares' / args.firmware / 'ui-input-settings-layout.generated.json'
        path.write_text(text)
        print(path)
    print(len(layout['fields']), 'fields,', len(layout['conflicts']), 'conflicts,',
          len(layout['unpaired_cases']), 'unpaired cases', file=sys.stderr)
    if not args.write:
        print(text)


if __name__ == '__main__':
    main()
