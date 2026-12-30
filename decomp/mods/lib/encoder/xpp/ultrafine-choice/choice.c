/* ULTRAFINE and ULTRAFINE+RAW as two extra IMAGE QUALITY keys over FINE and FINE+RAW: an
 * X70_STOCK_CHOICE through lib/menu-stock-choices. The bank byte keeps the like key (FINE or
 * FINE+RAW) and the extra key lives in FUJIMOD/SETTINGS.JSN, as on the X70, so no mod value
 * reaches a settings bank, a custom slot or flash. */
#include "x70mod.h"
#include "x70_mod_settings.h"
#include "xpp_menu_stock.h"
#include "xpp_quality_keys.h"
#include "../../include/fm_still_jpeg_ultrafine.h"
#include "../../include/target/fm_ultrafine_port.h"
#include "fm_ultrafine_attempt.h"

#ifdef XPP_TARGET                       /* the X-Processor 4 compiler has no such target */
#pragma GCC target("general-regs-only")
#endif

#define QUALITY ((unsigned int)XPP_SETP_QUALITY)  /* UI_SETP_QUALITY */
#define ULTRA FM_ULTRAFINE_KEY
#define ULTRA_RAW FM_ULTRAFINE_RAW_KEY
#define MODE_REC 3u         /* ui_mode: REC 3, PLAY 4, SETUP_REC 5, SETUP_PLAY 6 */
#define MODE_SETUP_PLAY 6u

extern volatile unsigned char ui_mode;

X70_SHARED volatile unsigned int jpeg_max_enabled, jpeg_max_value;
X70_SHARED volatile int jpeg_max_status = -2;       /* enrollment result; -2 before the first offer */
/* The qualities are withdrawn; nothing is registered unless they were offered. */
X70_SHARED static volatile unsigned int withdrawn;
X70_SHARED volatile unsigned int jpeg_max_encodes;  /* first attempts given all-ones tables */

/* The last JPEG_MAX_TRACE table builds while a choice is selected, for the graph tests: which
 * encodes ran and which were changed. */
#define JPEG_MAX_TRACE 16u
X70_SHARED volatile unsigned int jpeg_max_trace_count;
X70_SHARED struct FM_UltrafineAttempt jpeg_max_trace[JPEG_MAX_TRACE];

static const unsigned int likes[] = XPP_QUALITY_LIKES;

static unsigned int like(unsigned int key)
{
    return likes[key != ULTRA];
}

/* The extra key only while the stock value underneath is its like key: a recalled C1-C7
 * profile, a card-less boot or a stock choice wins. */
static unsigned int current(void *unused)
{
    (void)unused;
    if (withdrawn || !jpeg_max_enabled || (jpeg_max_value != ULTRA && jpeg_max_value != ULTRA_RAW) ||
        x70_settings_current_stock(QUALITY) != like(jpeg_max_value))
        return X70_MOD_VALUE_NONE;
    return jpeg_max_value;
}

static bool selected(void)
{
    const unsigned int key = current(0);
    return key == ULTRA || key == ULTRA_RAW;
}

/* Allocation hooks must pass through before REC and in updater/JIG. */
bool FM_StillJpeg_ultrafineSelected(void) { return ui_mode == MODE_REC && selected(); }

static void apply(void *unused, unsigned int key)
{
    (void)unused;
    if (key != ULTRA && key != ULTRA_RAW) return;
    x70_settings_apply_stock(QUALITY, like(key));
    jpeg_max_enabled = 1;
    jpeg_max_value = key;
}

static void clear(void *unused, unsigned int key)
{
    (void)unused;
    jpeg_max_enabled = 0;
    jpeg_max_value = key;
}

static const char *const quality_names[] = { "ultra_fine", "ultra_fine_raw" };
X70_STOCK_CHOICE(jpeg_max_choice, QUALITY, ULTRA, "image_quality", quality_names,
    .current = current, .apply = apply, .clear = clear);

void FM_StillJpeg_offerUltrafine(bool offered)
{
    withdrawn = !offered;
    if (jpeg_max_status == -2) jpeg_max_status = jpeg_max_choice_register();
}

bool FM_StillJpeg_ultrafineWatching(void)
{
    const unsigned int mode = ui_mode;
    return mode >= MODE_REC && mode <= MODE_SETUP_PLAY && selected();
}

bool FM_StillJpeg_ultrafineFirstAttempt(const struct FM_UltrafineAttempt *attempt)
{
    return ui_mode == MODE_REC && attempt->kind == 1 && attempt->tag == 4 && attempt->attempts == 10 &&
        attempt->index == 1 && attempt->option == 1 && attempt->width > 640;
}

void FM_StillJpeg_recordUltrafineAttempt(const struct FM_UltrafineAttempt *attempt)
{
    struct FM_UltrafineAttempt *record = &jpeg_max_trace[jpeg_max_trace_count++ % JPEG_MAX_TRACE];
    *record = *attempt;
    record->mode |= ui_mode;
    if (attempt->mode & FM_ULTRAFINE_CHANGED) ++jpeg_max_encodes;
}
