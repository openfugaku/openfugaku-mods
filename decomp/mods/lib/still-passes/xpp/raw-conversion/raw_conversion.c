#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "x70mod.h"
#include "../include/xpp_still_conversion.h"
#include "../include/xpp_conversion_cache.h"
#include "../../include/fm_still_effects.h"
#include "../../include/fm_still_run_events.h"
#include "fm_raw_effects.h"
#include "passes.h"
#include <stdint.h>

extern volatile unsigned char ui_mode;
extern const volatile unsigned char playback_raw_record[];
extern const unsigned char playback_raw_developed_plane[];
extern const volatile unsigned char playback_raw_film, playback_raw_film_extension;

extern int FM_Xt20Raw_conversionRatio(unsigned short *width, unsigned short *height);

struct plane_descriptor {
    unsigned int format, source, bytes, pitch_bytes, width_bytes, height, flags;
};

extern void record_preview_crop(struct plane_descriptor *source, const struct plane_descriptor *out,
                                unsigned int *crop, unsigned int size, unsigned int aspect,
                                unsigned int shot_kind, unsigned int preview, unsigned int anchor);
extern const char record_preview_crop_call[];

enum {
    PLAY = 4, RECORD_CLASS = 0x28, PRIMARY = 0x70, RESIZE_SUPPRESSED = 0x2c93,
    CONVERSION_CLASS = 9, WIDTH = 6000, HEIGHT = 4000,
};

#ifdef XPP_STILL_RAW_EDITOR
extern int FM_Xt20Raw_outputRequest(unsigned int *size_index, unsigned int *quality_code);

/* The developed plane (playback_raw_developed_plane) after the last conversion: width | height << 16 while
 * it holds that conversion at full size, 0 while it holds a draft scaled back up (the editor's zoom). */
unsigned int FM_Xt20Raw_detailPlane;
/* Counts the conversions that wrote the developed plane. */
unsigned int FM_Xt20Raw_detailSerial;

enum {
    IMAGE_SIZE_FIELD = 0x822, QUALITY_FIELD = 0x42d,
};

static volatile unsigned char draft;

/* The editor previews as a draft and develops the JPEG it saves at full size.
 * Set before each Q; the next conversion consumes it, so stock's own RAW
 * CONVERSION, which stores what it previewed, never sees a draft. */
void FM_Xt20Raw_setDraft(int value)
{
    /* 2: a preview whose passes run at full size, for the editor's zoom (still unstraightened, so the
     * saved JPEG develops again). */
    draft = value == 2 ? 2u : value != 0;
}

/* Stock RAW CONVERSION record setup copies a fixed FINE/L config into the
 * record; for a save with a non-neutral output request, override the two
 * record fields after stock copies them and restore them after the record
 * job finishes. A draft preview keeps the stock record unchanged. */
static volatile unsigned char output_active;
static unsigned char output_saved_size, output_saved_quality;

static volatile unsigned char *raw_record(void)
{
    return (volatile unsigned char *)(uintptr_t)playback_raw_record;
}

/* The save hooks run once per conversion record: Thumb and -Os inside this A32 fast-path unit. */
#if defined(XPP_TARGET) && defined(XPP_THUMB_MODS)
#define RAW_CONVERSION_COLD __attribute__((target("thumb"), optimize("Os")))
#else
#define RAW_CONVERSION_COLD
#endif

void record_apply_configuration_hook_stock(void);
__attribute__((used)) RAW_CONVERSION_COLD static int record_apply_configuration_hook(unsigned int *args)
{
    void *const target = (void *)args[0];
    args[0] = FM_ENTRY_ARGS_STOCK(record_apply_configuration_hook,
        unsigned int (void *, const void *, const void *))(target, (const void *)args[1],
                                                           (const void *)args[2]);
    volatile unsigned char *record = raw_record();
    unsigned int size_index, quality_code;
    __atomic_store_n(&output_active, 0u, __ATOMIC_RELEASE);
    if (ui_mode == PLAY && target == (const void *)playback_raw_record &&
        record[RECORD_CLASS] == CONVERSION_CLASS && !draft &&
        FM_Xt20Raw_outputRequest(&size_index, &quality_code)) {
        output_saved_size = record[IMAGE_SIZE_FIELD];
        output_saved_quality = record[QUALITY_FIELD];
        record[IMAGE_SIZE_FIELD] = (unsigned char)size_index;
        record[QUALITY_FIELD] = (unsigned char)quality_code;
        __atomic_store_n(&output_active, 1u, __ATOMIC_RELEASE);
    }
    return 1;
}
FM_HOOK_ENTRY_ARGS(record_apply_configuration, record_apply_configuration_hook);

