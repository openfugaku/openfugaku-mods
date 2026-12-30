#!/usr/bin/env python3
"""Generate which of a body's key codes are a state of the body, not a key,
and which code each role of fm_input_keys.h has.

The catalog holds stock's own name of every key code. code_kind.c answers
FM_Input_codeKind from the generated list, so a screen that keeps the body's
keys from stock leaves it the focus switch, the SD card and the lens, and
FM_Input_keyCode from the names in ROLE_NAMES.
"""
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs, run_generator

OUTPUT = 'input_key_states_target.h'
# FM_INPUT_KEY_NOTIFICATION_MIN (fm_input.h): key codes are below it.
KEY_CODE_LIMIT = 0x300
# The names of the codes that are a state of the body: a detection line, the
# camera's rotation or a selector's position. Stock keeps its own record of
# each and acts on the change.
STATE_NAMES = {
    'KEY_ADP_DET', 'KEY_AF_CSM', 'KEY_BARRIER', 'KEY_BARRIER_CLOSE', 'KEY_BARRIER_OPEN', 'KEY_CARD_DET',
    'KEY_CRD_DET', 'KEY_DOOR', 'KEY_EXT_MICROPHONE', 'KEY_EXT_TERMINAL_DETECT',
    'KEY_FLASH_EXT', 'KEY_FLASH_POPUP', 'KEY_FOCUS_AF', 'KEY_FOCUS_CAF', 'KEY_FOCUS_MF', 'KEY_HDTV',
    'KEY_HVS_0', 'KEY_HVS_180', 'KEY_HVS_270', 'KEY_HVS_90', 'KEY_IRIS_AUTO', 'KEY_LENS_DET',
    'KEY_METER_AVE', 'KEY_METER_MULTI', 'KEY_METER_SPOT', 'KEY_OIS', 'KEY_RING_OFF', 'KEY_RING_ON',
    'KEY_RING_STDBY', 'KEY_USB', 'KEY_VIDEO',
}
# The names of the keys someone presses or turns. Two more stay keys: POWER,
# whose OFF is a release an open menu follows, and the eye sensor, whose press
# and release eye-sensor/ withholds and sends again.
PRESSED_NAMES = {
    'KEY_EYE_SENSOR',
    'KEY_AE', 'KEY_AEAF_LOCK', 'KEY_AE_LOCK', 'KEY_AF', 'KEY_AF_LOCK', 'KEY_CMD2_LEFT', 'KEY_CMD2_PUSH',
    'KEY_CMD2_RIGHT', 'KEY_CMDL_LEFT', 'KEY_CMDL_PUSH', 'KEY_CMDL_RIGHT', 'KEY_CONTINUOUS',
    'KEY_CRD_PLAY', 'KEY_CRD_USB', 'KEY_CTRLRING_CCW', 'KEY_CTRLRING_CW', 'KEY_CTRLRING_MF',
    'KEY_CTRLRING_ZOOM_TELE', 'KEY_CTRLRING_ZOOM_TELE2', 'KEY_CTRLRING_ZOOM_WIDE',
    'KEY_CTRLRING_ZOOM_WIDE2', 'KEY_DELETE', 'KEY_DIAL_DOWN', 'KEY_DIAL_UP', 'KEY_DISP_BACK', 'KEY_DOWN',
    'KEY_DRIVE', 'KEY_EV', 'KEY_EVF_LCD', 'KEY_EVF_OVF', 'KEY_EXPOSURE', 'KEY_EXTFUNCTION',
    'KEY_FACEDETECT', 'KEY_FMODE', 'KEY_FOCUS', 'KEY_FOCUS_CONTROL', 'KEY_FOCUS_DIST',
    'KEY_FOCUS_RING_LEFT', 'KEY_FOCUS_RING_MOVE', 'KEY_FOCUS_RING_RIGHT', 'KEY_FOCUS_SET', 'KEY_FUNCTION',
    'KEY_FUNCTION2', 'KEY_FUNCTION3', 'KEY_GRIP_CMD2_LEFT', 'KEY_GRIP_CMD2_RIGHT', 'KEY_GRIP_CMDL_LEFT',
    'KEY_GRIP_CMDL_RIGHT', 'KEY_HOME', 'KEY_INFO', 'KEY_ISO', 'KEY_LDISP', 'KEY_LEFT', 'KEY_MACRO',
    'KEY_MA_MENU', 'KEY_METER', 'KEY_MOVIE_REC', 'KEY_ND_FILTER', 'KEY_OK', 'KEY_ONEPUSH_AF', 'KEY_PLAY',
    'KEY_POWER', 'KEY_PS', 'KEY_Q', 'KEY_R1_S1', 'KEY_R1_S2', 'KEY_R2_S1', 'KEY_R2_S2', 'KEY_RAW',
    'KEY_RIGHT', 'KEY_RING_DOWN', 'KEY_RING_DOWN_1', 'KEY_RING_DOWN_2', 'KEY_RING_DOWN_3',
    'KEY_RING_DOWN_4', 'KEY_RING_STOP', 'KEY_RING_UP', 'KEY_RING_UP_1', 'KEY_RING_UP_2', 'KEY_RING_UP_3',
    'KEY_RING_UP_4', 'KEY_S1', 'KEY_S2', 'KEY_SP_BLURREDUCTION', 'KEY_SP_NATURALANDFLASH_MODE',
    'KEY_SP_NATURALPHOT', 'KEY_SP_NIGHTVIEW', 'KEY_STARTFACT_CDW', 'KEY_STARTFACT_POWER',
    'KEY_STARTFACT_S1', 'KEY_UP', 'KEY_VIEW', 'KEY_WB', 'KEY_WHEELDIAL_CCW', 'KEY_WHEELDIAL_CW',
    'KEY_WIFI', 'KEY_WLAN', 'KEY_ZOOMRING_DOWN', 'KEY_ZOOMRING_UP', 'KEY_ZOOM_TELE', 'KEY_ZOOM_TELE2',
    'KEY_ZOOM_WIDE', 'KEY_ZOOM_WIDE2',
}
# The stock key of each role (enum FM_InputKey). KEY_CMDL is the command dial at
# the thumb, or the X70's command control there; the front dial's KEY_CMD2 and
# the pushes stay without a role until something needs them.
ROLE_NAMES = {
    'MENU_OK': 'KEY_OK', 'DISP_BACK': 'KEY_DISP_BACK', 'PLAY': 'KEY_PLAY', 'Q': 'KEY_Q',
    'SHUTTER_HALF': 'KEY_S1', 'SHUTTER_FULL': 'KEY_S2',
    'UP': 'KEY_UP', 'RIGHT': 'KEY_RIGHT', 'DOWN': 'KEY_DOWN', 'LEFT': 'KEY_LEFT',
    'REAR_DIAL_LEFT': 'KEY_CMDL_LEFT', 'REAR_DIAL_RIGHT': 'KEY_CMDL_RIGHT',
}


