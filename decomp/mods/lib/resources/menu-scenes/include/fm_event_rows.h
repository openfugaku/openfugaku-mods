/* The draw-callback word and UI command of a native scene.
 * Row size and the callback's offset come from the checked table of each body
 * (menu_scenes_target.h): X70-family rows are 28 bytes with the callback at +8,
 * X-T1 rows 16 bytes with it at +0. The command is at +24 of X70-family rows,
 * and in a second X-T1 table at a fixed distance in the same image. */
#ifndef FM_EVENT_ROWS_H
#define FM_EVENT_ROWS_H

#include "menu_scenes_target.h"

extern const unsigned int overlay_event_table[];

/* The selected target's row for a target scene number. */
#define FM_EVENT_DRAW_SLOT(scene) \
    ((unsigned int)&overlay_event_table + ((scene) - 1) * FUJIMOD_EVENT_ROW_BYTES + FUJIMOD_EVENT_ROW_DRAW)
/* The reference X70 row for a reference scene number: the source address of
 * FM_HOOK_WORD_AT. */
#define FM_EVENT_DRAW_SLOT_SOURCE(scene) \
    ((unsigned int)&overlay_event_table + ((scene) - 1) * FUJIMOD_EVENT_ROW_BYTES_SOURCE \
     + FUJIMOD_EVENT_ROW_DRAW_SOURCE)

/* The UI command that shows a scene; a scene past the table is returned as is. */
static inline unsigned int FM_sceneCommand(unsigned int scene)
{
    unsigned int row = (scene - 1) & 0xffff;
    if (row >= FUJIMOD_EVENT_COMMAND_COUNT) return scene;
    return *(const volatile unsigned int *)((unsigned int)&overlay_event_table + FUJIMOD_EVENT_COMMAND_OFFSET
                                            + row * FUJIMOD_EVENT_COMMAND_BYTES);
}

#endif
