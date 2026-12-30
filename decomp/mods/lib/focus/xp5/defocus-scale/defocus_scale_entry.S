/* Entry for both hooked reads of configuration byte 0x519f in
 * af_result_compute_measured_target. The locator's instruction contract
 * (tools/bringup/locators/xp5_af_defocus_scale.py) checks that each site is
 * `ldrsh w21, [x19, #D]; mov w0, #0x519f; bl read_config_byte`, so w0 holds the
 * key and the callee-saved w21 the signed defocus. Pass (key, defocus) to C,
 * which preserves x19..x29 and returns the scale in w0. */
.text
.align 2
.global FM_FocusDefocusScaleXp5_entry
.type FM_FocusDefocusScaleXp5_entry, %function
FM_FocusDefocusScaleXp5_entry:
    mov w1, w21
    b   FM_FocusDefocusScaleXp5_hook
.size FM_FocusDefocusScaleXp5_entry, .-FM_FocusDefocusScaleXp5_entry
