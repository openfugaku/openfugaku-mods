#!/usr/bin/env python3
"""Generate the report shortcut and USB connection byte from the selected body's stock code."""
from hashlib import sha256
import json

from decomp.mods.lib.resources.stock_choice_inputs import StockInputs,StockInputError,run_generator


USB_STATUS='usb_debug_status_change_candidate'


def usb_connected_offset(firmware):
    """usbcont_event_buffers' debug-connected byte (X70 +0x1e0, X-E2S +0x1d8, X-T1 +0x234).

    Stock's status-change routine compares it with the event payload's low bit: +0x20
    MOVW/MOVT r3; LDR r2, [r3, #8]; LDR r2, [r2]; AND r1, r2, #1; LDRB r3, [r3, #offset]; CMP r1, r3."""
    from decomp.tools import stock_code
    entry=firmware.symbol(USB_STATUS)
    base=stock_code.mov_pointer(firmware.read,entry+0x20)
    code=[stock_code.instruction(firmware.read,entry+at) for at in range(0x28,0x3c,4)]
    load=code[3]
    if (not base or base[3]!=firmware.symbol('usbcont_event_buffers')
            or [(one.mnemonic,one.op_str) for one in (*code[:3],code[4])]!=[
                ('ldr','r2, [r3, #8]'),('ldr','r2, [r2]'),('and','r1, r2, #1'),('cmp','r1, r3')]
            or load.mnemonic!='ldrb' or not load.op_str.startswith('r3, [r3, #')):
        raise StockInputError('USB debug status routine differs')
    return int(load.op_str.removeprefix('r3, [r3, #').removesuffix(']'),0)


def generate(out,firmware_id):
    if firmware_id == 'xt20-211':
        out.mkdir(parents=True, exist_ok=True)
        (out/'report_input_target.c').write_text(
            '/* Generated selected firmware identity. */\nconst char report_firmware[]='
            + json.dumps(firmware_id) + ';\n')
        return {}
    from tools.bringup.applicability import back_control,delete_control
    from tools.bringup.control_mod import documents
    from tools.bringup.locators.firmware_image import FirmwareImage
    firmware=StockInputs(firmware_id);physical,ids=documents(firmware_id,firmware.json)
    # The delete button is held for the report (x70.c), found by its stock
    # DELETE press: the X-E2 and X-E2S call theirs Fn2. A body whose delete
    # button presses another stock key in shooting (the X-S10's DRIVE button)
    # names that catalog control in its target's delete_control. A body
    # without either holds its explicit Fn control instead.
    try:delete=delete_control(physical['controls'],firmware.target.get('delete_control'))
    except ValueError as error:raise StockInputError('Report target '+str(error)) from error
    candidates=({delete} if delete else
                set(physical['controls']) & {'control_ring_options_button','fn7_button'})
    if len(candidates)!=1:raise StockInputError('Report shortcut requires one delete or explicit Fn control')
    primary,=candidates
    back=back_control(physical['controls'])
    if back is None:raise StockInputError('Report shortcut requires one DISP_B control')
    # The catalog's scanner is the one tools.bringup located (tools/bringup/test_control_ids.py); its hash pins
    # the firmware's table here.
    view=FirmwareImage(firmware_id);scan=ids['scanner']
    raw=view.read(scan['base'],scan['count']*scan['stride'])
    if scan['stride'] not in (28,32) or sha256(raw).hexdigest()!=scan['sha256']:
        raise StockInputError('Report shortcut scanner table differs from the checked catalog')
    stable=ids['input_readers']['scanner']
    if (stable is None or stable['stable_offset'] not in (21,25) or stable['stable_width']!=1
            or (stable['pressed_value'],stable['released_value'])!=(1,0)):
        raise StockInputError('Report shortcut stable-contact ABI differs')
    routine=stable['routine']
    if sha256(view.read(routine['address'],routine['size'])).hexdigest()!=routine['sha256']:
        raise StockInputError('Report shortcut stable-contact reader bytes differ')
    values={};chord=[]
    for role,control in (('PRIMARY',primary),('BACK',back)):
        rows=[r for r in ids['inputs'] if r['target'].get('control_id')==control and r['scanner'] is not None]
        if len(rows)!=1:raise StockInputError('Report shortcut control lacks one scanner row: '+control)
        row,=rows;index=row['scanner']['index'];event=row['event']
        if not 0<=index<scan['count']:raise StockInputError('Report shortcut row is outside the scanner')
        record=raw[index*scan['stride']:(index+1)*scan['stride']]
        physical_key=row['scanner'].get('witness',{}).get('physical_key',event)
        if int.from_bytes(record[:4],'little') not in (event,physical_key):
            raise StockInputError('Report shortcut key, release group or repeat policy differs')
        if scan['stride']==28 and (record[8] or record[26:28]!=bytes(2)):
            raise StockInputError('Report shortcut key, release group or repeat policy differs')
        # EXR II press/repeat/release event offsets are retained by the
        # checked native scanner's key_update_repeat/key_record_debounce roles.
        values.update({role+'_ROW':index,role+'_KEY':event,
            role+'_REPEAT_KEY':event+0x40,role+'_RELEASE_KEY':event+0x80})
        chord.append(dict(role=role.lower(),control=control,row=index,event=event))
    # The EXR II presenter (x70.c) reads the USB connection byte; other
    # presenters do not, and a body without the routine cannot compile x70.c.
    try:firmware.symbol(USB_STATUS)
    except StockInputError:pass
    else:values['USB_CONNECTED_OFFSET']=usb_connected_offset(firmware)
    out.mkdir(parents=True,exist_ok=True)
    (out/'report_input_target.h').write_text(
        '/* Generated from the selected body scanner and physical controls. */\n'
        '#ifndef FUJIMOD_REPORT_INPUT_TARGET_H\n#define FUJIMOD_REPORT_INPUT_TARGET_H\n'
        +''.join(f'#define FUJIMOD_REPORT_{name} {value}u\n' for name,value in values.items())
        +'#endif\n')
    (out/'report_input_target.c').write_text('/* Generated selected firmware identity. */\nconst char report_firmware[]='+json.dumps(firmware_id)+';\n')
    (out/'report_input_target.json').write_text(json.dumps(dict(firmware_id=firmware_id,chord=chord,
        scanner=dict(base=scan['base'],count=scan['count'],stride=scan['stride'],sha256=scan['sha256'])),indent=2)+'\n')
    return firmware.inputs


if __name__=='__main__':run_generator(generate)
