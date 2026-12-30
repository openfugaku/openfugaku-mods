/* AE BKT SETTING for the stock three-frame drive. The bracket plan
 * uses the chosen frame order and step to compute offsets in 1/100 EV. */
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_exposure_bracket.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "x70_settings.h"
#include "fm_json.h"
#include "x70_json.h"
#include "choices.h"

FM_FEATURE("AE BKT SETTING");

/* ---- Settings ---------------------------------------------------------- */

/* X100VI MSG_OTHER_AEBKTSETTING_P3 / PM3 / M3: each frame's multiple of the
 * step, in shooting order before SEQUENCE SETTING orders a ± set. */
enum { FRAMES_PLUS_3, FRAMES_PM_3, FRAMES_MINUS_3, FRAMES };
/* X100VI BKUP_BRACKET_1_3 .. BKUP_BRACKET_3. */
enum { STEPS = 9 };
/* SEQUENCE SETTING: 0 > - > +, - > 0 > +, + > 0 > -. */
enum { SEQUENCES = 3 };

#define SAVED_NAME(label, value, name) [value] = name,
static const char *const frame_names[FRAMES] = { FM_AE_BKT_FRAMES(SAVED_NAME) };
static const char *const step_names[STEPS] = { FM_AE_BKT_STEPS(SAVED_NAME) };
static const char *const sequence_names[SEQUENCES] = { FM_AE_BKT_SEQUENCES(SAVED_NAME) };
#undef SAVED_NAME

volatile int FM_aeBktSetting_frames = FRAMES_PM_3;
volatile int FM_aeBktSetting_step;
volatile int FM_aeBktSetting_sequence;
static char settings_buffer[80];

static int ae_bkt_decode(const char *text, int length)
{
    jsmntok_t tokens[7];
    struct x70_json json;
    int frames = FRAMES_PM_3, step = 0, sequence = 0, a, b, c;
    if (x70_json_parse(&json, text, length, tokens, 7) || tokens[0].type != JSMN_OBJECT)
        return -22;
    a = x70_json_enum(&json, "frames", frame_names, FRAMES, &frames);
    b = x70_json_enum(&json, "step", step_names, STEPS, &step);
    c = x70_json_enum(&json, "sequence", sequence_names, SEQUENCES, &sequence);
    if (a < 0 || b < 0 || c < 0 || a + b + c != tokens[0].size)
        return -22;
    FM_aeBktSetting_frames = frames;
    FM_aeBktSetting_step = step;
    FM_aeBktSetting_sequence = sequence;
    return 1;
}

static void put(struct x70_json_writer *w, const char *key, const char *value, int *first)
{
    x70_json_text(w, *first ? "{\"" : ",\"");
    x70_json_text(w, key);
    x70_json_text(w, "\":\"");
    x70_json_text(w, value);
    x70_json_text(w, "\"");
    *first = 0;
}

/* Defaults (±3 frames, 1/3 EV, 0 > - > +) are omitted. */
static int ae_bkt_encode(struct x70_json_writer *w)
{
    int frames = FM_aeBktSetting_frames, step = FM_aeBktSetting_step,
        sequence = FM_aeBktSetting_sequence, first = 1;
    if (frames < 0 || frames >= FRAMES || step < 0 || step >= STEPS ||
        sequence < 0 || sequence >= SEQUENCES)
        return -1;
    if (frames != FRAMES_PM_3) put(w, "frames", frame_names[frames], &first);
    if (step) put(w, "step", step_names[step], &first);
    if (sequence) put(w, "sequence", sequence_names[sequence], &first);
    x70_json_text(w, first ? "{}" : "}");
    return w->error ? -28 : 0;
}
FM_NATIVE_SETTINGS_SECTION(ae_bkt_settings, WHEN_READY, "ae_bkt",
                           ae_bkt_decode, ae_bkt_encode, settings_buffer, sizeof settings_buffer, 0);

/* ---- Exposure plan ----------------------------------------------------- */

