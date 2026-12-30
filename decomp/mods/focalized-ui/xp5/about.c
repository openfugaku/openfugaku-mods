/* Rows that change nothing on the app's FUJIMOD page on X-Processor 5 bodies
 * (FUJIMOD), so a photo of the page names the build and
 * what the SD card loader and its page-table guard last saw.
 * - BUILD: the commit the image was built from, "+" when the tree had changes
 *   (lib/build-identity).
 * - LOADER: the loader's record of this boot (lib/stock-diagnostics), its
 *   attempt, the step it reached and the step's detail, as DIAGNOSTICS shows
 *   them ("1 14 1" is installed), or NONE when nothing was loaded from the
 *   card.
 * - PAGES: the guard's last count, its peak since this start, and the image's
 *   first page ("43 / 53 / 644"). The guard already keeps the peak; this row
 *   only reads that record, not the page-count cell again. NONE before the
 *   guard has polled. */
#include <stdint.h>
#include "fm_action.h"
#include "fm_build_identity.h"
#include "fm_menu_declare.h"
#include "fm_stock_diagnostics.h"

static void put(struct FM_Text *out, unsigned int *at, const char *text)
{
    while (*text && *at + 1u < sizeof out->utf8) out->utf8[(*at)++] = *text++;
    out->utf8[*at] = 0;
}

static void put_number(struct FM_Text *out, unsigned int *at, unsigned int value)
{
    char digits[10];
    unsigned int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && count < sizeof digits);
    while (count && *at + 1u < sizeof out->utf8) out->utf8[(*at)++] = digits[--count];
    out->utf8[*at] = 0;
}

void Focalized_xp5BuildText(struct FM_Text *out)
{
    unsigned int at = 0;
    out->resource = 0;
    put(out, &at, FM_BuildIdentity_commit);
}

void Focalized_xp5LoaderText(struct FM_Text *out)
{
    struct FM_StockDiagnosticsLoader loader = {0, 0, 0, 0, 0, 0, 0};
    unsigned int at = 0;
    out->resource = 0;
    if (!FM_StockDiagnostics_loader(&loader) || !loader.attempted) {
        put(out, &at, "NONE");
        return;
    }
    put_number(out, &at, loader.attempted);
    put(out, &at, " ");
    put_number(out, &at, loader.step);
    put(out, &at, " ");
    put_number(out, &at, loader.detail);
}

void Focalized_xp5PagesText(struct FM_Text *out)
{
    struct FM_StockDiagnosticsGuard guard;
    unsigned int at = 0;
    out->resource = 0;
    if (!FM_StockDiagnostics_guard(&guard) || !guard.polls) {
        put(out, &at, "NONE");
        return;
    }
    put_number(out, &at, guard.last);
    put(out, &at, " / ");
    put_number(out, &at, guard.peak);
    put(out, &at, " / ");
    put_number(out, &at, guard.first_page);
}

/* After HIDE FEATURES (features.c), a group of its own with a heading. */
FM_MENU(focalized_about,
    GROUP("ABOUT",
        INFO(build, "BUILD", Focalized_xp5BuildText),
        INFO(loader, "LOADER", Focalized_xp5LoaderText),
        INFO(pages, "PAGES", Focalized_xp5PagesText)));
FM_MENU_ATTACH(focalized_about, IN(fujimod_page), ORDER(2000));
