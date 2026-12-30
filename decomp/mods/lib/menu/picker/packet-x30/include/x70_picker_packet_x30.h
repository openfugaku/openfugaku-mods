/* X30 1.03 canvas packet: 0x019eb8f4 (X70 overlay_initialize_resource_item)
 * zeroes 0x70 bytes and stores the kind at +4; the film-picker panel
 * (overlay47 0x01c4ac40) stores each resource id at +0 (0x01c4b078,
 * 0x01c4b180: str r0,[fp,#-0x8c] after apply_menu_action_six/seven) and
 * draws it with 0x019eba50. */
#ifndef X70_PICKER_PACKET_H
#define X70_PICKER_PACKET_H
#define X70_PICKER_PACKET_ID 0
#define X70_PICKER_PACKET_BYTES 0x70
#endif
