/* The background of a flash still on X-Processor 4.
 *
 * The shooting side keeps its own copy of the camera's settings and converts it
 * to the profile that metering, live view and the still use. The hook replaces
 * that one conversion call: it changes the exposure, flash and focus bytes of the copy,
 * lets stock convert them and puts the bytes back. Stock converts the same copy
 * again without filling it anew, so a change left there would add up. The menu's
 * settings are another block, which stock saves and the dials count from; this
 * file never touches it. */
#include "x70mod.h"
#include "fm_bright_areas.h"
#include "fm_flash_balance.h"
#include "x70_metering.h"
#include "../../include/fm_exposure_flash_background.h"

#if !defined(FM_EXPOSURE_XP4_FLASH_KIND) || !defined(FM_EXPOSURE_XP4_FLASH_WIRELESS) || \
    !defined(FM_EXPOSURE_XP4_FLASH_PATTERN) || !defined(FM_EXPOSURE_XP4_FLASH_COMPENSATION) || \
    !defined(FM_EXPOSURE_XP4_FLASH_TTL_MODE) || !defined(FM_EXPOSURE_XP4_COMPENSATION) || \
    !defined(FM_EXPOSURE_XP4_SHUTTER_TYPE) || !defined(FM_EXPOSURE_XP4_ISO) || \
    !defined(FM_EXPOSURE_XP4_SLOWEST_SHUTTER) || !defined(FM_EXPOSURE_XP4_FOCUS_MODE) || \
    !defined(FM_EXPOSURE_XP4_FACES) || !defined(FM_EXPOSURE_XP4_EYES) || \
    !defined(FM_EXPOSURE_XP4_SINGLE_AF_PRIORITY) || !defined(FM_EXPOSURE_XP4_CONTINUOUS_AF_PRIORITY)
#error "lib/exposure/xp4/flash-background needs the target's FM_EXPOSURE_XP4_* offsets"
#endif

/* Stock's values, from its own names for them. */
enum { RECORD_PROGRAM = 0x21, RECORD_SHUTTER, RECORD_APERTURE, RECORD_MANUAL };
enum { KIND_BUILT_IN = 1, KIND_SET_ON_FLASH, KIND_CAMERA_SET };
enum { PATTERN_TTL = 0, PATTERN_MANUAL = 2 };
enum { TTL_MODE_SLOW = 2 };
enum { SHUTTER_ELECTRONIC = 1 };
enum { ISO_AUTO_LAST = 7 };         /* 0 to 7 are ISO AUTO and its limits */
enum { FOCUS_MANUAL = 0 };
enum { FACES_ON = 1 };
enum { EYES_OFF = 0, EYES_AUTO = 3 };
enum { PRIORITY_FOCUS = 1 };
/* Stock's slowest shutter speeds for Auto ISO, 1/n s; the value after them follows the lens. */
static const short slowest_shutters[] = {4, 8, 15, 30, 40, 60, 80, 100, 125, 160, 200, 250, 320, 400, 500};
enum { SLOWEST_SHUTTERS = sizeof slowest_shutters / sizeof slowest_shutters[0] };

/* The bytes of the copy this file changes. */
static const unsigned short changed_bytes[] = {
    FM_EXPOSURE_XP4_COMPENSATION, FM_EXPOSURE_XP4_FLASH_COMPENSATION, FM_EXPOSURE_XP4_FLASH_PATTERN,
    FM_EXPOSURE_XP4_FLASH_TTL_MODE, FM_EXPOSURE_XP4_SLOWEST_SHUTTER, FM_EXPOSURE_XP4_FACES, FM_EXPOSURE_XP4_EYES,
    FM_EXPOSURE_XP4_SINGLE_AF_PRIORITY, FM_EXPOSURE_XP4_CONTINUOUS_AF_PRIORITY,
};
enum { CHANGED_BYTES = sizeof changed_bytes / sizeof changed_bytes[0] };

extern char shooting_settings_convert_call[];
unsigned int shooting_settings_convert(void *profile, unsigned char *settings, unsigned int a2, unsigned int a3,
                                       unsigned int s0, unsigned int s1, unsigned int s2, unsigned int s3,
                                       unsigned int s4, unsigned int s5, unsigned int s6, unsigned int s7,
                                       unsigned int s8);

/* Stock's hand-over of the settings to the shooting side, and its refusal test. */
int rec_setparam(void);
int rec_setparam_blocked(void);

static FM_Exposure_FlashBackgroundQuery background_query;
static X70_SHARED volatile int holding_highlights;
/* Walkthrough evidence: conversions seen and changed, the flash kind, then what stock
 * converted last at each of `changed_bytes`, and the profile it filled. */
X70_SHARED volatile int FM_ExposureXp4_flashBackground[4 + CHANGED_BYTES];

/* The background and its highlights, through the metering policy. Stock's own value is
 * not used: it counts the people too, and the face alone with face detection. It is in force while the settings
 * converted last ask for it, over the owner's photometry and stock's face metering. */
static int active(unsigned int mode) { return (mode & METERING_HIGHLIGHT_JOB_FLAG) && holding_highlights; }
static unsigned int selection(void) { return holding_highlights ? METERING_HIGHLIGHT_JOB_FLAG : 0; }
static int over_faces(void) { return holding_highlights; }
static int replace(const struct metering_sample *sample, struct metering_result *result)
{
    result->value = FM_BrightAreas_expose(sample->luma);
    return 1;
}
/* Before HIGHLIGHT photometry (0) and RAW HIGHLIGHT (100). */
static const struct metering_policy bright_areas = {
    .priority = 200, .active = active, .replace = replace, .selection_flags = selection, .over_faces = over_faces,
};