/* Multiples of the step per frame, in shooting order. */
static const signed char frame_multiples[FRAMES][SEQUENCES][3] = {
    [FRAMES_PLUS_3] = {{0, 1, 2}, {0, 1, 2}, {0, 1, 2}},
    [FRAMES_PM_3] = {{0, -1, 1}, {-1, 0, 1}, {1, 0, -1}},
    [FRAMES_MINUS_3] = {{0, -1, -2}, {0, -1, -2}, {0, -1, -2}},
};

/* 1/3 EV in the plan's 1/100 EV; stock rounds 2/3 to 67 and 1 to 100. */
static short step_offset(int step)
{
    return (short)((100 * (step + 1) + 1) / 3);
}

static bool plan(int16_t offsets[3])
{
    const signed char *multiples =
        frame_multiples[FM_aeBktSetting_frames][FM_aeBktSetting_sequence];
    const short step = step_offset(FM_aeBktSetting_step);
    unsigned int frame;
    if (FM_FEATURE_HIDDEN()) return false;
    for (frame = 0; frame < 3; ++frame)
        offsets[frame] = (short)(multiples[frame] * step);
    return true;
}
static void start(void) { FM_CaptureSequence_exposureBracket(plan); }
FM_ON(FM_BootScreenOn, start);

/* ---- Menu -------------------------------------------------------------- */

#define CHOICE(label, value, name) {label, value, 0, name},
static const struct FM_ActionChoiceDeclaration frame_choices[] = { FM_AE_BKT_FRAMES(CHOICE) };
static const struct FM_ActionChoiceDeclaration step_choices[] = { FM_AE_BKT_STEPS(CHOICE) };
static const struct FM_ActionChoiceDeclaration sequence_choices[] = { FM_AE_BKT_SEQUENCES(CHOICE) };
#undef CHOICE

static int sequence_enabled(uint32_t item)
{
    (void)item;
    return FM_aeBktSetting_frames == FRAMES_PM_3;
}

enum FM_MenuStatus AeBkt_pageStatus(void)
{
    return !FM_FEATURE_HIDDEN() && FM_CaptureSequence_exposureBracketDrive() ?
        FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}

FM_ACTION(ae_bkt_frames, .label = "FRAMES", .value = &FM_aeBktSetting_frames,
          FM_CHOICES(frame_choices), .settings = &ae_bkt_settings);
FM_ACTION(ae_bkt_step, .label = "STEP", .value = &FM_aeBktSetting_step,
          FM_CHOICES(step_choices), .settings = &ae_bkt_settings);
FM_ACTION(ae_bkt_sequence, .label = "SEQUENCE SETTING", .value = &FM_aeBktSetting_sequence,
          .enabled = sequence_enabled, FM_CHOICES(sequence_choices), .settings = &ae_bkt_settings);

FM_MENU(ae_bkt_setting, PAGE("AE BKT SETTING", STATUS(AeBkt_pageStatus)));
#if defined(A7_CARD_TARGET)
FM_MENU_ATTACH(ae_bkt_setting, AFTER(shooting.drive_setting));
#else
FM_MENU_ATTACH(ae_bkt_setting, AFTER(shooting.film_simulation_bkt));
#endif
FM_MENU(ae_bkt_frames_step, PAGE("FRAMES/STEP SETTING"));
FM_MENU_ATTACH(ae_bkt_frames_step, IN(ae_bkt_setting), ORDER(0));
FM_MENU(ae_bkt_frames, VALUE(ae_bkt_frames));
FM_MENU_ATTACH(ae_bkt_frames, IN(ae_bkt_frames_step), ORDER(0));
FM_MENU(ae_bkt_step, VALUE(ae_bkt_step));
FM_MENU_ATTACH(ae_bkt_step, IN(ae_bkt_frames_step), ORDER(1));
FM_MENU(ae_bkt_sequence, VALUE(ae_bkt_sequence));
FM_MENU_ATTACH(ae_bkt_sequence, IN(ae_bkt_setting), ORDER(2));
