/* The X-T3 5.11's AF zone frame under an open Focal page (xt3_zone_frame.h). mod.json's
 * "target_sources" builds this file on the X-T3 and xt3_zone_frame_none.c on the other X-Processor 4
 * bodies. */
#include "xt3_zone_frame.h"
#include "fm_hook.h"
#include <string.h>

/* Zone AF frame over the menu. In AF ZONE the X-T3 draws the zone frame with the display controller's
 * own frame/grid registers, not as an OSD object, so the opaque page cannot cover it (SINGLE POINT's box
 * is an OSD object and is covered). Emulator diff of stock's display state (target display_state, 0xb0c bytes
 * per display; the register image starts at +0x6d0) between ZONE and SINGLE POINT: only the words
 * below differ, all zero in SINGLE POINT. While a page (MENU or Q) is up they hold their SINGLE POINT
 * values, so stock's commits write no zone frame; closing the page puts them back. */
extern char display_state[];
#define XT3_DISPLAY_SHADOW_BYTES 0xb0cu
static const unsigned short xt3_zone_words[] = {
    0x0e4, 0x604, 0x608, 0x618, 0x880, 0x88c, 0x8ac, 0x8b0, 0x8b4, 0x8b8, 0x8bc, 0x8c0, 0x8c4, 0x8c8,
    0x9a8, 0x9b4, 0x9b8, 0x9bc,
};
#define XT3_ZONE_WORDS (sizeof xt3_zone_words / sizeof xt3_zone_words[0])
static unsigned int xt3_zone_saved[2][XT3_ZONE_WORDS];
static unsigned char xt3_zone_held;
/* INPUT eFocusMode (target input_focus_mode): MODE_FOCUS_AF_ZONE 3 and MODE_FOCUS_CAF_ZONE 7 draw the
 * zone frame (emulator: SINGLE POINT reads 2, ZONE 3). */
extern volatile unsigned char input_focus_mode;
static int xt3_zone_mode(void) { return input_focus_mode == 3u || input_focus_mode == 7u; }
static volatile unsigned int *xt3_zone_word(unsigned int display, unsigned int i)
{
    return (volatile unsigned int *)(display_state + display * XT3_DISPLAY_SHADOW_BYTES + xt3_zone_words[i]);
}
/* +0x604 keeps its other bits (0x00080000 in both modes); its low byte is the zone's. */
static unsigned int xt3_zone_off(unsigned int i, unsigned int value)
{
    return xt3_zone_words[i] == 0x604 ? value & ~0xffu : 0u;
}
static void xt3_zone_clear(unsigned int display)
{
    unsigned int i;
    for (i = 0; i < XT3_ZONE_WORDS; ++i) {
        volatile unsigned int *word = xt3_zone_word(display, i);
        unsigned int value = *word, off = xt3_zone_off(i, value);
        if (value == off) continue;
        xt3_zone_saved[display][i] = value; /* also when stock rewrote it meanwhile (AF MODE changed) */
        *word = off;
    }
}
void Focalized_xt3ZoneHide(void)
{
    xt3_zone_clear(0);
    xt3_zone_clear(1);
    __sync_synchronize();
    xt3_zone_held = 1;
}
/* Stock rewrites the zone words whenever it refreshes the AF frame (choosing ZONE in the Q AF MODE
 * popup, emulator: about 20 commits with the frame before the page's next step). Clearing them right
 * before each commit keeps every one off the panel while a page is up. Core 3, display interrupt path:
 * word reads and writes only. */
int xt3_zone_commit_hook(unsigned int *args);
int xt3_zone_commit_hook(unsigned int *args)
{
    if (xt3_zone_held && args[0] < 2u) xt3_zone_clear(args[0]);
    return 0;
}
FM_HOOK_ENTRY_ARGS(display_layer_commit, xt3_zone_commit_hook);
void Focalized_xt3ZoneRestore(void)
{
    unsigned int display, i;
    if (!xt3_zone_held) return;
    xt3_zone_held = 0; /* the commit hook stops clearing first */
    __sync_synchronize();
    /* The saved words are the newest stock wrote (a ZONE chosen on the page included); they come back
     * only while a zone mode is set, so a mode left on the page leaves no zone frame behind. */
    if (xt3_zone_mode())
    for (display = 0; display < 2u; ++display)
        for (i = 0; i < XT3_ZONE_WORDS; ++i)
            if (xt3_zone_saved[display][i]) *xt3_zone_word(display, i) = xt3_zone_saved[display][i];
    memset(xt3_zone_saved, 0, sizeof xt3_zone_saved);
}
