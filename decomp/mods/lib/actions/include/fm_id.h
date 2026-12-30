#ifndef FM_ID_H
#define FM_ID_H

#include <stdint.h>

typedef uint32_t FM_MenuId;
#define FM_MENU_NONE 0xffffffffu

/* Action and menu ids share one layout: the low 16 bits are the number the
 * build assigned to the declaration, and the high 16 bits are the item handle
 * for content computed while the camera runs.
 *
 * The numbers are divided once, here, so providers can register side by
 * side. A menu id and an action id are separate kinds of id, so a row and its
 * action may carry the same value. */

#define FM_ID_ANCHOR_FIRST     0x0100u /* anchors: the same number on every body */
#define FM_ID_ANCHOR_LAST      0x0fffu
#define FM_ID_STOCK_MENU_FIRST 0x1000u /* the camera's own menus and their rows' actions */
#define FM_ID_STOCK_MENU_LAST  0x1fffu
#define FM_ID_CATALOG_FIRST    0x2000u /* what the body's Q/Fn library enrolls */
#define FM_ID_CATALOG_LAST     0x2fffu
#define FM_ID_MOD_FIRST        0x3000u /* build-assigned mod declarations */
#define FM_ID_MOD_LAST         0xefffu
#define FM_ID_FOCAL_FN_PICKER  0xf000u /* the FocalUI recording shortcut's active action */
#define FM_ID_FOCAL_STOCK_FN_PICKER 0xf001u /* a native Fn choice in FocalUI */
#define FM_ID_FOCAL_EFFECT_PICKER 0xf002u /* a mod effect row in FocalUI's live picker */

static inline uint32_t FM_Id_make(uint16_t number, uint16_t item)
{
    return ((uint32_t)item << 16) | (uint32_t)number;
}

static inline uint16_t FM_Id_number(uint32_t id)
{
    return (uint16_t)(id & 0xffffu);
}

static inline uint16_t FM_Id_item(uint32_t id)
{
    return (uint16_t)(id >> 16);
}

#endif
