/* X-H2S 7.30 stock menu ABI for x70_menu_types.h. Field names keep their X70
 * decomp names; the offsets are this body's LP64 ones (static analysis of the
 * update image, no camera run).
 *
 * Node: 0x38 bytes. The five leading ints keep their X70 offsets; the
 * pointers are 8 bytes and 8-aligned, so parent +0x18, children +0x20 and
 * records +0x28 (menu_cursor_change_level 0x2d1d5c8, ui_menu_rebuild_visible_rows
 * 0x2d1d1c4), and the u16 value +0x30 (menu_cursor_dispatch_event 0x2d1cba0
 * copies it to the cursor). Child rows are {int key; pad; node *}, 16 bytes.
 * Records are 0x60 bytes.
 *
 * Cursor (menu_cursor, 0x274a8c8): the X70 fields up to saved_fd0 land at their
 * natural LP64 offsets (status +0x24, backup +0xfc4, saved keys +0xfd4).
 * Position history is cleared as 0x140 bytes from +0x195c on open (20
 * positions), so the saved keys cover (0x195c - 0xfd4) / 4 = 610 roots. Depth
 * +0x1a9c and value_1364 +0x1aa0 follow; then a 20-pointer node history
 * (cleared as 0xa0 bytes from +0x1aa8) and the active flag +0x1b48. */
#ifndef X70_MENU_ABI_H
#define X70_MENU_ABI_H

#define X70_MENU_POINTER_BYTES 8
#define X70_MENU_NODE_TARGET_FIELDS
#define X70_MENU_NODE_BYTES 0x38
#define X70_MENU_RECORD_WORDS 24
#define X70_MENU_CURSOR_STATUS_WORDS 1000
#define X70_MENU_CURSOR_ROOTS 610
#define X70_MENU_CURSOR_HISTORY 20
#define X70_MENU_CURSOR_TARGET_FIELDS struct x70_menu_node *node_history[20];
#define X70_MENU_CURSOR_ACTIVE 0x1b48

/* Stock menu events and kinds named by their X70 values. menu_cursor_dispatch_event
 * 0x2d1cba0 keeps X70's keys 1, 2 and 4 to 0xb and shifts 0x10..0x15 to 0x16..0x1b;
 * its level and selection kinds 0x17, 0x18, 0x19, 0x1a and 0x1f are 0x1d, 0x1e,
 * 0x1f, 0x20 and 0x25, and the close kinds 0x1c..0x1f are 0x22..0x25. Only that
 * band translates; any other constant fails to compile. */
#define X70_MENU_CODE(code) \
    ((code) + 6 + 0 * sizeof(char[(code) >= 0x10 && (code) <= 0x1f ? 1 : -1]))
/* Key phases: the key translation 0x0165c104 returns code | 0x400 for a repeat
 * (0x0165c1d4) and code | 0x800 for a release (0x0165c3dc). */
#define X70_MENU_KEY_REPEAT 0x400u
#define X70_MENU_KEY_RELEASE 0x800u
#define X70_MENU_KEY_PHASE_MASK 0xc00u

/* A stock node pointer named by its X70 field offset (parent_14, children_18
 * or records_1c) sits at 0x18, 0x20 or 0x28 here and takes an 8-byte pointer
 * hook. */
#define X70_MENU_NODE_WORD(node, offset, value, expected, phase) \
    _Static_assert((offset) == 0x14 || (offset) == 0x18 || (offset) == 0x1c, \
                   "X-H2S node pointer offset"); \
    FM_HOOK_PTR((X70MOD_ADDRESS)&node + 0x18 + 2 * ((offset) - 0x14), value, expected, phase)

#endif
