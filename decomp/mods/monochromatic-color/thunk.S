/* Replaces the serializer's mov r1, r6 before its luma-filter call; no flags are live. */
.section .text.monochromatic_color_thunk,"ax"
.global monochromatic_color_thunk
.type monochromatic_color_thunk,%function
monochromatic_color_thunk:
    mov r1, r6
    push {r0-r3, r12, lr}
    bl monochromatic_color_apply
    pop {r0-r3, r12, lr}
    b scan_serialize_configuration+0x258
.size monochromatic_color_thunk, .-monochromatic_color_thunk
