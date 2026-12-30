#include "fm_camera_state.h"
#include "fm_event.h"
#include "fm_xpp_still_events.h"
#include "x70_makernote.h"
#include "fm_xpp_context.h"
#include "fm_hook.h"
#include "capture_latch.h"
#include "crop.h"
#include "output.h"
#include "../../still-passes/xpp/include/xpp_still_conversion.h"

#pragma GCC target("general-regs-only")

FM_EVENT_DEFINE(FM_RawConversionRestore);
FM_EVENT_DEFINE(FM_XppFilmTableCaptureFingerprintAsked);

enum {
    PLAY = 4, RAW_FILM_TAG = 0x1f05, RAW_FILM_VERSION = 0x1000, RAW_LUT_TAG = 0x1f07,
    /* playback_parse_raf's workspace: mode-0 exif_parser state at +0x1200 and
     * the parsed IFD0 orientation (tiff_parse_state.value_094_2 from Exif tag
     * 0x0112) at +0x94,
     * measured in the emulator. */
    PARSE_WORKSPACE_STATE = 0x1200,
    PARSE_WORKSPACE_ORIENTATION = PARSE_WORKSPACE_STATE + 0x94,
};
void FM_filmRawRestore(unsigned int id) __attribute__((weak));
int lut_engine_active(void) __attribute__((weak));
int FM_filmCaptureId(unsigned int stored) __attribute__((weak));
extern const volatile unsigned char ui_mode, raw_conversion_keep_settings;
extern const unsigned char playback_selected_image_header[];
extern char raw_conversion_init[];
extern const char playback_parse_selected_raf_call[];
extern const char raw_conversion_submit_call[], raw_conversion_resubmit_call[];
extern int playback_parse_raf(const unsigned char *header, void *destination,
                             unsigned int length, unsigned int capacity, int import);
extern int raw_conversion_submit(const void *command);

static struct FM_xpp_context parser_owner;
static unsigned int parser_active;
static unsigned int parsed_values, parsed_film, source_film;
static unsigned int parsed_lut, source_lut;
static unsigned int source_generation, edit_generation;
static unsigned int as_shot = FM_RAW_DEFAULT, edited = FM_RAW_DEFAULT;
static unsigned int next_job;
static unsigned int conversion_job;

static unsigned int capture_fingerprint(const unsigned char *shot)
{
    unsigned int fingerprint = 0;
    int answered = 0;
    const struct FM_XppFilmTableCaptureFingerprintAsked asked = { shot, &fingerprint, &answered };
    FM_XppFilmTableCaptureFingerprintAsked_emit(&asked);
    return answered ? fingerprint : 0;
}

static void read_effects(unsigned char *directory, unsigned char *maker,
                         struct exif_parser *parser, int span)
{
    struct FM_xpp_context caller;
    (void)maker;
    (void)parser;
    if (ui_mode != PLAY || !__atomic_load_n(&parser_active, __ATOMIC_ACQUIRE) ||
        !FM_xpp_context_current(&caller) || !FM_xpp_context_equal(&parser_owner, &caller))
        return;
    if (FM_filmRawRestore) {
        int film = x70_makernote_short_value(directory, span, RAW_FILM_TAG);
        if ((unsigned int)film >> 8 == RAW_FILM_VERSION >> 8 &&
            x70_makernote_short_value(directory, span, 0x1401) == 0)
            parsed_film = (unsigned int)film & 0xffu;
    }
    if (x70_makernote_short_value(directory, span, 0x1401) == 0)
        (void)x70_makernote_long_value(directory, span, RAW_LUT_TAG, &parsed_lut);
    int clarity = x70_makernote_short_value(directory, span, 0x1f03);
    int chrome = x70_makernote_short_value(directory, span, 0x1048);
    int blue = x70_makernote_short_value(directory, span, 0x104e);
    int tone = x70_makernote_short_value(directory, span, 0x1f04);
    /* Version 1: zero means use the native value; 1..13 encode -2..+4 in half units. */
    if (tone >= 0 && ((unsigned int)tone & 0xff00u) == 0x1000u) {
        unsigned int highlight = (unsigned int)tone & 15u, shadow = ((unsigned int)tone >> 4) & 15u;
        if (highlight <= 13u && shadow <= 13u)
            parsed_values |= (highlight << FM_RAW_HIGHLIGHT) | (shadow << FM_RAW_SHADOW);
    }
    int skin = x70_makernote_short_value(directory, span, FM_RAW_SMOOTH_SKIN_TAG);
    if (skin == (FM_RAW_SMOOTH_SKIN_VERSION | 1) || skin == (FM_RAW_SMOOTH_SKIN_VERSION | 2))
        parsed_values |= ((unsigned int)skin & 3u) << FM_RAW_SMOOTH_SKIN;
    if (clarity >= 0 && clarity <= 10)
        parsed_values = (parsed_values & ~15u) | (unsigned int)clarity;
    if (chrome == 32 || chrome == 64)
        parsed_values |= (unsigned int)(chrome / 32) << FM_RAW_CHROME;
    if (blue == 32 || blue == 64)
        parsed_values |= (unsigned int)(blue / 32) << FM_RAW_BLUE;
}

