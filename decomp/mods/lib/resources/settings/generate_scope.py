"""Derive extended-choice custom scope from the selected stock copy routine."""
from hashlib import sha256
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]


def inspect_scope(firmware):
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    from tools.bringup.locators.corpus import Corpus
    name = 'ui_backup_copy_profile_settings'
    row = firmware.committed_symbol(name)
    if row is None:
        raise StockInputError('Stock custom profile-copy list unavailable')
    ranges = json.loads(row['other_ranges'])
    entry = firmware.symbol(name)
    if not ranges or ranges[0][0] != entry:
        raise StockInputError('Stock custom profile-copy extent unavailable')
    reader = firmware.symbol('ui_profile_setting_read')
    writer = firmware.symbol('ui_profile_setting_write')
    corpus = Corpus(firmware.firmware_id)
    reads, writes, resets = [], [], []
    for lo, hi in ranges:
        for ins, before, _ in corpus.dataflow(lo, hi-lo):
            if ins.mnemonic != 'bl' or ins.operands[0].imm not in (reader, writer):
                continue
            setting = before.get('r0')
            if ins.operands[0].imm == writer:
                # Stock also clears the custom selector when its read is 7.
                # That is a reset, not a field copied into the destination.
                prior = list(corpus.instructions(ins.address-28,32))
                reset_setting = None
                if len(prior)==8:
                    load = prior[3]
                    if load.mnemonic=='add' and load.op_str.startswith('r0, r0, #'):
                        reset_setting=7+load.operands[2].imm
                    elif (load.mnemonic in ('mov','movw') and len(load.operands)==2
                          and load.op_str.startswith('r0, #') and load.operands[1].type==2):
                        reset_setting=load.operands[1].imm
                if (len(prior)==8 and prior[0].mnemonic=='bl' and prior[0].operands[0].imm==reader
                        and [(p.mnemonic,p.op_str) for p in prior[1:3]] == [('cmp','r0, #7'),('bne',f'#{ins.address+4:#x}')]
                        and before.get('r1',(None,))[0]==0 and reads
                        and reset_setting==reads[-1]
                        and (setting is None or setting[0]==reset_setting)):
                    resets.append(reads.pop())
                    continue
            if setting is None or not 0 < setting[0] < 0x7000:
                raise StockInputError('Stock custom profile-copy setting is not constant')
            (reads if ins.operands[0].imm == reader else writes).append(setting[0])
    if not writes or reads != writes:
        raise StockInputError('Stock custom profile-copy read/write lists differ')
    return sorted(set(writes)), dict(entry=entry, ranges=ranges, selector_resets=resets,
        copy_count=len(writes), repeated_settings=sorted({setting for setting in writes if writes.count(setting)>1}),
        sha256=sha256(b''.join(firmware.read(lo, hi-lo) for lo, hi in ranges)).hexdigest())


def generate(out, firmware_id):
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
    firmware = StockInputs(firmware_id)
    settings, proof = inspect_scope(firmware)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'stock_choice_scope.generated.c').write_text(
        '/* Derived from verified stock custom-profile copy instructions. */\n'
        'const unsigned int *x70_stock_custom_settings(unsigned int *count)\n{\n'
        '    static const unsigned int fields[] = {' + ','.join(str(s) for s in settings) + '};\n'
        '    *count = sizeof fields / sizeof fields[0];\n    return fields;\n}\n'
        'int x70_stock_choice_is_custom(unsigned int setting)\n{\n'
        '    switch (setting) {\n' + ''.join(f'    case {setting}:\n' for setting in settings) +
        '        return 1;\n    default: return 0;\n    }\n}\n')
    (out / 'stock_choice_scope.generated.json').write_text(json.dumps(
        dict(firmware_id=firmware.firmware_id, settings=settings, proof=proof), indent=2) + '\n')
    return firmware.inputs


if __name__ == '__main__':
    from decomp.mods.lib.resources.stock_choice_inputs import run_generator
    run_generator(generate)
