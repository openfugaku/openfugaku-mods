/* Are all of fast Clarity's words there? The builder and the loader check every old word, but at start-up the loader leaves a
 * word that differs alone and goes on. The pieces need each other, so this looks once, before a photo is likely. If one is
 * missing, stock's DSP program comes back from the firmware's own second copy and every photo takes the way that the guard has
 * for a failed check, until the camera is switched off; bursts stay without Clarity.
 *
 * The words themselves cannot be put back: once the camera runs, the firmware's code and tables are read-only.
 *
 * A branch is judged by its kind and by not being stock's: only the builder knows where it leads. */
#include "x70mod.h"
#include "fm_caches.h"
#include "fm_event.h"
#include "../../../include/fm_fast_clarity.h"
#include "fast_clarity.h"

extern const unsigned int FM_FastClarityRowJpeg[], FM_FastClarityRowRaf[];
extern volatile unsigned int FM_FastClarityGuard[];     /* guard.generated.S: word 1 is the state */
void FM_FastClarityKeepAfter16(void);
void FM_FastClarityKeepAfter18(void);

#define A_BRANCH 0xFFFFFFFFu            /* in the place of our word */
struct site { unsigned int at, stock, ours; };
#define SITE_WORD(at, stock, ours) {at, stock, ours},
#define SITE_POINTER(at, stock, symbol) {at, stock, (unsigned int)&symbol},
#define SITE_BRANCH(at, stock) {at, stock, A_BRANCH},
static const struct site sites[] = {
#include "sites.h"
};
#define SITES (sizeof sites / sizeof *sites)

#define PROGRAM7 0x016C4040u            /* in RAM, and writable: the DSP loads it from there */
#define PROGRAM7_SPARE 0x026BB200u      /* the firmware's second copy */
#define PROGRAM7_BYTES 0x60C0u

struct FM_FastClarityInstalled FM_FastClarity_installed;
volatile unsigned char FM_FastClarityReview[2];

void FM_FastClarity_quickReview(int quick) { FM_FastClarityReview[1] = quick != 0; }

static int there(const struct site *s)
{
    const unsigned int now = *(const volatile unsigned int *)s->at;
    return s->ours != A_BRANCH ? now == s->ours : (now >> 24 | 1u) == 0xEBu && now != s->stock;     /* b or bl */
}

static void stock_makes_them(void)
{
    unsigned int i;
    for (i = 0; i < PROGRAM7_BYTES; i += 4u)
        *(volatile unsigned int *)(PROGRAM7 + i) = *(const volatile unsigned int *)(PROGRAM7_SPARE + i);
    (void)FM_Caches_transfer((const void *)PROGRAM7, PROGRAM7_BYTES, FM_CACHES_CLEAN, FM_CACHES_NONE);
    FM_FastClarityGuard[1] = FM_FAST_CLARITY_STOCK;
}

static void look(void)
{
    unsigned int i;
    if (FM_FastClarity_installed.looked)
        return;
    for (i = 0; i < SITES; ++i)
        if (!there(&sites[i]) && !FM_FastClarity_installed.missing++)
            FM_FastClarity_installed.first = sites[i].at;
    if (FM_FastClarity_installed.missing)
        stock_makes_them();
    else
        FM_FastClarity_installed.bursts = 1;            /* (view.S asks `missing`) */
    FM_FastClarity_installed.looked = SITES;
}
FM_ON(FM_BootBackground, look);