static int parse_selected(const unsigned char *header, void *destination,
                          unsigned int length, unsigned int capacity, int import)
{
    if (ui_mode != PLAY || header != playback_selected_image_header ||
        !FM_xpp_context_current(&parser_owner))
        return playback_parse_raf(header, destination, length, capacity, import);
    parsed_values = FM_RAW_DEFAULT;
    parsed_film = parsed_lut = 0;
    __atomic_store_n(&parser_active, 1u, __ATOMIC_RELEASE);
    int result = playback_parse_raf(header, destination, length, capacity, import);
    if (result != -1 && header == playback_selected_image_header && destination &&
        capacity >= PARSE_WORKSPACE_ORIENTATION + 2u) {
        const unsigned char *workspace = (const unsigned char *)destination;
        unsigned int orientation = (unsigned int)workspace[PARSE_WORKSPACE_ORIENTATION] |
                                   (unsigned int)workspace[PARSE_WORKSPACE_ORIENTATION + 1] << 8;
        FM_Xt20Raw_setSourceOrientation(orientation);
    }
    __atomic_store_n(&parser_active, 0u, __ATOMIC_RELEASE);
    as_shot = result == -1 ? FM_RAW_DEFAULT : parsed_values;
    source_film = result == -1 ? 0 : parsed_film;
    source_lut = result == -1 ? 0 : parsed_lut;
    __atomic_add_fetch(&source_generation, 1u, __ATOMIC_RELEASE);
    return result;
}
FM_HOOK_BL_SITE_AFTER(playback_parse_selected_raf_load, playback_parse_selected_raf_call, parse_selected);

static struct x70_makernote_reader effects_reader = {0, read_effects};
static void register_reader(void)
{
    (void)x70_makernote_read(&effects_reader);
}
FM_ON(FM_BootSettings, register_reader);

void FM_Xt20Raw_initialize(unsigned int force, unsigned int ignored1,
                              unsigned int ignored2, unsigned int ignored3)
{
    (void)ignored1;
    (void)ignored2;
    (void)ignored3;
    if (ui_mode != PLAY)
        return;
    unsigned int generation = __atomic_load_n(&source_generation, __ATOMIC_ACQUIRE);
    if (force || raw_conversion_keep_settings != 1 || edit_generation != generation) {
        edited = as_shot;
        if (FM_filmRawRestore) FM_filmRawRestore(generation ? source_film : 0);
        const struct FM_RawConversionRestore restore = { generation ? source_lut : 0 };
        FM_RawConversionRestore_emit(&restore);
        edit_generation = generation;
        __atomic_store_n(&conversion_job, 0u, __ATOMIC_RELEASE);
        FM_Xt20Raw_setCrop(0);
        FM_Xt20Raw_setStraighten(0);
        FM_Xt20Raw_setTurn(0, 0);
        FM_Xt20Raw_setOutput(0u, 0u);
        FM_Xt20Raw_setEffects(0);
    }
}
FM_HOOK_ENTRY_ARGS_OBSERVER(raw_conversion_init, FM_Xt20Raw_initialize, FM_STOCK_WORD(raw_conversion_init));

unsigned int FM_Xt20Raw_current(enum FM_RawField field)
{
    unsigned int values = ui_mode == PLAY && edit_generation ? edited : FM_RAW_DEFAULT;
    return FM_Xt20Raw_field(values, field);
}

void FM_Xt20Raw_apply(enum FM_RawField field, unsigned int value)
{
    unsigned int mask = FM_Xt20Raw_mask(field);
    if (ui_mode == PLAY && edit_generation && value <= mask)
        edited = (edited & ~(mask << field)) | (value << field);
}

