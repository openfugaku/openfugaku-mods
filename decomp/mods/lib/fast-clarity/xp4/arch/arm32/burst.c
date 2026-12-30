/* Clarity in a burst (drive CL, CH). Stock switches Clarity off there by a rule; FM_FastClarityRules (view.S) leaves that rule
 * out, but only while the shot scheduler plans photos with Clarity from the list here (hooks.c, 0x025EF5D4). Stock's own list
 * knows Clarity for single photos and HDR only: a burst photo planned with it would begin Clarity before its exposure, and the
 * camera crashes.
 *
 * The list is stock's (0x025EE93C, 14 rows) with our conditions in it, and three rows more for a burst photo (condition 2).
 * A row: what to do; only photos of this kind; what has to be over. The scheduler reads neighbours for one act as one group. */
#include "x70mod.h"
#include "fast_clarity.h"

#define END 0xFFFFFFFFu
#define AT(address) ((const unsigned int *)(address))   /* stock's own conditions */

extern const unsigned int FM_FastClarityRowJpeg[], FM_FastClarityRowRaf[];
static const unsigned int burst[] = {2u, END}, developed[] = {0x67u, END}, copied[] = {0x41u, END}, never[] = {0xEBu, END};

const struct FM_FastClarityRow FM_FastClarityBurstList[] = {
    {0x40u, AT(0x025F1264u), AT(0x025EE9F0u)},          /* the lens copy: HDR */
    {0x40u, AT(0x025F126Cu), AT(0x025EE9F8u)},          /* a single photo: behind the developed picture (hooks.c) */
    {0x40u, burst, developed},
    {0x5Cu, AT(0x025F1294u), AT(0x025EEA20u)},          /* Clarity: HDR */
    {0x5Cu, AT(0x025F129Cu), AT(0x025EEA28u)},          /* a single photo: behind that copy */
    {0x5Cu, burst, copied},
    {0x3Au, 0, AT(0x025EEA30u)},
    {0x3Cu, 0, AT(0x025EEA38u)},
    {0x44u, 0, AT(0x025EEA40u)},
    {0x46u, 0, AT(0x025EEA48u)},
    {0x8Bu, AT(0x025F12A4u), AT(0x025EEA50u)},          /* the picture for the display */
    {0x8Bu, AT(0x025F12ACu), AT(0x025EEA58u)},
    {0x8Bu, AT(0x025F1274u), AT(0x025EEA00u)},
    {0x8Bu, AT(0x025F127Cu), AT(0x025EEA08u)},
    {0x8Bu, burst, never},                              /* 0xEB is stock's word for "not made" */
    {0x83u, FM_FastClarityRowJpeg, AT(0x025EEA10u)},    /* live view comes back */
    {0x83u, FM_FastClarityRowRaf, AT(0x025EEA18u)},
    {END, 0, 0},
};