# The stock key of each button without a role (enum FM_InputButton) that something needs here.
BUTTON_NAMES = {'POWER': 'KEY_POWER', 'EYE_SENSOR': 'KEY_EYE_SENSOR'}


def role_codes(rows, wanted=ROLE_NAMES):
    """{role or button: the code of its stock key}, for those this body names a key for."""
    codes = {row['name']: row['event'] for row in rows if 0 < row['event'] < KEY_CODE_LIMIT}
    return {role: codes[name] for role, name in wanted.items() if name in codes}


def state_codes(rows):
    """The body's state codes, sorted, from stock's own key names. A name in
    neither set stops the build: a state taken for a key is lost under an open
    menu, and nothing says so on the camera."""
    names = {row['event']: row['name'] for row in rows if row['event'] < KEY_CODE_LIMIT}
    unknown = sorted(name for name in names.values()
                     if not name.startswith('KEYEVENT_') and name not in STATE_NAMES | PRESSED_NAMES)
    if unknown:
        raise StockInputError('stock key names that are neither a state nor a pressed key: ' + ', '.join(unknown))
    return sorted(code for code, name in names.items() if name in STATE_NAMES)


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    names = firmware.control_ids.get('native_key_names')
    if not names:
        raise StockInputError(f'{firmware_id}: the catalog has no native key names')
    states = state_codes(names['rows'])
    roles = role_codes(names['rows'])
    buttons = role_codes(names['rows'], BUTTON_NAMES)
    out.mkdir(parents=True, exist_ok=True)
    (out / OUTPUT).write_text(
        f'/* Generated by gen_key_states.py from the {firmware_id} catalog\'s native key names. */\n'
        'static const unsigned short fm_input_states[] = {%s};\n' % ', '.join(map(hex, states)) +
        'static const unsigned short fm_input_role_codes[FM_InputKey_COUNT] = {\n' +
        ''.join(f'    [FM_InputKey_{role}] = {code:#x},\n' for role, code in roles.items()) + '};\n' +
        'static const unsigned short fm_input_button_codes[FM_InputButton_COUNT] = {\n' +
        ''.join(f'    [FM_InputButton_{button}] = {code:#x},\n' for button, code in buttons.items()) + '};\n')
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