static int submit_conversion(const void *command)
{
    if (ui_mode != PLAY)
        return raw_conversion_submit(command);
    /* The UI can submit another job only after stock returns it to the list.
     * Publish before calling stock because the developer runs on another task. */
    unsigned int values = edit_generation ? edited : FM_RAW_DEFAULT;
    unsigned int job = 0x80000000u | (++next_job << FM_RAW_VALUES_BITS) | values;
    __atomic_store_n(&conversion_job, job, __ATOMIC_RELEASE);
    int result = raw_conversion_submit(command);
    if (result)
        (void)__sync_bool_compare_and_swap(&conversion_job, job, 0u);
    return result;
}
FM_HOOK_BL_SITE(raw_conversion_submit_call, submit_conversion);
FM_HOOK_BL_SITE(raw_conversion_resubmit_call, submit_conversion);

unsigned int FM_Xt20Raw_pendingTone(enum FM_RawField field)
{
    unsigned int job = __atomic_load_n(&conversion_job, __ATOMIC_ACQUIRE);
    return ui_mode == PLAY ? FM_Xt20Raw_field(job, field) : 0;
}

unsigned int FM_Xt20Raw_takeConversion(void)
{
    if (ui_mode != PLAY)
        return 0;
    return __atomic_exchange_n(&conversion_job, 0u, __ATOMIC_ACQ_REL);
}

static void clear_on_mode_change(void)
{
    if (ui_mode == PLAY)
        return;
    __atomic_store_n(&conversion_job, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&source_generation, 0u, __ATOMIC_RELEASE);
    edit_generation = 0;
    as_shot = FM_RAW_DEFAULT;
    edited = FM_RAW_DEFAULT;
    FM_Xt20Raw_setCrop(0);
    FM_Xt20Raw_setStraighten(0);
    FM_Xt20Raw_setTurn(0, 0);
    FM_Xt20Raw_setSourceOrientation(0);
    FM_Xt20Raw_setOutput(0u, 0u);
    FM_Xt20Raw_setEffects(0);
}
FM_ON(FM_CameraStateChanged, clear_on_mode_change);

enum {
    REC = 3, ENCODER_MAKER = 0xb20, ENCODER_PRIMARY = 0x54,
    SHOT_KIND = XPP_CAPTURE_KIND_OFFSET,
};
extern const unsigned char record_still_metadata[];
extern const char still_write_metadata_call[];
extern unsigned int still_write_metadata(const unsigned char *shot, const unsigned char *operation,
                                         unsigned int a2, unsigned int a3);

/* The same stock capture record supplies the RAF preview and standalone JPEG.
 * The writer builds the header before the main compression task runs. Every still kind of
 * FM_Xt20Raw_stillKind is latched: a DR 200 % / 400 % still (0x24 on the camera) otherwise got no
 * CLARITY / COLOR CHROME / TONE MakerNote tags, and RAW CONVERSION then opened it at the
 * defaults instead of the values it was shot with. */
static const unsigned char *capture_record;
static const unsigned char *capture_maker;
static const unsigned char *capture_request;
static unsigned int capture_frame;
static unsigned int capture_values;
static int capture_film;
static unsigned int capture_lut;
#ifdef XPP_STILL_PROFILE_SHOT_LINK_OFFSET
static struct FM_CaptureMarks capture_marks;

extern const char still_profile_build_call[];
extern void still_profile_build(void *profile, const unsigned char *metadata, const void *config);

static void build_profile(void *profile, const unsigned char *metadata, const void *config)
{
    if (ui_mode == REC) {
        const unsigned char *member =
            *(const unsigned char *const *)(metadata + XPP_STILL_PROFILE_SHOT_LINK_OFFSET);
        if (member)
            FM_CaptureMarks_developed(&capture_marks, member - XPP_STILL_PROFILE_SHOT_MEMBER_OFFSET);
    }
    still_profile_build(profile, metadata, config);
}
FM_HOOK_BL(still_profile_build_call, build_profile);
static int take_developed(const unsigned char *shot) { return FM_CaptureMarks_take(&capture_marks, shot); }
#else
/* The still profile of this body is not located: the record, the frame number
 * and the LUT tell a new photo. */
static int take_developed(const unsigned char *shot) { (void)shot; return 0; }
#endif

extern unsigned int film_bracket_drive_event(void);

static int capture_film_tag(const void *source)
{
    if (ui_mode != REC || !source || source != __atomic_load_n(&capture_maker, __ATOMIC_ACQUIRE))
        return -1;
    return capture_film < 0 ? -1 : RAW_FILM_VERSION | capture_film;
}

static struct x70_makernote_tag film_tag = {
    .tag = RAW_FILM_TAG, .type = X70_MAKERNOTE_SHORT, .capture_value = capture_film_tag
};

