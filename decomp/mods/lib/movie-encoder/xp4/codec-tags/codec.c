/* X-T30 II 2.04. Keep native container, audio and file management.
 * Playback follows the file, never the current recording selection. */
#include <stddef.h>
#include <stdint.h>
#include "x70mod.h"
#include "fm_hook.h"
#include "x70_mod_settings.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_stock.h"
#include "../../include/fm_movie_encoder.h"

#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif

enum {
    FILE_FORMAT = 0x3c5, MOV_AVC = 1, MP4_AVC = 3,
    MOV_HEVC = 16, MP4_HEVC = 17, BANK_CONTAINER = 0x5ad,
    FLOG = 0x558, FLOG_ON = 0, FLOG_OFF = 1,
    FLOG2_CURVE = 16, BANK_OUTPUT_ROUTE = 0x592,
};
extern const volatile uint8_t custom_setting_mode[], movie_high_speed;
static X70_SHARED volatile bool offered;
static X70_SHARED volatile unsigned int movie_hevc_choice;
static X70_SHARED volatile unsigned int log_transfer;

static unsigned int remembered(void *context)
{
    unsigned int key = movie_hevc_choice;
    return key ? key : X70_MOD_VALUE_NONE;
}

static unsigned int current(void *context)
{
    /* Stock 0x1150a8c stores the translated container (MOV 0, MP4 1).
     * A different bank or high-speed mode must not inherit this choice. */
    unsigned int key = movie_hevc_choice;
    if (!offered || !key || movie_high_speed != 1 || key - MOV_HEVC != custom_setting_mode[BANK_CONTAINER])
        return X70_MOD_VALUE_NONE;
    return key;
}

static void select_format(void *context, unsigned int key)
{
    movie_hevc_choice = key == MOV_HEVC || key == MP4_HEVC ? key : 0;
    if (!movie_hevc_choice) log_transfer = 0;
}

/* Sole caller 0x221ecec latches the result at job+0xaa4a. Both the encoder
 * (0x22278f0) and sample entry builder (0x222aec4) consume that same byte.
 * No late header override, UI calls from the record task or persistent writes. */
int movie_hevc_get(unsigned int *args)
{
    if (current(0) == X70_MOD_VALUE_NONE) return 0;
    args[0] = 1;
    return 1;
}
FM_HOOK_ENTRY_ARGS(movie_codec_get, movie_hevc_get);

/* general_level_idc follows the 96-bit profile/tier prefix (including
 * level) at RBSP index 15 in VPS and 12 in SPS, excluding NAL headers.
 * Skip emulation-prevention bytes rather than assuming a fixed offset. */
static unsigned int nal_level(const unsigned char *array, unsigned int index)
{
    if (*(const unsigned short *)(array + 2) != 1) return 0;
    unsigned int length = *(const unsigned short *)(array + 4);
    if (length > 256) return 0;
    const unsigned char *nal = array + 6;
    unsigned int zeros = 0;
    for (unsigned int i = 2; i < length; ++i) {
        if (zeros == 2 && nal[i] == 3) {
            zeros = 0;
            continue;
        }
        if (!index--) return nal[i];
        zeros = nal[i] ? 0 : zeros + 1;
    }
    return 0;
}


static unsigned char *gate_track(const unsigned char *job)
{
    const unsigned char *file = *(const unsigned char *const *)(job + 0x6014);
    unsigned char *track = *(unsigned char *const *)(file + 0x124a8);
    if (*(const uint16_t *)(track + 0x258) == 4176 && *(const uint16_t *)(track + 0x25a) == 2784)
        return track;
    enum { width = 3840 };
    return *(const uint16_t *)(track + 0x258) == width &&
           *(const uint16_t *)(track + 0x25a) == width * 2 / 3 ? track : NULL;
}

/* The static UHD row supplies hvcC's initial level before the encoder
 * runs. Reconcile the open-gate header after stock copies its real NALs,
 * before serialization. Leave standard modes and both NALs untouched. */
FM_HOOK_ENTRY_ARGS(movie_header_finalize, hevc_finalize);
int hevc_finalize(unsigned int *args)
{
    const unsigned char *job = (const unsigned char *)args[0];
    if (job[0xaa4a] != 1) return 0;
    unsigned char *track = gate_track(job);
    if (!track) return 0;

    args[0] = FM_ENTRY_ARGS_STOCK(hevc_finalize, unsigned int(const unsigned char *))(job);
    if (track[0x2b8] == 3) {
        const unsigned char *vps = track + 0x2ba;
        unsigned int level = nal_level(vps, 15);
        if (level && level == nal_level(vps + 0x40c, 12))
            track[0x2a8] = level;
    }
    return 1;
}

