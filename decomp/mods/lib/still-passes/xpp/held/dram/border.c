#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
/* The letters of the 35-TO-120 edge print (fm_still_border.h), linked packed:
 * unpacked (29,248 bytes, target/xpp_still_kept.h) on the UI task while the
 * user's settings or RANDOM EFFECTS' next look want them, and given back when
 * neither does (or, when a shot holds them then, after that shot). */
#include "../../include/xpp_still.h"
#include "../../include/xpp_shuffle.h"
#include "../../include/target/fm_still_link.h"
#include "../../include/target/fm_still_border_tables.h"
#include "../../../include/fm_still_border.h"
#include "letters.h"
#include "include/target/xpp_still_kept.h"

typedef struct { unsigned char pixels[FM_STILL_LETTERS_BYTES]; } Letters;
XPP_STILL_KEPT(letters, Letters)

/* For the checks: pictures that found no letters. */
volatile unsigned int borders_font_failed;
static volatile unsigned int building, applying;
static Letters *letters;
static volatile bool chosen, drawn;

static FM_BorderFont font = {FM_StillLetters_cols, FM_StillLetters_offsets, NULL, 0};

const FM_BorderFont *FM_StillBorderPrint(void) { return &font; }

static void unpack(unsigned char *out)
{
    const unsigned char *packed = FM_StillLetters_packed, *end = out + FM_STILL_LETTERS_BYTES;
    while (out < end) {
        unsigned int code = *packed++, count;
        if (code < 0x80u) {
            for (count = code + 1u; count; --count)
                *out++ = *packed++;
        } else {
            unsigned char value = (code & 0x40u) ? 255u : 0u;
            for (count = (code & 0x3fu) + 1u; count; --count)
                *out++ = value;
        }
    }
}

static void update_on_ui(void)
{
    const bool wanted = chosen || drawn;
    Letters *block;
    if (wanted == (letters != NULL) || xpp_heap_wait(update_on_ui))     /* never in the shot window */
        return;
    building = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (wanted) {
        block = letters_take();
        unpack(block->pixels);
        letters = block;
        __asm__ volatile("dmb" ::: "memory");
        font.data = block->pixels;
    } else if (!applying) {
        block = letters;
        font.data = 0;
        letters = 0;
        letters_give(block);
    }
    __asm__ volatile("dmb" ::: "memory");
    building = 0;
}

void FM_StillBorderChosen(bool print)
{
    chosen = print;
    xpp_heap_post(update_on_ui);
}

/* RANDOM EFFECTS, on the UI task between shots. */
void FM_StillBorderNextLook(const struct FM_XppNextLookDrawn *next)
{
    drawn = next->look && next->look->border == 2 + FM_BORDER_CONVERSION;
    update_on_ui();
}

bool FM_StillBorderHold(FM_StillBorderTables tables)
{
    if (tables != FM_STILL_BORDER_PRINT)
        return true;
    applying = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (!building && font.data)
        return true;
    applying = 0;
    ++borders_font_failed;
    if (!building)
        xpp_heap_post(update_on_ui);
    return false;
}

void FM_StillBorderRelease(FM_StillBorderTables tables)
{
    if (tables != FM_STILL_BORDER_PRINT)
        return;
    __asm__ volatile("dmb" ::: "memory");
    applying = 0;
    if (letters && !chosen && !drawn)
        xpp_heap_post(update_on_ui);
}
