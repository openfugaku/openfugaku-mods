/* EXR II stock menu event codes and key phases for x70_menu_types.h. A body's
 * menu_cursor_dispatch_event switches on the X70 event and kind codes (X-T1
 * 0x00f08520: keys 1, 2, 4..0xb, 0x10..0x15, 0x48..0x4b; level kinds 0x17,
 * 0x18; selection kinds 0x19..0x1a, 0x1f; close kinds 0x1c..0x1f) unless
 * target-facts/<firmware>.json maps them, as the X20's does; the generated
 * header then defines X70_MENU_CODE first. The key state namer maps the phases
 * as X70 ui_name_key_state 0x008f9294 does: 0 _KEY_ON, 0x40 _KEY_REPEAT, 0x80
 * _KEY_BREAK (X-T1 0x008156d8). */
#ifndef FM_MENU_ABI_CODES_H
#define FM_MENU_ABI_CODES_H

#ifndef X70_MENU_CODE
#define X70_MENU_CODE(code) (code)
#endif
#define X70_MENU_KEY_REPEAT 0x40u
#define X70_MENU_KEY_RELEASE 0x80u
#define X70_MENU_KEY_PHASE_MASK 0xc0u

#endif
