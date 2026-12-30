/* Entry for the three hooked branches to af_search_box_join in af_group_select_target.
 *
 *   x23  AF box record (u32 area mode at +0x10)
 *   w25  X search scale, w1  Y search scale, in tenths of the AF box
 *
 * Every hooked branch follows a call to read_config_byte with no caller-saved register but w1
 * live, and the join sets the flags and w0 itself, so C may be called here. The function has
 * saved its own LR. Leaves both scales as the policy wants them and continues at the join. */
.text
.align 2
.global FM_FocusSearchBoxXp5_entry
.type FM_FocusSearchBoxXp5_entry, %function
FM_FocusSearchBoxXp5_entry:
    str  x1, [sp, #-16]!
    ldr  w0, [x23, #0x10]
    mov  w1, w25
    bl   FM_FocusSearchBoxXp5_scale
    mov  w25, w0
    ldr  w0, [x23, #0x10]
    ldr  w1, [sp]
    bl   FM_FocusSearchBoxXp5_scale
    mov  w1, w0
    add  sp, sp, #16
    adrp x16, af_search_box_join
    add  x16, x16, :lo12:af_search_box_join
    br   x16
.size FM_FocusSearchBoxXp5_entry, .-FM_FocusSearchBoxXp5_entry
