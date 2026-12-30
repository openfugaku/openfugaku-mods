#!/usr/bin/env python3
"""Generate the EXR II input provider's control and position facts.

The public catalog names every physical control a body has. The located
control contract adds each position control's notch keys, and the observed
stock writes give the profile code at each notch. The generated table is the
only place the input implementation names a body's controls; the provider
reads it for its control list, the stock mode-flag override and handing a
position back to stock.

Run through assets.json, which supplies the selected target and the checked
native-state header.
"""
import json
from pathlib import Path

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs, run_generator

KINDS = {
    'button': 'BUTTON',
    'shutter': 'BUTTON',
    'pad': 'BUTTON',
    'rocker': 'BUTTON',
    'dial': 'DIAL',
    'lever': 'LEVER',
    'switch': 'LEVER',
    'ring': 'RING',
    'touch': 'TOUCH',
}


def notch_value(notch, index):
    value = notch.get('value')
    return index if value is None else value


def public_controls(firmware):
    from tools.bringup.control_mod import documents
    try:
        physical, _ = documents(firmware.firmware_id, firmware.json)
    except (KeyError, ValueError) as error:
        raise StockInputError(f'{firmware.firmware_id}: public control catalog unavailable: {error}') from None
    return physical


def signed(value):
    return value - 0x100000000 if value >= 0x80000000 else value


def stock_codes(control, setting_name):
    """The profile code the control's stock action writes at each notch."""
    notches = control.get('observed', {}).get('notches', {})
    result = []
    for notch in control['notches']:
        value = notches.get(notch['name'], {}).get('written', {}).get(setting_name)
        if value is None:
            return None
        result.append(value)
    return result


def profile_fact(firmware, control, settings):
    """The setting whose current value places a profile-following virtual dial."""
    observed = control.get('observed', {}).get('notches', {})
    applied = sorted({name for notch in observed.values() for name in notch.get('applied', [])})
    matches = [(name, stock_codes(control, name)) for name in applied]
    matches = [(name, codes) for name, codes in matches if codes is not None]
    if len(matches) != 1:
        return 0, [notch_value(notch, index) for index, notch in enumerate(control['notches'])]
    name, codes = matches[0]
    if name not in settings:
        raise StockInputError(f'{control["id"]}: applied setting {name} is not located')
    return settings[name], codes


def native_state(path):
    values = {}
    for line in Path(path).read_text().splitlines():
        for field in ('MODE_FLAGS_ADDRESS', 'FOCUS_ADDRESS', 'SHUTTER_CODE_ADDRESS'):
            prefix = f'#define FUJIMOD_NATIVE_{field} '
            if line.startswith(prefix):
                values[field] = int(line[len(prefix):].strip().removesuffix('u'), 0)
    missing = {'MODE_FLAGS_ADDRESS', 'FOCUS_ADDRESS', 'SHUTTER_CODE_ADDRESS'} - set(values)
    if missing:
        raise StockInputError('native state lacks ' + ', '.join(sorted(missing)))
    return values


def array(name, values, ctype='int'):
    body = ', '.join(str(signed(value)) if ctype == 'int' else hex(value) for value in values)
    return f'static const {ctype} {name}[] = {{{body}}};'


