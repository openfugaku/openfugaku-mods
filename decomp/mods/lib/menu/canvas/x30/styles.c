/* X30 1.03 film-picker text styles in the X70 92-byte packet view.
 *
 * X70 draws its film picker from the static table status_panel_01b04024:
 * sprite_table (0x1c64048); canvas_text.c reads packets 6, 8 and 10 of it.
 * X30 has no such table: its counterpart panel, overlay47 0x01c4ac40 (the
 * only caller of apply_menu_action_seven 0x01a4c3cc besides 0x01c476a0),
 * fills one stack packet at fp-0x8c per draw. 0x019eb8f4 (X70
 * overlay_initialize_resource_item) zeroes its 0x70 bytes and 0x019eba50
 * draws it. The X30 packet has no leading type word, so the fields
 * canvas_text.c uses are 4 bytes lower than in X70: wrap width +0x18,
 * cell height/width +0x2c/+0x2e, advance +0x30, attribute +0x38, colours
 * +0x3c/+0x40/+0x44 (read by 0x019eba50 at 0x019ebad0..0x019ebfac).
 * The values below are the immediates the panel stores; each equals the
 * matching X70 sprite_table entry except the title resource id. */
#include "../../canvas_native_internal.h"

const struct native_canvas_packet x70_canvas_picker_packets[11] = {
    /* Title: 0x01c4af94..0x01c4aff8 (X70 sprite_table[6], id 0xc27). */
    [6] = { .id = 0xb97, .style = 7, .x = 0x64, .y = 0xf,
            .unknown_1c = 0x14a, .unknown_1e = 0x1e,
            .unknown_30 = 0x1e, .unknown_32 = 0x1e, .unknown_34 = 0x1e,
            .attribute = 0xd, .primary_color = 0xffffff64 },
    /* Film name, id from 0x01a4c318: 0x01c4b074..0x01c4b0e8 (X70 [8]). */
    [8] = { .style = 7, .x = 0xc8, .y = 0xe1,
            .unknown_1c = 0xfa, .unknown_1e = 0x1e, .horizontal_alignment = 3,
            .unknown_30 = 0x1e, .unknown_32 = 0x1e, .unknown_34 = 0x1e,
            .attribute = 0xd, .primary_color = 0x64 },
    /* Description, id from 0x01a4c3cc: 0x01c4b17c..0x01c4b1f8 (X70 [10]). */
    [10] = { .style = 7, .x = 0xc8, .y = 0x110,
             .unknown_1c = 0xfa, .unknown_1e = 0x5c, .horizontal_alignment = 3,
             .unknown_30 = 0x18, .unknown_32 = 0x18, .unknown_34 = 0x1e,
             .attribute = 0xe, .primary_color = 0x64 },
};
