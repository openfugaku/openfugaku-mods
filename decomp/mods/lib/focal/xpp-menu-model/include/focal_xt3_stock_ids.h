/* Stock X-Processor 4 identifiers the Focalized UI pages name: setting properties, icon resource ids,
 * the icon container format and the boot walk's table sizes. */
#ifndef FOCAL_XT3_STOCK_IDS_H
#define FOCAL_XT3_STOCK_IDS_H

/* Setting properties the menu pages read or write: each body's facts (FOCAL_XP4_PROPERTY_* in its
 * target header or defines). */
enum Focalized_Xt3Property {
    FOCALIZED_XT3_PROPERTY_INTERVAL = FOCAL_XP4_PROPERTY_INTERVAL,
    FOCALIZED_XT3_PROPERTY_FILM = FOCAL_XP4_PROPERTY_FILM,
    FOCALIZED_XT3_PROPERTY_INFO_PICKER = FOCAL_XP4_PROPERTY_INFO_PICKER,
    FOCALIZED_XT3_PROPERTY_IMAGE_SIZE = FOCAL_XP4_PROPERTY_IMAGE_SIZE,
    FOCALIZED_XT3_PROPERTY_EDIT_FILE_NAME_FIRST = FOCAL_XP4_PROPERTY_EDIT_FILE_NAME_FIRST,
    FOCALIZED_XT3_PROPERTY_EDIT_FILE_NAME_SECOND = FOCAL_XP4_PROPERTY_EDIT_FILE_NAME_SECOND,
    FOCALIZED_XT3_PROPERTY_CREATE_FOLDER = FOCAL_XP4_PROPERTY_CREATE_FOLDER,
    FOCALIZED_XT3_PROPERTY_AUTHOR_INFO = FOCAL_XP4_PROPERTY_AUTHOR_INFO,
    FOCALIZED_XT3_PROPERTY_COPYRIGHT_INFO = FOCAL_XP4_PROPERTY_COPYRIGHT_INFO,
    FOCALIZED_XT3_PROPERTY_EDIT_CUSTOM_NAME = FOCAL_XP4_PROPERTY_EDIT_CUSTOM_NAME,
};

/* Stock's check box artwork, ICO_MENU_CHECKBOX_ON and ICO_MENU_CHECKBOX_OFF: the X-T3 5.11 ids, as
 * its icon name routine names them (the compares at 0x00f8b49c and 0x00f8ee5c). Icon ids are a
 * firmware's own, so another target names its pair as target defines. */
#ifndef FOCAL_XT3_ICON_CHECK_BOX_ON
#define FOCAL_XT3_ICON_CHECK_BOX_ON 0xff000125u
#endif
#ifndef FOCAL_XT3_ICON_CHECK_BOX_OFF
#define FOCAL_XT3_ICON_CHECK_BOX_OFF 0xff0004c1u
#endif

/* The first of the four badges stock's list writes beside GRAIN EFFECT where it is a group of ROUGHNESS and SIZE:
 * ICO_VALS_GRAIN_S_L, _S_S, _W_L and _W_S, one after the other in the icon name routine (STRONG or WEAK, LARGE or
 * SMALL). 0 on a body whose GRAIN EFFECT is one list (X-T3 5.11). */
#ifndef FOCAL_XT3_ICON_GRAIN
#define FOCAL_XT3_ICON_GRAIN 0u
#define FOCAL_XP4_PROPERTY_GRAIN_ROUGHNESS 0u
#endif

/* Stock icon resource ids are FOCALIZED_XT3_ICON_ID_BASE plus an index below its bound. */
enum Focalized_Xt3IconId {
    FOCALIZED_XT3_ICON_ID_BASE = 0xff000000u,
    FOCALIZED_XT3_ICON_ID_MASK = 0xfffu,
    FOCALIZED_XT3_ICON_CHECK_BOX_ON = FOCAL_XT3_ICON_CHECK_BOX_ON,
    FOCALIZED_XT3_ICON_CHECK_BOX_OFF = FOCAL_XT3_ICON_CHECK_BOX_OFF,
};

/* Private-use planes the film icons take code points from, last plane first. */
enum Focalized_Xt3IconPlane {
    FOCALIZED_XT3_PLANE_PICKER = 0x10f000u,
    FOCALIZED_XT3_PLANE_BADGE = 0x10e000u,
    FOCALIZED_XT3_PLANE_QUICK = 0x10d000u,
};

/* The GVFF icon container: its magic ("GVFF" read as a little-endian word), the path flag for the
 * even-odd fill rule, and the IEEE single fields the decoder takes apart. */
enum Focalized_Xt3GvffFormat {
    FOCALIZED_XT3_GVFF_MAGIC = 0x46465647u,
    FOCALIZED_XT3_GVFF_FILL_EVEN_ODD = 0x1900u,
    FOCALIZED_XT3_IEEE_SINGLE_MANTISSA_MASK = 0x7fffffu,
    FOCALIZED_XT3_IEEE_SINGLE_IMPLICIT_BIT = 0x800000u,
    FOCALIZED_XT3_IEEE_SINGLE_HALF = 0x3f000000u,
};

/* The first and last code point a three-byte UTF-8 sequence holds. */
enum Focalized_Xt3Utf8 {
    FOCALIZED_XT3_UTF8_THREE_BYTE_FIRST = 0x800u,
    FOCALIZED_XT3_UTF8_THREE_BYTE_LAST = 0xffffu,
};

/* The stock menu state's cursor-key array offset and the boot walk's table count (the X-T3 5.11 walks table keys
 * 0 .. 0x145). The count is a firmware's own: every target that builds the Focal menu names it, with no default. */
enum Focalized_Xt3StockMenuLayout {
    FOCALIZED_XT3_MENU_CURSOR_KEYS_OFFSET = 0x418,
    FOCALIZED_XT3_MENU_TABLE_KEYS = FOCAL_XT3_MENU_TABLE_KEYS,
};

/* The flags stock records with a value it applies from a list, and the event tag (class 0x103,
 * not an address) its calendar writes carry. */
enum Focalized_Xt3DateTime {
    FOCALIZED_XT3_APPLY_FLAGS = 0xf000,
    FOCALIZED_XT3_CALENDAR_EVENT_TAG = 0x0103 << 16,
};

#endif
