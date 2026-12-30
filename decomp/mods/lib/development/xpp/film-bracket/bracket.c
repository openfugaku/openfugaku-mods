/* FM_Development_setBracketSettings on the X-Processor Pro
 * (../../include/fm_development.h).
 *
 * Stock's FILM SIMULATION BKT develops three frames from one capture. For each
 * frame the record pipeline copies the per-shot developer object into the
 * metadata scratch block (0x1a6fdb8) and calls the still profile builder
 * (still_profile_build), which reads that block. The block already carries the
 * frame's film (stock copied request+0x47a+ordinal into it). This hook replaces
 * the profile inputs immediately before stock consumes the scratch block.
 *
 * Measured field map (probe_fields.py/02 results, custom-settings-bkt/NOTES.md): color metadata[3],
 * sharpness [4], film [9], NR [11], highlight [12], shadow [13]. Stock also
 * copies grain to metadata[0x558] at 0x160d678/88/94. */
#include "x70mod.h"
#include "fm_hook.h"
#include "bracket.h"

enum {
    META_DRIVE = 2,
    META_COLOR = 3,
    META_SHARPNESS = 4,
    META_FILM = 9,
    META_NOISE_REDUCTION = 11,
    META_HIGHLIGHT = 12,
    META_SHADOW = 13,
    META_DYNAMIC_RANGE = 0xa5,
    META_GRAIN = 0x558,
    SAVED_BANK = 0,
    CURRENT = 7,
    DR100 = 1,
    DR400 = 3,
    CONVERSION_ROWS = 32,
    STORED_CODE = 0,
    DEVELOPER_CODE = 2,
};

extern int backup_get(unsigned int property, unsigned int bank, unsigned int kind,
                      unsigned int context);
extern const unsigned int *const setp_conv_tables[];
/* Indirect calls: the mod region's BL reach depends on the card's layout, and
 * the linker refuses the veneers it would insert for a direct call. */
static int (*volatile read_setting)(unsigned int, unsigned int, unsigned int, unsigned int) = backup_get;

/* Diagnostics: calls seen, drive-gated calls, the last frame ordinal and the
 * frames whose values were replaced. */
X70_SHARED volatile unsigned int FM_Development_bracketProbe[8];

FM_EVENT_DEFINE(FM_BracketSettingsAsked)

static X70_SHARED struct FM_BracketSettings planned;

void FM_Development_setBracketSettings(struct FM_BracketSettings settings) { planned = settings; }

struct FM_BracketSettings bracket_settings(void)
{
    struct FM_BracketSettings settings = planned;
    FM_BracketSettingsAsked_emit(&(struct FM_BracketSettingsAsked){&settings});
    return settings;
}

unsigned int FM_Development_bracketShotInfo(uint32_t rnum, uint32_t *shot_id)
{
    (void)rnum;
    if (shot_id) *shot_id = 0u;
    return 0u;
}

static void put(unsigned char *meta, unsigned int index, int value)
{
    if (value >= 0 && value <= 0xff) meta[index] = (unsigned char)value;
}

unsigned int bracket_read(unsigned int property, unsigned int context)
{
    return (unsigned int)read_setting(property, 0, SAVED_BANK, context);
}

int bracket_developer_code(unsigned int property, unsigned int context)
{
    unsigned int stored = bracket_read(property, context);
    const unsigned int *row = setp_conv_tables[property];
    /* EDIT/SAVE stores column c0 in the live C1-C7 bank. The developer uses
     * column c2 for these fields, which can differ even for a neutral value. */
    for (unsigned int i = 0; i < CONVERSION_ROWS && row[STORED_CODE] != 0xffffu; ++i, row += 4)
        if (row[STORED_CODE] == stored)
            return (int)row[DEVELOPER_CODE];
    return -1;
}

int bracket_profile(unsigned int *args)
{
    unsigned char *meta = (unsigned char *)args[1];
    unsigned int request, frame;
    int context;
    ++FM_Development_bracketProbe[0];
    if (!meta || meta[META_DRIVE] != XPP_BKT_FILM_DRIVE) return 0;
    ++FM_Development_bracketProbe[1];
    const struct FM_BracketSettings settings = bracket_settings();
    if (!settings.on) return 0;
    ++FM_Development_bracketProbe[2];
    request = *(unsigned int *)(meta + XPP_BKT_METADATA_REQUEST_LINK_OFFSET);
    if (!request) return 0;
    request -= XPP_BKT_REQUEST_MEMBER_OFFSET;
    frame = *(unsigned short *)(request + XPP_BKT_REQUEST_FRAME_OFFSET);
    FM_Development_bracketProbe[3] = frame;
    if (frame < 1 || frame > 3) return 0;
    if (frame == 1) {
        /* Stock FILM SIMULATION BKT develops frame 1 with its first bracket
         * film, not the live film. CUSTOM 1 is the current settings. */
        put(meta, META_FILM, read_setting(XPP_SETP_FILM_SIM, 0, 0, CURRENT));
        return 0;
    }
    ++FM_Development_bracketProbe[4];
    /* CUSTOM SET SAVE table 0xe69fc4 maps rows C1-C7 to contexts 0-6. */
    context = frame - 2 < settings.count ? settings.later[frame - 2] : FM_BRACKET_SHOT_SETTINGS;
    if (context >= CURRENT) context = FM_BRACKET_SHOT_SETTINGS;
    bracket_prepare_white_balance(meta, (const unsigned char *)request, frame, context);
    if (context < 0) {
        /* ---: no clean way to drop one frame of the stock three-frame plan,
         * so this frame develops with the current settings. */
        put(meta, META_FILM, read_setting(XPP_SETP_FILM_SIM, 0, SAVED_BANK, CURRENT));
        return 0;
    }
    ++FM_Development_bracketProbe[5];
    put(meta, META_COLOR, bracket_developer_code(XPP_SETP_COLOR, context));
    put(meta, META_SHARPNESS, bracket_developer_code(XPP_SETP_SHARPNESS, context));
    put(meta, META_FILM, read_setting(XPP_SETP_FILM_SIM, 0, SAVED_BANK, context));
    put(meta, META_NOISE_REDUCTION, bracket_developer_code(XPP_SETP_NR, context));
    put(meta, META_HIGHLIGHT, bracket_developer_code(XPP_SETP_HIGHLIGHT, context));
    put(meta, META_SHADOW, bracket_developer_code(XPP_SETP_SHADOW, context));
    /* RAW CONVERSION sends the resolved DR code to this profile input via
     * request +0x27d5. AUTO keeps the shot's resolved value. */
    int dr = bracket_developer_code(XPP_SETP_DRANGE, context);
    if (dr >= DR100 && dr <= DR400)
        put(meta, META_DYNAMIC_RANGE, dr);
    put(meta, META_GRAIN, bracket_developer_code(XPP_SETP_GRAIN, context));
    return 0;
}
FM_HOOK_ENTRY_ARGS(still_profile_build, bracket_profile);
