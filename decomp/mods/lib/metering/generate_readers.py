#!/usr/bin/env python3
"""Bind four runtime readers to complete, checked native producer bodies."""
from hashlib import sha256
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
from decomp.tools import stock_symbols
from decomp.mods.lib.resources.stock_choice_inputs import ROOT, StockInputs, StockInputError, registry, run_generator
from tools import function_bounds
from tools.bringup.locators.firmware_image import FirmwareImage

CATALOG = HERE / 'reader_contracts.json'


def verify(view, profile, rows):
    """Static identity and field operations only, never queue/AE execution."""
    receipts = []
    for role, pin in profile['bodies'].items():
        ranges = [list(r) for r in view.function_ranges(pin['address'])]
        if (pin['firmware'] != view.entry['id'] or pin['unit'] != 'main'
                or ranges != pin['ranges']):
            raise StockInputError('Metering reader body extent differs: ' + role)
        raw = b''.join(view.read(a, b-a) for a, b in ranges)
        span = view.read(ranges[0][0], ranges[-1][1]-ranges[0][0])
        if sha256(raw).hexdigest() != pin['sha256'] or sha256(span).hexdigest() != pin['span_sha256']:
            raise StockInputError('Metering reader complete body/span changed: ' + role)
    state, anchor, fields = profile['runtime'], profile['anchor'], profile['layout']
    for name in ('processor_runtime', 'history_runtime'):
        row = rows.get(name)
        if row is None or row.get('other_unit', 'main') != 'main' or int(row['other_address'], 0) != state:
            raise StockInputError('Metering reader linked runtime bank differs: ' + name)

    def expect(address, mnemonic, operands):
        instructions = view.instructions(address, 4)
        if len(instructions) != 1 or (instructions[0].mnemonic, instructions[0].op_str) != (mnemonic, operands):
            raise StockInputError(f'Metering reader instruction differs at {address:#x}: {mnemonic} {operands}')
        ins = instructions[0]
        receipts.append(dict(address=address, bytes=bytes(ins.bytes).hex(), mnemonic=mnemonic, operands=operands))
        return ins

    def pair(address, register, value):
        expect(address, 'movw', f'{register}, #{value & 0xffff:#x}')
        expect(address+4, 'movt', f'{register}, #{value >> 16:#x}')

    h, c = (profile['bodies'][r]['address'] for r in ('history', 'calculate'))
    pair(h+0x30, 'r3', state)
    retained = h + profile['retained_relative']
    pair(retained, 'r3', anchor)
    cursor = anchor-state-fields['cursor_offset']
    pointer = anchor-state-fields['primary_samples_offset']
    count = anchor-state-fields['count_offset']
    expect(retained+8, 'ldrb', f'r2, [r3, #-{cursor:#x}]')
    expect(retained+0x40, 'strb', f'r2, [r3, #-{cursor:#x}]')
    expect(retained+0x6c, 'ldr', f'r1, [r4, #-{pointer:#x}]')
    expect(retained+0x70, 'mov', 'r2, #0x200')
    expect(c+profile['count_read_relative'], 'ldrb', f'sl, [sb, #-{count:#x}]')
    origin = profile['average_origin']
    if origin == 'literal-plus12':
        ins = view.instructions(c+0x754, 4)[0]
        if ins.mnemonic != 'ldr' or ins.reg_name(ins.operands[0].reg) != 'r1' or ins.reg_name(ins.operands[1].mem.base) != 'pc':
            raise StockInputError('Metering average literal load differs')
        literal = ins.address+8+ins.operands[1].mem.disp
        if view.words(literal, 1)[0]+12 != state+fields['primary_average_offset']:
            raise StockInputError('Metering average literal origin differs')
        expect(ins.address, ins.mnemonic, ins.op_str)
        receipts.append(dict(address=literal, literal=view.words(literal, 1)[0]))
        expect(c+0x758, 'add', 'r4, r1, #0xc')
    elif origin == 'runtime-plusoffset':
        pair(c+0x758, 'r1', state)
        expect(c+0x760, 'add', f'r4, r1, #{fields["primary_average_offset"]:#x}')
    else:
        raise StockInputError('Unreviewed metering average origin')
    # Both forms converge on the actual first-cell halfword publication.
    expect(c+profile['averaging_stop_relative']-4, 'strh', 'r0, [r4, sb]')
    return dict(firmware=view.entry['id'], runtime=state, layout=fields,
                bodies=profile['bodies'], instructions=receipts,
                scope='Static complete-body identity and four field operations; no native queue or AE acceptance')


def generate(out, firmware_id):
    # The XPP manifest explicitly selects policy.c with assets disabled.
    # Reaching this native producer for any other target is a closed failure.
    profiles = json.loads(CATALOG.read_text())
    if firmware_id not in profiles:
        raise StockInputError('Metering native readers lack a reviewed contract: ' + firmware_id)
    stock = StockInputs(firmware_id)
    profile = stock.json(CATALOG)[firmware_id]
    view = FirmwareImage(firmware_id)
    proof = verify(view, profile, stock.rows)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'metering_readers.generated.h').write_text(
        '/* Generated from checked native metering producer instructions. */\n'
        '#ifndef FM_METERING_READERS_GENERATED_H\n#define FM_METERING_READERS_GENERATED_H\n'
        + ''.join(f'#define FM_METERING_{name.upper()} {value:#x}U\n'
                  for name, value in profile['layout'].items()) + '#endif\n')
    (out / 'metering_readers.generated.json').write_text(json.dumps(proof, indent=2)+'\n')
    # The receipt complements Ninja's observed-input depfile with every checked
    # data/code dependency, including matching symbol tables and corpus bounds.
    manifest = registry.unit_path(stock.entry, 'mapped', 'main') / 'manifest.json'
    mapped = stock.json(manifest)
    files = [Path(__file__), Path(sys.modules[StockInputs.__module__].__file__),
             Path(sys.modules[FirmwareImage.__module__].__file__), Path(registry.__file__),
             function_bounds.slice_path(stock.entry),
             Path(function_bounds.__file__),
             ROOT/'decomp/mods/targets'/f'{firmware_id}.json',
             *[ROOT/s['file'] for s in mapped['sections']]]
    files.extend(stock_symbols.input_files(stock.entry))
    for path in files:
        stock.inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    return stock.inputs


if __name__ == '__main__':
    run_generator(generate)