void FM_Exposure_setFlashBackgroundQuery(FM_Exposure_FlashBackgroundQuery query)
{
    (void)metering_register_policy(&bright_areas);
    background_query = query;
}

/* Stock hands the settings over after its own rows, not after a mod's: without this a
 * choice waits for the next stock setting or mode change. */
void FM_Exposure_flashBackgroundChanged(void)
{
    if (!rec_setparam_blocked()) (void)rec_setparam();
}

static void read_shot(const unsigned char *settings, struct FM_FlashShot *shot)
{
    const unsigned int mode = settings[0], kind = settings[FM_EXPOSURE_XP4_FLASH_KIND];
    const unsigned int pattern = settings[FM_EXPOSURE_XP4_FLASH_PATTERN];
    const unsigned int slowest = settings[FM_EXPOSURE_XP4_SLOWEST_SHUTTER];
    shot->unit = FM_FlashUnit_NONE;
    if (mode >= RECORD_PROGRAM && mode <= RECORD_MANUAL && !settings[FM_EXPOSURE_XP4_FLASH_WIRELESS] &&
        settings[FM_EXPOSURE_XP4_SHUTTER_TYPE] != SHUTTER_ELECTRONIC) {
        if (kind == KIND_BUILT_IN || kind == KIND_CAMERA_SET) shot->unit = FM_FlashUnit_CAMERA_SET;
        else if (kind == KIND_SET_ON_FLASH) shot->unit = FM_FlashUnit_SET_ON_FLASH;
    }
    shot->power = pattern == PATTERN_TTL ? FM_FlashPower_METERED :
                  pattern == PATTERN_MANUAL ? FM_FlashPower_MANUAL : FM_FlashPower_OTHER;
    shot->automatic_shutter = mode == RECORD_PROGRAM || mode == RECORD_APERTURE;
    shot->slow_sync = false;
    shot->exposure = (signed char)settings[FM_EXPOSURE_XP4_COMPENSATION];
    shot->flash_exposure = (signed char)settings[FM_EXPOSURE_XP4_FLASH_COMPENSATION];
    shot->automatic_sensitivity = settings[FM_EXPOSURE_XP4_ISO] <= ISO_AUTO_LAST;
    shot->slowest_shutter = slowest < SLOWEST_SHUTTERS ? slowest_shutters[slowest] : 0;
    shot->autofocus = settings[FM_EXPOSURE_XP4_FOCUS_MODE] != FOCUS_MANUAL;
    shot->faces = settings[FM_EXPOSURE_XP4_FACES] == FACES_ON;
    shot->eyes = settings[FM_EXPOSURE_XP4_EYES] != EYES_OFF;
    shot->focus_first = false;
}

static void write_shot(unsigned char *settings, const struct FM_FlashShot *shot)
{
    settings[FM_EXPOSURE_XP4_COMPENSATION] = (unsigned char)shot->exposure;
    settings[FM_EXPOSURE_XP4_FLASH_COMPENSATION] = (unsigned char)shot->flash_exposure;
    settings[FM_EXPOSURE_XP4_FLASH_PATTERN] = PATTERN_TTL;
    if (shot->slow_sync) settings[FM_EXPOSURE_XP4_FLASH_TTL_MODE] = TTL_MODE_SLOW;
    for (int i = 0; i < SLOWEST_SHUTTERS; ++i)
        if (slowest_shutters[i] == shot->slowest_shutter) settings[FM_EXPOSURE_XP4_SLOWEST_SHUTTER] = (unsigned char)i;
    if (shot->faces) settings[FM_EXPOSURE_XP4_FACES] = FACES_ON;
    if (shot->eyes && settings[FM_EXPOSURE_XP4_EYES] == EYES_OFF) settings[FM_EXPOSURE_XP4_EYES] = EYES_AUTO;
    if (shot->focus_first)
        settings[FM_EXPOSURE_XP4_SINGLE_AF_PRIORITY] = settings[FM_EXPOSURE_XP4_CONTINUOUS_AF_PRIORITY] = PRIORITY_FOCUS;
}

unsigned int FM_ExposureXp4_convert(void *profile, unsigned char *settings, unsigned int a2, unsigned int a3,
                                    unsigned int s0, unsigned int s1, unsigned int s2, unsigned int s3,
                                    unsigned int s4, unsigned int s5, unsigned int s6, unsigned int s7,
                                    unsigned int s8)
{
    struct FM_FlashShot shot;
    struct FM_FlashStill still;
    unsigned char owners[CHANGED_BYTES];
    bool changed = false;
    unsigned int result;
    if (background_query) {
        read_shot(settings, &shot);
        still = background_query();
        changed = FM_FlashBalance_apply(&shot, &still);
    }
    for (int i = 0; i < CHANGED_BYTES; ++i) owners[i] = settings[changed_bytes[i]];
    if (changed) {
        write_shot(settings, &shot);
        ++FM_ExposureXp4_flashBackground[1];
    }
    holding_highlights = changed && still.hold_highlights;
    ++FM_ExposureXp4_flashBackground[0];
    FM_ExposureXp4_flashBackground[2] = settings[FM_EXPOSURE_XP4_FLASH_KIND];
    for (int i = 0; i < CHANGED_BYTES; ++i) FM_ExposureXp4_flashBackground[3 + i] = (signed char)settings[changed_bytes[i]];
    FM_ExposureXp4_flashBackground[3 + CHANGED_BYTES] = (int)profile;
    result = shooting_settings_convert(profile, settings, a2, a3, s0, s1, s2, s3, s4, s5, s6, s7, s8);
    if (changed)
        for (int i = 0; i < CHANGED_BYTES; ++i) settings[changed_bytes[i]] = owners[i];
    return result;
}
FM_HOOK_BL(shooting_settings_convert_call, FM_ExposureXp4_convert);