/* Both drive modes also have a My Menu copy sharing the same arrays. */
#define FORMAT_HEADER(name, header) \
    FM_HOOK_WORD((unsigned int)header + XPP_MENU_ROWS_OFFSET, name##_choices, name##_rows, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)header + XPP_MENU_RESOURCES_OFFSET, name##_records, name##_resources, FM_PHASE_STARTUP)
#define FORMAT_LIST(name) \
    extern const char name##_table[], name##_alt_table[]; \
    extern const struct xpp_stock_row name##_rows[]; \
    extern const struct xpp_stock_record name##_resources[]; \
    static const char *const name##_headers[] = {name##_table, name##_alt_table, 0}; \
    static struct xpp_stock_row name##_choices[5] = { \
        {MOV_AVC, 0}, {MP4_AVC, 0}, {XPP_STOCK_ROW_END, 0} \
    }; \
    static struct xpp_stock_record name##_records[4]; \
    FORMAT_HEADER(name, name##_table); \
    FORMAT_HEADER(name, name##_alt_table)
FORMAT_LIST(recmenu_movie_format);
FORMAT_LIST(recmenu_still_format);

#define FORMAT_BINDING(name) \
    { name##_rows, name##_resources, 2, 2, name##_choices, name##_records, name##_headers, \
      .text_word = 1, .second_word = 2, .icon_word = -1, .tile_word = -1, .badge_word = 3 }
static const struct xpp_stock_list lists[] = {
    FORMAT_BINDING(recmenu_movie_format), FORMAT_BINDING(recmenu_still_format),
};
XPP_STOCK_BINDING(movie_format, FILE_FORMAT, lists, .forward_apply = 1, .session_only = 1);

XPP_MENU_TEXT(hevc_mov, "MOV HEVC 10bit");
XPP_MENU_TEXT(hevc_mp4, "MP4 HEVC 10bit");
XPP_MENU_TEXT(hevc_help, "HEVC 10bit / NORMAL SPEED ONLY");
static const unsigned int likes[] = {MOV_AVC, MP4_AVC};
static const struct xpp_menu_stock_label labels[] = {
    {.text = &hevc_mov, .badge = XPP_MENU_TEXT_WORD(hevc_help)},
    {.text = &hevc_mp4, .badge = XPP_MENU_TEXT_WORD(hevc_help)},
};
static int hidden(unsigned int key, unsigned int shown)
{
    (void)shown;
    return key >= MOV_HEVC && !offered;
}
XPP_MENU_STOCK_ROWS(hevc_rows, movie_format, MOV_HEVC, likes, labels, .hidden = hidden);
static const char *const formats[] = {"mov_hevc", "mp4_hevc"};
X70_STOCK_CHOICE(hevc_format, FILE_FORMAT, MOV_HEVC, "movie_format", formats,
                 .current = current, .remembered = remembered, .apply = select_format, .clear = select_format);

/* F-Log's two native menu copies use the same row and resource arrays.
 * Keep the standard ON key underneath the volatile transfer preference. */
extern const char recmenu_flog_table[], recmenu_flog_alt_table[];
extern const struct xpp_stock_row recmenu_flog_rows[];
extern const struct xpp_stock_record recmenu_flog_resources[];
static const char *const log_headers[] = {recmenu_flog_table, recmenu_flog_alt_table, 0};
static struct xpp_stock_row recmenu_flog_choices[4] = {
    {FLOG_ON, 0}, {FLOG_OFF, 0}, {XPP_STOCK_ROW_END, 0}
};
static struct xpp_stock_record recmenu_flog_records[3];
FORMAT_HEADER(recmenu_flog, recmenu_flog_table);
FORMAT_HEADER(recmenu_flog, recmenu_flog_alt_table);
static const struct xpp_stock_list log_lists[] = {
    {recmenu_flog_rows, recmenu_flog_resources, 2, 1, recmenu_flog_choices,
     recmenu_flog_records, log_headers, .text_word = 1, .second_word = 2,
     .icon_word = -1, .tile_word = -1, .badge_word = -1},
};
XPP_STOCK_BINDING(movie_log, FLOG, log_lists, .forward_apply = 1, .session_only = 1);

static unsigned int log_remembered(void *context)
{
    return log_transfer ? log_transfer : X70_MOD_VALUE_NONE;
}

static unsigned int log_current(void *context)
{
    if (current(0) == X70_MOD_VALUE_NONE || custom_setting_mode[BANK_OUTPUT_ROUTE] != 1)
        return X70_MOD_VALUE_NONE;
    return log_remembered(context);
}

bool FM_MovieEncoder_hevcLogActive(void)
{
    return log_current(0) != X70_MOD_VALUE_NONE;
}

bool FM_MovieEncoder_hevcOffered(void)
{
    return offered;
}

static int log_unavailable(void *context, unsigned int key)
{
    return movie_high_speed != 1 || custom_setting_mode[BANK_CONTAINER] > 1;
}

static void select_log(void *context, unsigned int key)
{
    /* This row opts into HEVC without changing Fuji's container setting.
     * DISP/BACK restores the codec separately, before the native bank copy. */
    if (key == FLOG2_CURVE && !xpp_menu_stock_restoring())
        select_format(context, MOV_HEVC + custom_setting_mode[BANK_CONTAINER]);
    log_transfer = key == FLOG2_CURVE ? key : 0;
}

XPP_MENU_TEXT(log_curve, "F-Log2 + HEVC");
XPP_MENU_TEXT(log_help, "F-Log2 CURVE / F-LOG RANGE");
static const unsigned int log_likes[] = {FLOG_ON};
static const struct xpp_menu_stock_label log_labels[] = {
    {.text = &log_curve, .detail = &log_help},
};
XPP_MENU_STOCK_ROWS(log_rows, movie_log, FLOG2_CURVE, log_likes, log_labels, .hidden = hidden);
static const char *const log_names[] = {"flog2_curve"};
X70_STOCK_CHOICE(hevc_log, FLOG, FLOG2_CURVE, "movie_log", log_names,
                 .current = log_current, .remembered = log_remembered,
                 .apply = select_log, .clear = select_log, .status = log_unavailable);

void FM_MovieEncoder_enrollHevc(void)
{
    hevc_format_register();
    hevc_log_register();
}

void FM_MovieEncoder_offerHevc(bool visible)
{
    offered = visible;
    (void)xpp_menu_stock_filter(FILE_FORMAT, hidden);
    (void)xpp_menu_stock_filter(FLOG, hidden);
}
