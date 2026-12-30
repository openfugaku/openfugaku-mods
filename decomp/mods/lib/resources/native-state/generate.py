#!/usr/bin/env python3
"""Generate checked state addresses for native UI adapters."""
import json
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, run_generator
from decomp.mods.lib.resources.native_state_inputs import contract


def read_macro(field, state):
    """FUJIMOD_NATIVE_<field>() reads the field at its native width: a word unless the
    contract says *_BYTES = 1 (X-Processor Pro mode bytes), as an int either way."""
    if f'{field}_ADDRESS' not in state:
        return ''
    kind = 'unsigned char' if state.get(f'{field}_BYTES') == 1 else 'int'
    return (f'#define FUJIMOD_NATIVE_{field}() '
            f'((int)*(const volatile {kind} *)FUJIMOD_NATIVE_{field}_ADDRESS)\n')


def rec_state_macros(state):
    """FUJIMOD_NATIVE_REC_IDLE(status) tests a REC machine status against the body's idle
    states, FUJIMOD_NATIVE_REC_LIVE(status) against those of them that show live view."""
    return ''.join(
        f'#define FUJIMOD_NATIVE_{name}(status) ('
        + '||'.join(f'(status)=={value}u' for value in state[f'{name}_STATES']) + ')\n'
        for name in ('REC_IDLE', 'REC_LIVE') if f'{name}_STATES' in state)


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    state, proofs = contract(firmware)
    from hashlib import sha256
    from decomp.mods.lib.resources.stock_choice_inputs import ROOT
    for name in ('decomp/mods/lib/resources/native_state_inputs.py',
                 'tools/bringup/locators/state_hints.py',
                 'tools/bringup/key_trace.py',
                 'tools/bringup/locators/record_input.py'):
        firmware.inputs[name] = sha256((ROOT / name).read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    (out / 'native_state_target.h').write_text(
        '/* Generated from checked selected-firmware stock accessor instructions. */\n'
        '#ifndef FUJIMOD_NATIVE_STATE_TARGET_H\n#define FUJIMOD_NATIVE_STATE_TARGET_H\n'
        + ''.join(f'#define FUJIMOD_NATIVE_{name} {value:#x}u\n' for name, value in state.items()
                  if type(value) is int)
        + rec_state_macros(state)
        + ''.join(read_macro(field, state) for field in ('MODE', 'PENDING_MODE'))
        + '#endif\n')
    (out / 'native_state_proofs.json').write_text(json.dumps(proofs, indent=2) + '\n')
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
