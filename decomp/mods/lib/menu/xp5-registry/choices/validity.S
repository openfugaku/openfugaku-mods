.text
.balign 4

.global FM_MenuStock_choiceValidityEntry
FM_MenuStock_choiceValidityEntry:
    stp x29, x30, [sp, #-48]!
    stp x0, x1, [sp, #16]
    str x2, [sp, #32]
    mov w0, w1
    mov w1, w2
    bl FM_MenuStock_choiceValidity
    tbnz w0, #31, 1f
    ldp x29, x30, [sp], #48
    ret
1:
    ldp x0, x1, [sp, #16]
    ldr x2, [sp, #32]
    ldp x29, x30, [sp], #48
    /* Replay the stock entry, stp x29, x30, [sp, #-frame]!. */
    adrp x16, FM_MenuStock_choiceValidityFrame
    ldr x16, [x16, :lo12:FM_MenuStock_choiceValidityFrame]
    sub sp, sp, x16
    stp x29, x30, [sp]
    b menu_setting_validity + 4
