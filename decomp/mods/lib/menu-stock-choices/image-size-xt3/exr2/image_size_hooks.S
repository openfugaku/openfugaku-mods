#include "x70mod.h"
#include "shape_image_size_hook_sites.h"
.syntax unified
.arm

/* Replace only IMAGE SIZE's current-value case; the stock epilogue and
 * every other setting case remain unchanged. The generated target return is
 * selected from the checked shared value-return epilogue. */
.section .text.shape_image_size_current,"ax",%progbits
.global shape_image_size_current
.type shape_image_size_current,%function
shape_image_size_current:
    push {r1-r3, ip, lr}
    sub sp, sp, #4
    bl shape_current_image_size
    str r0, [fp, #-0x20]
    add sp, sp, #4
    pop {r1-r3, ip, lr}
    b ui_setting_current_value + SHAPE_IMAGE_SIZE_CURRENT_RETURN_OFFSET
.size shape_image_size_current,.-shape_image_size_current
fm_hook_insn ui_setting_current_value + SHAPE_IMAGE_SIZE_CURRENT_HOOK_OFFSET, shape_image_size_current, SHAPE_IMAGE_SIZE_CURRENT_EXPECTED_WORD

.ltorg
