.text
.balign 4

/* Matching the UILIB leaf ABI, x0 is the resource ID and w1 the line. */
.macro text_index
    adrp x16, FM_UilibText_first
    ldr w16, [x16, :lo12:FM_UilibText_first]
    sub x16, x0, x16
    adrp x17, FM_UilibText_count
    add x17, x17, :lo12:FM_UilibText_count
    ldar w17, [x17]
    cmp x16, x17
.endm

.macro resume offset
    adrp x16, FM_UilibText_resume
    add x16, x16, :lo12:FM_UilibText_resume
    ldr x16, [x16, #\offset]
    br x16
.endm

.macro metric name, value, offset
.global \name
\name:
    text_index
    b.hs 1f
    /* Use the stock getter when UILIB has installed a layout for this ID. */
    adrp x17, FM_UilibText_layoutId
    ldr x17, [x17, :lo12:FM_UilibText_layoutId]
    ldr x17, [x17]
    cmp x0, x17
    b.eq 1f
    mov w0, #\value
    ret
1:
    mov x1, x0
    resume \offset
.endm

metric FM_UilibText_width, 30, 0
metric FM_UilibText_height, 36, 8
metric FM_UilibText_pitch, 48, 16

.global FM_UilibText_utf16
FM_UilibText_utf16:
    text_index
    b.hs 2f
    /* Stock enters this as an ordinary function, so C can answer. */
    b FM_UilibText_get
2:
    stp x29, x30, [sp, #-0x20]!
    resume 24
