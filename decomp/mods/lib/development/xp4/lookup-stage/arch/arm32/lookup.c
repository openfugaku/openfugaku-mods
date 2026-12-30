/* lib/development xp4/lookup-stage: FM_Development_requestLookupTable on a body whose colour lookup stage takes its table
 * from a table request (located: color_lut_table_request, color_lut_copies, color_lut_bank_identity,
 * color_lut_live_nodes). The X-Pro3 2.00 is the one located today.
 *
 * The stage (section 3) is enabled for every film with the bank's
 * one table, the identity (color_lut_bank_identity). The table request color_lut_table_request (request, output,
 * which) copies that table, for each processing id outside the toning path (ids 0, 1, 4..0xb; ACROS, MONOCHROME and
 * SEPIA are 2, 3 and 0xc..), into color_lut_copies + which * 0x8000 and stores the copy's address at output +0x28
 * (which 0, a still) or +0x24 (which 1, live view); stock's builders turn the copy into the register image. The hook
 * runs stock and then overwrites that copy with the requested table.
 *
 * Live view asks for its table only when it (re)starts (its only caller, the live builder 0x01f1d92c; emulator trace
 * 2026-12-12), so a request while it runs writes the table into stock's live copy and into the live block's node
 * registers (color_lut_live_nodes: 4,096 nodes, two words each, R | G << 16 then B: the table's own layout).
 *
 * RAM and registers only: nothing reaches flash or the camera's stored settings. Camera-tested by olakiril's
 * lut-films-xp4 on the X-Pro3 2.00 (2026-12-12 .. 14). */
#include <string.h>
#include "../../../../include/fm_development.h"
#include "fm_hook.h"

enum { TABLE_BYTES = FM_DEVELOPMENT_LOOKUP_BYTES, ID_OFFSET = 0x5a, STILL_OUT = 0x28, LIVE_OUT = 0x24 };

extern unsigned char color_lut_copies[];          /* stock's two 32 KiB copies: still, live */
extern const unsigned char color_lut_bank_identity[];
extern volatile unsigned int color_lut_live_nodes[];

static const unsigned short *volatile requested;  /* the caller's table, 0 for the camera's own */
static const unsigned short *volatile live_shown; /* the table the live lookup holds, 0 the identity */
static volatile unsigned int requests;            /* table requests seen: live view has run */

static int toning(unsigned int id) { return id == 2u || id == 3u || id >= 0xcu; }

void FM_Development_lookupRequest_stock(void);
int FM_Development_lookupRequest(unsigned int *args)
{
    unsigned char *request = (unsigned char *)args[0], *output = (unsigned char *)args[1];
    unsigned int which = args[2];
    const unsigned short *table = requested;
    unsigned int r = FM_ENTRY_ARGS_STOCK(FM_Development_lookupRequest,
                                         unsigned int (unsigned char *, unsigned char *, unsigned int))(request, output,
                                                                                                         which);
    ++requests;
    if (which < 2u && !toning(request[ID_OFFSET])) {
        unsigned char *copy;
        memcpy(&copy, output + (which ? LIVE_OUT : STILL_OUT), sizeof copy);
        if (copy == color_lut_copies + which * TABLE_BYTES) {
            if (table) memcpy(copy, table, TABLE_BYTES);
            if (which) live_shown = table;
        }
    }
    args[0] = r;
    return 1;
}
FM_HOOK_ENTRY_ARGS(color_lut_table_request, FM_Development_lookupRequest);

static void show_live(const unsigned short *table)
{
    const unsigned int *words = (const unsigned int *)(table ? (const void *)table : (const void *)color_lut_bank_identity);
    unsigned int i;
    memcpy(color_lut_copies + TABLE_BYTES, words, TABLE_BYTES);
    for (i = 0; i < TABLE_BYTES / 4u; ++i) color_lut_live_nodes[i] = words[i];
    live_shown = table;
}

int FM_Development_requestLookupTable(const unsigned short *table)
{
    requested = table;
    if (requests && table != live_shown) show_live(table);
    return 0;
}
