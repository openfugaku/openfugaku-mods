/* The X-M5 1.30 values the three 3:2 rows use (NOTES.md). */
#pragma once

/* MOVIE MODE UI values: 3.1K is slot 8, 3K is slot 9, FHD 3:2 takes the
 * FHD 17:9 slot. */
#define UI_31K 8
#define UI_3K 9
#define UI_FHD 3

/* Stock artwork and text ids of the rows. The artwork ids have no picture of
 * their own in stock. */
#define ICO_31K_VALUE 0xff000e4f
#define ICO_31K_LIST 0xff0001ac
#define ICO_31K_QUICK 0xff000c6a
#define ICO_3K_VALUE 0xff000e50
#define ICO_3K_LIST 0xff000c68          /* no 66 x 32 donor: hooks.S answers its size */
#define ICO_3K_QUICK 0xff000c69
#define ICO_FHD_LIST 0xff0001ab
#define ICO_FHD_QUICK 0xff000c3d
#define ICO_62K_BADGE 0xff000226        /* live view, the 6.2K slot */
#define ICO_62K_SMALL_BADGE 0xff0009fc
#define ICO_FHD_BADGE 0xff00022d        /* live view, the FHD slot */
#define ICO_FHD_SMALL_BADGE 0xff000a03
#define MSG_31K_TITLE 0x10f9
/* Stock's FHD 17:9 record names these; sizes.c checks them before copying it. */
#define STOCK_FHD_LIST_ICO 0xff000dd2
#define STOCK_FHD_TITLE_MSG 0x8e6
#define STOCK_FHD_NAME_MSG 0x1152
#define STOCK_FHD_QUICK_ICO 0xff000c47
#define MSG_31K_NAME 0x114e
#define MSG_3K_TITLE 0x1303
#define MSG_3K_NAME 0x1304
#define MSG_FHD_TITLE 0x1305
#define MSG_FHD_NAME 0x1306
