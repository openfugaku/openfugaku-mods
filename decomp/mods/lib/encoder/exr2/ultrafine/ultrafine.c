/* ULTRAFINE and ULTRAFINE+RAW on EXR II. Stock preferences retain FINE or
 * FINE+RAW; the framework persists the extra choices globally on the SD card. */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70_mod_settings.h"
#include "media/metadata.h"
#include "ui/record/ui_input_settings.h"
#include "jpeg_max_setting.generated.h"
#include "../../include/fm_jpeg_output.h"
#include "../../include/fm_still_jpeg_ultrafine.h"
#include "../../include/target/fm_ultrafine_port.h"

#define MAX_KEY FM_ULTRAFINE_KEY
#define MAX_RAW_KEY FM_ULTRAFINE_RAW_KEY
extern struct metadata_async_state metadata_request_state;
extern const unsigned char metadata_primary_coefficients[], metadata_secondary_coefficients[], metadata_alternate_coefficients[];
extern unsigned char metadata_primary_table[], metadata_secondary_table[];
/* Framework trampoline: stock implementation without recursively entering the
 * registered extra-choice dispatcher. Its verified prologue is library-owned. */
extern void x70_settings_apply_stock(unsigned int, unsigned int);

X70_SHARED volatile unsigned int jpeg_max_enabled, jpeg_max_value;
X70_SHARED unsigned int jpeg_max_status, jpeg_max_encodes;
/* The qualities are withdrawn; nothing is registered unless they were offered. */
X70_SHARED static volatile unsigned int withdrawn;
static int added;

/* Read by core 1 (x70_stock_override_current, a still stage): uncached. */
X70_SHARED static unsigned int applying_stock;

/* IMAGE QUALITY's stock JPEG quality (1 FINE, 0 NORMAL) and RAW mode
 * (0 JPEG, 1 RAW, 2 +RAW) at the body's reviewed offsets. */
static unsigned int quality_field(unsigned int offset)
{
    return *(const volatile unsigned int *)((const unsigned char *)&ui_input_settings + offset);
}

static unsigned int current(void *unused)
{
    (void)unused;
    /* A recalled profile or a mode that changes the actual recording format
     * wins over the RAM override. Neither inspection nor drawing changes it.
     * Stock's own apply reads this profile value while it runs; report the
     * stock code then, or its quality lookup sees the extension key. */
    if (applying_stock || !jpeg_max_enabled || withdrawn || quality_field(JPEG_MAX_QUALITY_JPEG_FIELD) != 1)
        return X70_MOD_VALUE_NONE;
    if (quality_field(JPEG_MAX_QUALITY_RAW_FIELD) == 0) return MAX_KEY;
    if (quality_field(JPEG_MAX_QUALITY_RAW_FIELD) == 2) return MAX_RAW_KEY;
    return X70_MOD_VALUE_NONE;
}
bool FM_StillJpeg_ultrafineSelected(void)
{ return current(0) == MAX_KEY || current(0) == MAX_RAW_KEY; }

/* ULTRAFINE and ULTRAFINE+RAW reserve the whole-file ceiling for their JPEG (lib/encoder). */
static unsigned int ultra_fine_output(unsigned int stock)
{
    (void)stock;
    return FM_StillJpeg_ultrafineSelected() ? JPEG_ULTRA_FINE_FILE_BYTES : 0;
}

static void apply(void *unused, unsigned int key)
{
    (void)unused;
    if (key != MAX_KEY && key != MAX_RAW_KEY) return;
    /* Stock Apply ends by reading its profile value back through the
     * current-value gate (ui_read_quality_input_code, 0x9120dc). With the
     * flag still set, that read returns the extension key, which stock maps
     * to NORMAL. Clear the flag for the stock call so stock always holds
     * FINE or FINE+RAW underneath: a choice made again, a picker opened on
     * the extension, or a failed restore then falls back to that.
     * applying_stock (main) also keeps current() on the stock code. */
    jpeg_max_enabled = 0;
    applying_stock = 1;
    x70_settings_apply_stock(JPEG_MAX_QUALITY_SETTING, key == MAX_KEY ? 0 : 2);
    applying_stock = 0;
    jpeg_max_enabled = 1;
    jpeg_max_value = key;
}
static void clear(void *unused, unsigned int key)
{
    (void)unused;
    jpeg_max_enabled = 0;
    jpeg_max_value = key;
}
static int status(void *unused, unsigned int key)
{
    (void)unused;
    return ui_setting_availability(JPEG_MAX_QUALITY_SETTING,
                                   key == MAX_RAW_KEY ? 2 : 0);
}
static const char *const quality_names[] = {"ultra_fine", "ultra_fine_raw"};
X70_STOCK_CHOICE(quality_override, JPEG_MAX_QUALITY_SETTING, MAX_KEY, "image_quality", quality_names,
    .current=current, .apply=apply, .clear=clear, .status=status);
static void init(void)
{
    if (!added) return;
    jpeg_max_status = quality_override_register();
    (void)FM_StillJpeg_registerDemand(ultra_fine_output);
}
FM_ON(FM_BootScreenOn, init);

void FM_StillJpeg_offerUltrafine(bool offered)
{
    withdrawn = !offered;
    FM_UltrafineRows_show(offered);
    added = 1;
}

/* The saved JPEG's own capacity at ULTRA FINE, or 0. Thumbnails are kind 0
 * and secondary images kind 2. A RAW file also has a wide kind-1 JPEG
 * preview; only a destination owned by a main output record identifies the
 * saved JPEG. The RAF preview has its own retry policy. */
static unsigned int ultra_fine_capacity(const struct metadata_channel *channel,
                                        const struct metadata_request *request)
{
    if (!FM_StillJpeg_ultrafineSelected() || !request || &request->channel_a0 != channel ||
        request->kind_0c != 1 || request->attempts_04 != 10 || request->index_08 != 1 ||
        channel->width_00 <= 640) return 0;
    return jpeg_owned_output_capacity(channel->capacity_0c);
}

/* Request minimum quantizers for the first attempt. If stock reports an
 * output-capacity error, its bounded retry sequence chooses a coarser scale
 * for a valid image instead of repeating the overflowing tables. */
static void prepare_tables(struct metadata_channel *channel, int quality,
                           unsigned int option, unsigned int alternate)
{
    struct metadata_request *request = metadata_request_state.request_28;
    const unsigned int capacity = channel->enabled_24 == 1 ? ultra_fine_capacity(channel, request) : 0;
    unsigned int i;

    if (!capacity && channel->enabled_24 == 1 && request &&
        &request->channel_a0 == channel && request->kind_0c == 1)
        quality = jpeg_preview_retry(request, quality);
    FM_STOCK(metadata_prepare_tables)(channel, quality, option, alternate);
    if (!capacity) return;
    jpeg_prepare_output_bound(request, capacity);
    for (i = 0; i < 64; ++i) metadata_primary_table[i] = metadata_secondary_table[i] = 1;
    /* Retry math must start from the tables actually uploaded, rather
     * than stock FINE's nominal scale (31 on this firmware). Scale 16
     * produces these all-one tables; the stock still option is one. */
    if (option == 1) request->history_20[request->index_08].value = 16;
    ++jpeg_max_encodes;
}
FM_HOOK_ENTRY(metadata_prepare_tables, prepare_tables);
