"""Fields of the stock input settings block (`ui_input_settings`) that guides read.

The block's layout is per body. Field names are
ui_input_settings's (X70 1.10). The X100T 1.11 and X30 1.03
offsets come from matching the X70 functions that read each field to their
same-instruction twins: ten twins read X70 `ccd_raw` (+0x6c) at +0x68, and the
read counts of every field from +0x58 to +0x6c reappear 4 bytes earlier on
both bodies. The X-E2S 1.11
offsets are its setters'. A body without
checked offsets refuses rather than reading the X70 layout. Bodies
with their own `$INPUT` block read it (stock_settings.block_fields).
"""
from tools.walkthroughs.stock_settings import block_fields, value

FIELDS = {
    'x70-110': dict(focus_mode=0x54, quality=0x60, ccd_raw=0x6c, cont_mode=0x10, sharpness=0x70),
    # X-E2S 1.11 and X-E2 4.11: setters matching X70's.
    'xe2s-111': dict(focus_mode=0x54, quality=0x60, ccd_raw=0x6c, cont_mode=0x10, sharpness=0x70),
    # The X-E2 RAW-only guide confirms the CCD RAW offset.
    'xe2-411': dict(focus_mode=0x54, quality=0x60, ccd_raw=0x6c, cont_mode=0x10, sharpness=0x70),
    'x100t-111': dict(focus_mode=0x50, quality=0x5c, ccd_raw=0x68, cont_mode=0xc, sharpness=0x6c),
    'x30-103': dict(quality=0x5c, ccd_raw=0x68, cont_mode=0xc),
}

# focus_mode: X100T +0x50 from its located layout.
# quality: JPEG quality, 1 FINE, 0 NORMAL. ccd_raw: 0 JPEG only, 1 RAW only, 2 RAW+JPEG.
# cont_mode: the DRIVE mode (tools/walkthroughs/drive.py CONTINUOUS for burst).
# sharpness: the SHARPNESS row's key. X100T 1.11 +0x6c was observed in the
# emulator: SHARPNESS 2 -> 1 -> 2 changed that word alone in the block's first
# 64 words. The X-E2 bodies' +0x70 is the word film-sims' custom_profile
# guides saw SHARPNESS change there before the field was named here.


def input_setting_address(camera, field):
    firmware = camera.catalog.firmware_id
    fields = FIELDS.get(firmware)
    if fields is None or field not in fields:
        raise ValueError(f'{firmware}: no checked ui_input_settings offset for {field}')
    return camera.symbols['ui_input_settings'] + fields[field]


def input_setting(camera, field):
    """The current value of one input settings field on this camera."""
    if block_fields(camera) is not None:
        return value(camera, field)
    return camera.word(input_setting_address(camera, field))


def drange_address(camera):
    """DYNAMIC RANGE's ui_input_settings word on this body (X70 +0x90, X100T +0x8c), from
    tools.bringup.input_settings_layout, which derives it from stock ui_apply_setting."""
    from tools.bringup.input_settings_layout import fields
    return camera.symbols['ui_input_settings'] + fields(camera.catalog.firmware_id)['drange'][0]