def generate(out, firmware_id, native_state_path):
    firmware = StockInputs(firmware_id)
    public = public_controls(firmware)
    contract = firmware.controls()
    located = {control['id']: control for control in contract['controls']}
    settings = {name: setting for setting, name in firmware.setting_names.items()}
    native = native_state(native_state_path)

    names = list(public['controls'])
    controls = []
    for index, name in enumerate(names):
        record = public['controls'][name]
        behavior = record.get('behavior') or {}
        kind = KINDS.get(behavior.get('kind'), 'BUTTON')
        controls.append((index, kind, name, len(record.get('positions') or [])))

    positions = []
    notches = []
    for index, kind, name, _ in controls:
        control = located.get(name)
        if not control or control.get('kind') != 'position' or not control.get('notches'):
            continue
        source = ('SHUTTER' if name == 'shutter_speed_dial' else
                  'APERTURE' if name == 'aperture_ring' else
                  'FOCUS' if name == 'focus_mode_selector' else
                  'MANUAL' if name == 'auto_mode_selector_lever' else 'PROFILE')
        if source == 'PROFILE':
            setting, codes = profile_fact(firmware, control, settings)
        else:
            setting = 0
            codes = [notch_value(notch, index) for index, notch in enumerate(control['notches'])]
        first = 1 if source in ('SHUTTER', 'APERTURE') else 0
        if source == 'MANUAL':
            labels = firmware.profile['position_labels'].get(name, [])
            first = labels.index('MANUAL') if 'MANUAL' in labels else 1
        positions.append(dict(control=index, source=source, setting=setting, first=first,
                              keys=[notch['key'] for notch in control['notches']], codes=codes))
        for notch, key in enumerate(positions[-1]['keys']):
            notches.append((key, index, notch))

    notches.sort()
    if any(left[0] == right[0] for left, right in zip(notches, notches[1:])):
        raise StockInputError('two position controls use the same stock key')

    capabilities = dict(
        touch=any(kind == 'TOUCH' for _, kind, _, _ in controls),
        control_ring=any(name == 'control_ring' for _, _, name, _ in controls),
        eye_sensor=any(kind == 'EYE_SENSOR' for _, kind, _, _ in controls),
        levers=any(kind == 'LEVER' for _, kind, _, _ in controls),
        controls=len(controls))

    header = [
        f'/* Generated by gen_positions.py for {firmware_id}. */',
        '#ifndef FM_INPUT_EXR2_POSITIONS_TARGET_H',
        '#define FM_INPUT_EXR2_POSITIONS_TARGET_H',
        f'#define FM_INPUT_TARGET_CONTROL_COUNT {len(controls)}',
        f'#define FM_INPUT_MODE_FLAGS_ADDRESS {native["MODE_FLAGS_ADDRESS"]:#x}u',
        f'#define FM_INPUT_FOCUS_ADDRESS {native["FOCUS_ADDRESS"]:#x}u',
        f'#define FM_INPUT_SHUTTER_CODE_ADDRESS {native["SHUTTER_CODE_ADDRESS"]:#x}u',
        f'#define FM_INPUT_SHUTTER_STEP_SETTING {settings.get("UI_SETP_SHUTTER_STEP", 0):#x}',
        f'#define FM_INPUT_APERTURE_SETTING {settings.get("UI_SETP_FNUMBER", 0):#x}',
        'enum FM_InputTargetKind { FM_INPUT_TARGET_BUTTON, FM_INPUT_TARGET_DIAL, FM_INPUT_TARGET_LEVER,',
        '                          FM_INPUT_TARGET_RING, FM_INPUT_TARGET_TOUCH, FM_INPUT_TARGET_EYE_SENSOR };',
        'enum FM_InputTargetSource { FM_INPUT_TARGET_PROFILE, FM_INPUT_TARGET_MANUAL, FM_INPUT_TARGET_SHUTTER,',
        '                            FM_INPUT_TARGET_APERTURE, FM_INPUT_TARGET_FOCUS };',
        'struct FM_InputTargetControl { const char *name; unsigned char kind, positions; };',
        'struct FM_InputTargetPosition {',
        '    unsigned char control, count, source, first;',
        '    unsigned short setting;',
        '    const unsigned short *keys;',
        '    const int *codes;',
        '};',
        'struct FM_InputTargetNotch { unsigned short key; unsigned char control, notch; };',
        'extern const struct FM_InputTargetControl fm_input_controls[FM_INPUT_TARGET_CONTROL_COUNT];',
        'extern const struct FM_InputTargetPosition fm_input_positions[];',
        'extern const unsigned int fm_input_position_count;',
        'extern const unsigned char fm_input_position_index[FM_INPUT_TARGET_CONTROL_COUNT];',
        'extern const struct FM_InputTargetNotch fm_input_notches[];',
        'extern const unsigned int fm_input_notch_count;',
        'struct FM_InputTargetCapabilities { unsigned char touch, control_ring, eye_sensor, levers; unsigned int controls; };',
        'extern const struct FM_InputTargetCapabilities fm_input_capabilities;',
        '#endif',
    ]
    source = [
        f'/* Generated by gen_positions.py for {firmware_id}. */',
        '#include "input_positions_target.h"',
    ]
    source.append('const struct FM_InputTargetControl fm_input_controls[FM_INPUT_TARGET_CONTROL_COUNT] = {')
    source.extend(f'    {{{json.dumps(name)}, FM_INPUT_TARGET_{kind}, {count}}},' for _, kind, name, count in controls)
    source.append('};')
    source.append('const struct FM_InputTargetCapabilities fm_input_capabilities = '
                  f'{{{int(capabilities["touch"])}, {int(capabilities["control_ring"])}, '
                  f'{int(capabilities["eye_sensor"])}, {int(capabilities["levers"])}, {capabilities["controls"]}}};')
    for position in positions:
        source.append(array('keys_' + str(position['control']), position['keys'], 'unsigned short'))
        source.append(array('codes_' + str(position['control']), position['codes'], 'int'))
    source.append('const struct FM_InputTargetPosition fm_input_positions[] = {')
    for position in positions:
        source.append('    {%d, %d, FM_INPUT_TARGET_%s, %d, %#x, keys_%d, codes_%d},' % (
            position['control'], len(position['keys']), position['source'], position['first'],
            position['setting'], position['control'], position['control']))
    source.append('};')
    source.append('const unsigned int fm_input_position_count = %d;' % len(positions))
    index = []
    for control in range(len(controls)):
        match = next((offset for offset, position in enumerate(positions)
                      if position['control'] == control), None)
        index.append('0xff' if match is None else str(match))
    source.append('const unsigned char fm_input_position_index[FM_INPUT_TARGET_CONTROL_COUNT] = {%s};' % ', '.join(index))
    source.append('const struct FM_InputTargetNotch fm_input_notches[] = {')
    source.extend(f'    {{{key}, {control}, {notch}}},' for key, control, notch in notches)
    source.append('};')
    source.append('const unsigned int fm_input_notch_count = %d;' % len(notches))

    out.mkdir(parents=True, exist_ok=True)
    (out / 'input_positions_target.h').write_text('\n'.join(header) + '\n')
    (out / 'input_positions_target.c').write_text('\n'.join(source) + '\n')
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate, path_arguments=('--native-state',))
