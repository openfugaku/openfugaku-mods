/* X-T10 1.31 film-picker text styles in the X70 92-byte packet view.
 *
 * X70 draws its film picker from the static table status_panel_01b04024:
 * sprite_table (0x1c64048, 72 packets of 92 bytes). The X-T10 has the same
 * table at overlay48 0x01c6d7b8: 57 of its 72 packets are byte-identical
 * to the X70's and the other 15 differ only in the resource id at +4
 * (0xff000134->0xff00012e, 0xff000037->0xff000033, 0xff000038->0xff000034,
 * the X-T10's resource numbering), so the shared canvas_data contract, which
 * needs the whole table byte-identical, refuses it. canvas_text.c reads
 * packets 6, 8 and 10 only; on the X-T10 those three are byte-identical to
 * the X70's. The values below are the X-T10 table's own bytes. */
#include "../../canvas_native_internal.h"

const struct native_canvas_packet x70_canvas_picker_packets[11] = {
    /* Title: X-T10 0x01c6d9e0 = X70 0x01c64270 (sha256 f7518a0820c6b0ac). */
    [6] = { .id = 0xc27, .style = 0x7, .x = 0x64, .y = 0xf,
            .unknown_1c = 0x14a, .unknown_1e = 0x1e, .unknown_30 = 0x1e,
            .unknown_32 = 0x1e, .unknown_34 = 0x1e, .attribute = 0xd,
            .primary_color = 0xffffff64 },
    /* Value: X-T10 0x01c6da98 = X70 0x01c64328 (sha256 d5ce2fc7d28c89f0). */
    [8] = { .style = 0x7, .x = 0xc8, .y = 0xe1, .unknown_1c = 0xfa,
            .unknown_1e = 0x1e, .horizontal_alignment = 0x3,
            .unknown_30 = 0x1e, .unknown_32 = 0x1e, .unknown_34 = 0x1e,
            .attribute = 0xd, .primary_color = 0x64 },
    /* Description: X-T10 0x01c6db50 = X70 0x01c643e0 (sha256 58ee3fcc9dd68822). */
    [10] = { .style = 0x7, .x = 0xc8, .y = 0x110, .unknown_1c = 0xfa,
            .unknown_1e = 0x5c, .horizontal_alignment = 0x3,
            .unknown_30 = 0x18, .unknown_32 = 0x18, .unknown_34 = 0x1e,
            .attribute = 0xe, .primary_color = 0x64 },
};
