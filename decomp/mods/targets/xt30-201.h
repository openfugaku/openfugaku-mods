#ifndef XT30_201_TARGET_H
#define XT30_201_TARGET_H

/* xt30-201 (X-T30 2.01) target header for X-Processor 4 mod builds,
 * force-included into every unit (decomp/mods/targets/xt30-201.json "header").
 * It sets the target switches and capacities of the shared A7 libraries where
 * X-T30 2.01 differs from the X100F defaults. Static evidence unless a line
 * says otherwise.
 */

/* lib/xpp-gl-session/xt3-511, lib/xpp-osd-publish/xp4: the Focal frame and its pixmap surface are
 * the X-T3's 720x480; the session keeps the pixmap across a destroy and finishes GLES after each
 * run, as on the X-T3 5.11.
 * XP4_GL_PIXMAP_UNBIND_CALL: the X-T30's own ES-release "prepare the current API" call site for
 * the pixmap unbind hook. 0x0124db38 calls the render-buffer-adapter leaf 0x01213864 at the BL
 * 0x0124dc9c (word ebff16f0) for the pixmap surface kind; the X-T3 5.11 body calls it at
 * 0x0126c95c and the X-T4 2.12 at 0x013b8f34. Evidence is the graphics_wait_render_buffer_adapter
 * row in decomp/mods/targets/xt30-201.json. */
#define XP4_GL_FRAME_WIDTH 720u
#define XP4_GL_FRAME_HEIGHT 480u
#define XP4_GL_PIXMAP_WIDTH 720u
#define XP4_GL_RETAINS_PIXMAP 1u
#define XP4_GL_RUN_FINISHES 1u
#define XP4_GL_SCANOUT_FRAMES 0u    /* the displays scan stock's own pixmaps */
#define XP4_GL_COPY_SUBMIT 0u       /* not located: every copy moves the whole frame */
#define XP4_GL_PIXMAP_UNBIND_CALL 0x0124dc9cu

/* lib/custom-setting-extras: 20 values beside the stock record (the library default
 * is 8; CSLOTS.BIN is 8 + 7 * 20 * 8 bytes, as the X-T3 5.11 header sets) and 20
 * records per bank (the library default is 40; 20 is FM_CUSTOM_EXTRA_LEGACY_LIMIT,
 * the most an imported CSLOTS.BIN bank holds, as xt4-212 declares in
 * tools/bringup/mod_target.py). */
#define FM_CUSTOM_EXTRAS_MAX 0x14
#define FM_CUSTOM_EXTRA_RECORD_LIMIT 0x14
/* lib/film-effects: the I.Q. list's SHADOW TONE row key 0x2d. Copied by analogy:
 * recmenu_image_rows[11] is {0x2d, ...} on X-T3 5.11 (xt3-511.h, read from its
 * image) and on X-T4 2.12 (declared defines in tools/bringup/mod_target.py).
 * X-T30 2.01's own rows table is published at 0x0135e3ec in xt30-201.json, but
 * no located fact yet derives its row-11 key. */
#define XPP_SHADOW_TONE_ROW 0x2d

/* I.Q. uses word 1 for the current value and word 2 for the popup label.
 * Verified by the separate captions in the AWB PRIORITY walkthrough. */
#define FM_MENU_OPTION_CAPTION_WORD 1

/* decomp/mods/internal-data-backup/xpp/backup.c (X-Processor Pro path): the registered internal
 * serial-NOR read window. The X-T30 2.01 locator publishes the same window and
 * size as the X-T3 5.11 and X-T20 2.11 bodies: base 0xf0000000, 64 MiB.
 * Evidence: firmware/x-t30/2.01/facts.json facts.flash.value.window ("window 0xf0000000, 64 MiB", verified
 * 2026-11-18). The stock reader is 0x106f5a0; naming it for the backup mod is a
 * separate symbol decision. Static only: no camera backup has run for this
 * body. */
#define FM_INTERNAL_STORAGE_BASE 0xf0000000u
#define FM_INTERNAL_STORAGE_BYTES 0x04000000u
#define FM_INTERNAL_BACKUP_PREFIX "XT30"

/* lib/menu's SET UP > SCREEN SET-UP list (menu_entries.c): setup_show_table 0x013913ac holds these
 * rows and resources words; the pairs are its 20 stock {key, child} rows.
 * lib/menu/xpp/tests/test_screen_list_xt30.py checks them against the image. */
#define XPP_SCREEN_ROWS 0x01390f14u
#define XPP_SCREEN_RESOURCES 0x01390fbcu
#define XPP_SCREEN_STOCK_COUNT 20u
#define XPP_SCREEN_STOCK_ROWS \
    0x10au, 0x01382f2cu, 0x10bu, 0x013831ecu, 0x10cu, 0x01383834u, 0x10du, 0x0138902cu, \
    0x10eu, 0x013892ecu, 0x10fu, 0x01389934u, 0x110u, 0x0138ca24u, 0x111u, 0x0137d8acu, \
    0x112u, 0x01390ed4u, 0x113u, 0x01383e44u, 0x114u, 0x0138c234u, 0x115u, 0x0137d8ccu, \
    0x116u, 0x0138ee44u, 0x117u, 0x0137e464u, 0x118u, 0x01359dbcu, 0x11cu, 0x013857fcu, \
    0x11du, 0x013858c4u, 0x11eu, 0x01385734u, 0x11fu, 0x013859fcu, 0x195u, 0x01384f34u

/* lib/input/xpp/eye-sensor: the stock eye task's queue and its event-poll command.
 * Static only. */
#define FM_EYE_SENSOR_QUEUE 0x3c
#define FM_EYE_SENSOR_SCAN 0x1438

/* boot-flight-recorder: queue capacity and uncached alias as target facts
 * (the shared recorder reads FM_FLIGHT_RECORDER_*; X70's defaults are 192
 * records through its 0x40000000 alias). The X-T30 data region
 * (card_regions "located-0-data", 0x90000 bytes at 0xd90000 in
 * decomp/mods/targets/xt30-201.json) also holds the rest of the image, so
 * the queue holds 64 records; this body has no uncached alias (the same
 * target's "uncached_alias" is "0x0"), so the queue is read at its linked
 * address. */
#define FM_FLIGHT_RECORDER_CAPACITY 64u
#define FM_FLIGHT_RECORDER_UNCACHED_ALIAS 0u

#endif
