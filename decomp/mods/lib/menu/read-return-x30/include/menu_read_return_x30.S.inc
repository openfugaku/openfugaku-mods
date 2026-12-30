/* X30's receive packet lives in r5 after the native reader returns. The hook
 * records retain X70 reference sites and preimages for target relocation. */
.balign 4
.global x70_menu_read_return_a
.type x70_menu_read_return_a, %function
x70_menu_read_return_a:
    push {r0-r3,r12,lr}
    mov r1,r0
    mov r0,r5
    bl x70_menu_after_native_read
    str r0,[sp]
    pop {r0-r3,r12,lr}
    cmp r0,#0
    b ui_record_dispatch_loop_candidate+0x60
.size x70_menu_read_return_a, .-x70_menu_read_return_a
fm_hook_insn ui_record_dispatch_loop_candidate+0x64,x70_menu_read_return_a,0xe1500005

.balign 4
.global x70_menu_read_return_b
.type x70_menu_read_return_b, %function
x70_menu_read_return_b:
    push {r0-r3,r12,lr}
    mov r1,r0
    mov r0,r5
    bl x70_menu_after_native_read
    str r0,[sp]
    pop {r0-r3,r12,lr}
    cmp r0,#0
    b ui_record_dispatch_loop_candidate+0x198
.size x70_menu_read_return_b, .-x70_menu_read_return_b
fm_hook_insn ui_record_dispatch_loop_candidate+0x1a8,x70_menu_read_return_b,0xe3500000