void record_process_job_hook_stock(void);
__attribute__((used)) RAW_CONVERSION_COLD static int record_process_job_hook(unsigned int *args)
{
    args[0] = FM_ENTRY_ARGS_STOCK(record_process_job_hook, unsigned int (void *))((void *)args[0]);
    if (__atomic_load_n(&output_active, __ATOMIC_ACQUIRE)) {
        volatile unsigned char *record = raw_record();
        record[IMAGE_SIZE_FIELD] = output_saved_size;
        record[QUALITY_FIELD] = output_saved_quality;
        __atomic_store_n(&output_active, 0u, __ATOMIC_RELEASE);
    }
    return 1;
}
FM_HOOK_ENTRY_ARGS(record_process_job, record_process_job_hook);
#endif

static int conversion_plane(const struct plane_descriptor *plane)
{
    return plane->format == 0 &&
           plane->source == (unsigned int)(uintptr_t)playback_raw_developed_plane &&
#ifdef XPP_STILL_RAW_EDITOR
           plane->pitch_bytes >= 2u && plane->width_bytes >= 2u &&
           plane->width_bytes <= plane->pitch_bytes && !(plane->width_bytes & 1u) &&
           plane->pitch_bytes <= WIDTH * 2u &&
           plane->height >= 1u && plane->height <= HEIGHT &&
#else
           plane->pitch_bytes == WIDTH * 2 && plane->width_bytes == WIDTH * 2 && plane->height == HEIGHT &&
#endif
           plane->bytes == plane->pitch_bytes * plane->height;
}

/* The capture kind is FM_Xt20Raw_stillKind (xpp_still_conversion.h). A camera RAF shot at DR 200 %
 * converts as 0x24 with the same format-0 plane at 0x13a80000 and the same 640-wide preview as the
 * emulator's 0x21 (camera BUG REPORT, 2026-11-29); accepting only 0x21 skipped the walk on the camera. */

int FM_Xt20Raw_monochrome(void)
{
    unsigned int film = playback_raw_film;
    unsigned int extension = playback_raw_film_extension;
    return film - 8u < 4u || extension - 10u < 4u;
}

void FM_Xt20Raw_crop(struct plane_descriptor *source, const struct plane_descriptor *out,
                    unsigned int *crop, unsigned int size, unsigned int aspect,
                    unsigned int shot_kind, unsigned int preview, unsigned int anchor)
{
    record_preview_crop(source, out, crop, size, aspect, shot_kind, preview, anchor);
    /* This call precedes the first blocking resize. The same primary
     * descriptor feeds the later kind-1 JPEG request. The second resize
     * reads the preview, so both small JPEGs inherit this walk. */
    if (ui_mode == PLAY && (const volatile void *)source == playback_raw_record + PRIMARY &&
        playback_raw_record[RECORD_CLASS] == CONVERSION_CLASS && FM_Xt20Raw_stillKind(shot_kind) &&
        !playback_raw_record[RESIZE_SUPPRESSED] && conversion_plane(source) &&
        out->format == 0 && out->pitch_bytes == 640 && out->width_bytes == 640 &&
        out->height && out->height <= 240) {
        unsigned int job = FM_Xt20Raw_takeConversion();
#ifdef XPP_STILL_RAW_EDITOR
        unsigned int preview = __atomic_exchange_n(&draft, 0u, __ATOMIC_ACQ_REL);
        __atomic_store_n(&FM_Xt20Raw_detailPlane, 0u, __ATOMIC_RELEASE);
        __atomic_add_fetch(&FM_Xt20Raw_detailSerial, 1u, __ATOMIC_ACQ_REL);
        const int drafted = job ? FM_Xt20Raw_convertPasses(source, out, job, preview) : 0;
        /* A saved photo's passes also straighten the plane, which the editor's view does not expect. */
        if (!drafted && (!job || preview) && source->pitch_bytes == source->width_bytes)
            __atomic_store_n(&FM_Xt20Raw_detailPlane, (source->width_bytes >> 1) | (source->height << 16),
                             __ATOMIC_RELEASE);
#else
        if (job)
            FM_XppStill_runConversion(source->source, WIDTH, HEIGHT, job);
#endif
    }
}

FM_HOOK_BL_SITE_AFTER(record_preview_crop_load, record_preview_crop_call, FM_Xt20Raw_crop);

/* The RAW editor's FILM EFFECTS request (lib/xpp-still's effects.c). */
static void answer_effects(const struct FM_StillEffectsAsked *asked)
{
    const struct FM_RawEffects *raw = FM_RawEffects_conversion(asked->shot->origin == FM_STILL_RAW_CONVERSION);
    if (!raw)
        return;
    *asked->effects = (struct FM_StillEffects){
        .halation = raw->halation, .halation_color = raw->halation_color, .halation_size = raw->halation_size,
        .mist = raw->mist, .mist_type = raw->mist_type,
        .leaks = raw->leaks, .leaks_color = raw->leaks_color, .leaks_expired = raw->leaks_expired,
        .leak_seed = raw->leak_seed,
    };
    *asked->answered = true;
}
FM_ON(FM_StillEffectsAsked, answer_effects);

static void answer_aspect(const struct FM_StillConversionAspectAsked *asked)
{
    if (FM_Xt20Raw_conversionRatio(asked->width, asked->height))
        *asked->answered = true;
}
FM_ON(FM_StillConversionAspectAsked, answer_aspect);