static int capture_lut_tag(const void *source)
{
    if (ui_mode != REC || !source || source != __atomic_load_n(&capture_maker, __ATOMIC_ACQUIRE))
        return -1;
    return capture_lut ? (int)capture_lut : -1;
}

static struct x70_makernote_tag lut_tag = {
    .tag = RAW_LUT_TAG, .type = X70_MAKERNOTE_LONG, .capture_value = capture_lut_tag
};

static void register_film_tag(void)
{
    if (FM_filmCaptureId) (void)x70_makernote_add(&film_tag);
    if (lut_engine_active) (void)x70_makernote_add(&lut_tag);
}
FM_ON(FM_BootSettings, register_film_tag);
extern unsigned int FM_Xt20Clarity_capture(void) __attribute__((weak));
extern unsigned int FM_Xt20Chrome_capture(void) __attribute__((weak));
extern unsigned int FM_Xt20Tone_capture(void) __attribute__((weak));
extern unsigned int FM_Xt20SmoothSkin_capture(void) __attribute__((weak));

int FM_Xt20Raw_hasToneHalf(void)
{
    return FM_Xt20Tone_capture != 0;
}

int FM_Xt20Raw_captureMaker(const void *source, unsigned int *values)
{
    if (ui_mode != REC || !source || source != __atomic_load_n(&capture_maker, __ATOMIC_ACQUIRE))
        return 0;
    *values = capture_values;
    return 1;
}

const unsigned char *FM_Xt20Raw_captureRecord(const void *request)
{
    if (ui_mode != REC || !request || request != __atomic_load_n(&capture_request, __ATOMIC_ACQUIRE))
        return 0;
    return capture_record;
}

extern const volatile unsigned char playback_raw_record[];

int FM_Xt20Raw_conversionColor(void)
{
    return ui_mode == PLAY ? playback_raw_record[XPP_STILL_CAPTURE_COLOR_OFFSET] : -1;
}

int FM_Xt20Raw_captureRequest(const void *request, unsigned int *values)
{
    if (ui_mode != REC || !request || request != __atomic_load_n(&capture_request, __ATOMIC_ACQUIRE))
        return 0;
    *values = capture_values;
    return 1;
}

__attribute__((optimize("Os")))
static unsigned int write_metadata(const unsigned char *shot, const unsigned char *operation,
                                   unsigned int a2, unsigned int a3)
{
    if (ui_mode != REC || !FM_Xt20Raw_stillKind(shot[SHOT_KIND]))
        return still_write_metadata(shot, operation, a2, a3);
    unsigned int frame = *(const unsigned short *)(shot + XPP_STILL_CAPTURE_FRAME_OFFSET);
    /* Stock reuses the record and frame number for a later exposure: only the
     * still profile, built once per photo before either metadata writer runs,
     * tells that the look must be latched again. */
    int developed = take_developed(shot);
    int ordinary = film_bracket_drive_event() - XPP_STILL_FILM_BRACKET_DRIVE_FIRST >= 2u;
    unsigned int lut = ordinary ? capture_fingerprint(shot) : 0;
    if (developed || capture_record != shot || capture_frame != frame || capture_lut != lut) {
        unsigned int film = shot[XPP_STILL_CAPTURE_FILM_OFFSET];
        capture_lut = lut;
        capture_film = ordinary && !capture_lut && FM_filmCaptureId ? FM_filmCaptureId(film) : -1;
        capture_values = FM_Xt20Clarity_capture ? FM_Xt20Clarity_capture() : 5u;
        if (!capture_lut && FM_Xt20Chrome_capture)
            capture_values |= FM_Xt20Chrome_capture();
        if (!capture_lut && FM_Xt20Tone_capture)
            capture_values |= FM_Xt20Tone_capture();
        if (FM_Xt20SmoothSkin_capture)
            capture_values |= FM_Xt20SmoothSkin_capture() << FM_RAW_SMOOTH_SKIN;
        capture_record = shot;
        capture_frame = frame;
    }
    const unsigned char *encoder = *(const unsigned char *const *)(operation + 4);
    if (!encoder)
        encoder = record_still_metadata;
    __atomic_store_n(&capture_request, encoder + ENCODER_PRIMARY, __ATOMIC_RELEASE);
    __atomic_store_n(&capture_maker, encoder + ENCODER_MAKER, __ATOMIC_RELEASE);
    unsigned int result = still_write_metadata(shot, operation, a2, a3);
    __atomic_store_n(&capture_maker, 0, __ATOMIC_RELEASE);
    return result;
}
FM_HOOK_BL_SITE_AFTER(still_write_metadata_load, still_write_metadata_call, write_metadata);
