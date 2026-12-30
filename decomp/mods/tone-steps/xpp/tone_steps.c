/* Software-timer paths use general registers on Cortex-A7. */
#if defined(XPP_TARGET) && defined(__arm__)
#pragma GCC target("general-regs-only")
#endif

/* TONE STEPS on the X-Processor Pro (x100f-212): HIGHLIGHT TONE and SHADOW TONE in half steps
 * (-1.5 .. +3.5 between the stock whole steps -2..+4). the X100F port notes has the evidence and the camera check.
 *
 * Imaging path (x100f-212, static, VM corpus; emulator: the X100F port notes):
 *   settings 0x1ef / 0x1f0 (row key 0..6 = +4..-2) -> profile sliders +0x4f / +0x50 (0..8, the key itself:
 *   0x14eaa80 / 0x14eab38, live through 0x166cc60 / 0x166cd3c, still from still_profile_apply_settings 0x14ebdcc)
 *   -> tone_shape_block_build 0x14dbbb4 -> highlight_shadow_curve_build 0x14db914 -> on its normal path
 *   (film active, no scene/filter variant) highlight_shadow_curve_merge 0x14db454(family, shadow slider,
 *   highlight slider, class, out[22]): each slider's 22-point Q9 shape curve (cfgdata class -> ROM curve
 *   0xf53bd8), the shadow curve below the family's split index, the highlight curve from it up. That block
 *   (+0x8a) is the hardware Highlight/Shadow stage for the still (pass 1 and 2) and live view alike.
 * A half step: stock keeps the whole value next to it toward zero (that is all the bank, the NAND journal
 * and C1-C7 ever hold), and the merge of build's two normal-path calls is replaced by the average of
 * stock's merge at that value and at the other neighbor (as the X70 tone-steps engine averages the
 * neighboring cells' 22 controls). Scene/filter variants (0x14db73c) and every other merge caller run
 * stock. Nothing new reaches stock storage: the half step lives in FUJIMOD/SETTINGS.JSN.
 *
 * Off (no half step chosen): the merge hook returns at its first test, no timer runs.
 */
#include "x70mod.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "tone_steps_xpp.h"
#ifdef XPP_STILL_RAW_CONVERSION
#include "x70_makernote.h"
#include "xpp_still_conversion.h"
#endif
#ifdef XPP_PREPARED_LUT
#include "fm_film_xpp.h"
#endif

#if !defined(XPP_SETP_HIGHLIGHT) || !defined(XPP_SETP_SHADOW)
#error "tone-steps/xpp needs the target's XPP_SETP_HIGHLIGHT and XPP_SETP_SHADOW"
#endif

X70_SHARED struct tone_steps_xpp tone_steps;
static const unsigned int setting[TONE_STEPS_AXES] = {XPP_SETP_HIGHLIGHT, XPP_SETP_SHADOW};

extern const unsigned int *const setp_conv_tables[];
extern volatile unsigned char ui_mode;
extern int FM_DRangePriority_recipeHeldKey(unsigned int setting) __attribute__((weak));
extern int FM_DRangePriority_toneRestoreReady(void) __attribute__((weak));
void setp_apply_row_hook_stock(void);       /* lib/menu's hooks: stock code past each hook */
void setp_effective_get_hook_stock(void);
typedef unsigned int apply_fn(unsigned int, unsigned int);
typedef unsigned int get_fn(unsigned int);

static int priority_baseline(unsigned int axis)
{
    return FM_DRangePriority_recipeHeldKey ? FM_DRangePriority_recipeHeldKey(setting[axis]) : -1;
}

/* ---- the imaging hook ---- */
extern char highlight_shadow_curve_build[];
/* Return addresses of highlight_shadow_curve_build's two normal-path merge calls (0x14dba80, 0x14dbae4,
 * each `bl highlight_shadow_curve_merge` with the profile's +0x50 and +0x4f): the only callers whose
 * sliders are the user's setting (the build reaches them only with +0x51 set, so the setter kept it). */
#define MERGE_RETURN_A ((unsigned int)highlight_shadow_curve_build + 0x170u)
#define MERGE_RETURN_B ((unsigned int)highlight_shadow_curve_build + 0x1d4u)
#define CURVE_POINTS 22
void tone_steps_merge_hook_stock(void);
typedef void merge_fn(unsigned int, unsigned int, unsigned int, unsigned int, unsigned short *);

/* highlight_shadow_curve_merge(family, shadow, highlight, cls, out[22]): any task (the still workers, the
 * live engine path); pure apart from out. */
int tone_steps_merge_hook(unsigned int *args)
{
    int h, s;
#ifdef XPP_STILL_RAW_CONVERSION
    if (ui_mode == 4) {
        unsigned int highlight = FM_Xt20Raw_pendingTone(FM_RAW_HIGHLIGHT);
        unsigned int shadow = FM_Xt20Raw_pendingTone(FM_RAW_SHADOW);
        h = highlight ? tone_steps_word((int)highlight - 5) : 0;
        s = shadow ? tone_steps_word((int)shadow - 5) : 0;
    } else
#endif
    {
        h = tone_steps.word[0];
        s = tone_steps.word[1];
    }
    unsigned int family, shadow, highlight, cls, other_s, other_h;
    unsigned short *out, other[CURVE_POINTS];
    ++tone_steps.calls;
    if (!h && !s) return 0;                                 /* off: stock */
    if (args[-1] != MERGE_RETURN_A && args[-1] != MERGE_RETURN_B) return 0;
    /* Priority owns both axes. A half step can share its neutral stock key. */
    if (priority_baseline(0) >= 0) return 0;
#ifdef XPP_PREPARED_LUT
    /* A prepared LUT profile carries its own tone curve. */
    if (FM_FilmXpp_isPrepared()) return 0;
#endif
    family = args[0], shadow = args[1], highlight = args[2], cls = args[3];
    out = (unsigned short *)args[4];
    other_h = highlight, other_s = shadow;
    if (h && (unsigned int)tone_steps_word_under(h) == highlight) other_h = (unsigned int)tone_steps_word_other(h);
    if (s && (unsigned int)tone_steps_word_under(s) == shadow) other_s = (unsigned int)tone_steps_word_other(s);
    if (other_h == highlight && other_s == shadow) { ++tone_steps.stale; return 0; }   /* not this setting: stock */
    FM_ENTRY_ARGS_STOCK(tone_steps_merge_hook, merge_fn)(family, shadow, highlight, cls, out);
    FM_ENTRY_ARGS_STOCK(tone_steps_merge_hook, merge_fn)(family, other_s, other_h, cls, other);
    tone_steps_blend(out, other, CURVE_POINTS);
    tone_steps.last_family = (int)family, tone_steps.last_shadow = (int)shadow;
    tone_steps.last_highlight = (int)highlight, tone_steps.last_cls = (int)cls;
    for (cls = 0; cls < CURVE_POINTS; ++cls) tone_steps.last_out[cls] = out[cls];
    ++tone_steps.blends;
    return 1;
}
FM_HOOK_ENTRY_ARGS(highlight_shadow_curve_merge, tone_steps_merge_hook);

/* ---- stock values ---- */
static int stock_key(unsigned int axis)
{
    unsigned int key = FM_ENTRY_ARGS_STOCK(setp_effective_get_hook, get_fn)(setting[axis]);
    return key <= (unsigned int)tone_steps_key_of_value(TONE_STEPS_MIN / 2) ? (int)key : -1;
}
/* Row `key` of the live conversion table holds the value in tenths in column 3 (X100F research notes rule 2: a key
 * stock does not have would be stored as 0 without complaint). */
static int key_offered(unsigned int axis, int key)
{
    const unsigned int *t = setp_conv_tables[setting[axis]];
    int i;
    if (!t || key < 0) return 0;
    for (i = 0; i <= key; ++i, t += 4)
        if (t[0] == 0xffffu && t[1] == 0xffffu && t[2] == 0xffffu && t[3] == 0xffffu) return 0;
    t -= 4;
    return (int)t[3] == 10 * tone_steps_value_of_key((unsigned int)key);
}

#ifdef XPP_STILL_RAW_CONVERSION
unsigned int FM_Xt20Tone_capture(void)
{
    unsigned int values = 0;
    for (unsigned int axis = 0; axis < TONE_STEPS_AXES; ++axis) {
        int word = tone_steps.word[axis];
        if (word && stock_key(axis) == tone_steps_word_under(word))
            values |= (unsigned int)(tone_steps_word_half(word) + 5) <<
                      (axis ? FM_RAW_SHADOW : FM_RAW_HIGHLIGHT);
    }
    return values;
}

static int FM_Tone_makerValue(const void *source)
{
    unsigned int values;
    if (!FM_Xt20Raw_captureMaker(source, &values))
        return -1;
    unsigned int highlight = FM_Xt20Raw_field(values, FM_RAW_HIGHLIGHT);
    unsigned int shadow = FM_Xt20Raw_field(values, FM_RAW_SHADOW);
    return highlight || shadow ? (int)(0x1000u | highlight | (shadow << 4)) : -1;
}

static struct x70_makernote_tag tone_tag = {
    .tag = 0x1f04, .type = X70_MAKERNOTE_SHORT, .capture_value = FM_Tone_makerValue,
};

static void FM_Tone_registerTag(void)
{
    (void)x70_makernote_add(&tone_tag);
}
FM_ON(FM_BootSettings, FM_Tone_registerTag);
#endif

/* ---- SETTINGS.JSN: {"highlight_tenths":15,"shadow_tenths":0} (a half step, or 0) ---- */
static char settings_buffer[64];
static jsmntok_t tokens[6];
extern struct x70_settings_file tone_steps_settings;
X70_SHARED struct x70_timer tone_steps_poll_timer;
static const char *const names[TONE_STEPS_AXES] = {"highlight_tenths", "shadow_tenths"};

static int decode(const char *text, int length)
{
    struct x70_json json;
    int fresh[TONE_STEPS_AXES] = {0, 0}, i, at, v, found = 0;
    if (x70_json_parse(&json, text, length, tokens, 6) < 0 || tokens[0].type != JSMN_OBJECT) return -22;
    for (i = 0; i < TONE_STEPS_AXES; ++i) {
        if ((at = x70_json_find(&json, 0, names[i])) < 0) continue;
        ++found;
        if (x70_json_integer(&json, at, &v) < 0 || v % 5 || !tone_steps_valid(v / 5)) return -22;
        fresh[i] = tone_steps_word(v / 5) ? v / 5 : 0;
    }
    if (tokens[0].size != found) return -22;            /* an unknown member: refuse the section */
    for (i = 0; i < TONE_STEPS_AXES; ++i) tone_steps.loaded_tenths[i] = fresh[i] * 5;
    return found > 0;
}
static int encode(struct x70_json_writer *writer)
{
    x70_json_text(writer, "{\"highlight_tenths\":");
    x70_json_int(writer, tone_steps_word_half(tone_steps.word[0]) * 5);
    x70_json_text(writer, ",\"shadow_tenths\":");
    x70_json_int(writer, tone_steps_word_half(tone_steps.word[1]) * 5);
    x70_json_text(writer, "}");
    return writer->error ? -22 : 0;
}
static void request_save(void)
{
    ++tone_steps.saves;
    FM_NativeSettingsRequestSave(&tone_steps_settings, 0);
}

/* ---- tracking: a timer only while a half step is set (or the card's one is still to restore) ---- */
static void poll(void);
static void track_follow(void);
static void track_on(void) { track_follow(); }
static int menu_mode(void) { return ui_mode >= 3 && ui_mode <= 6; }    /* REC, PLAY, SET-UP */

/* ui task: the card's half steps, where stock still holds the value each rides on. */
void tone_steps_restore_on_ui(void)
{
    int i, dropped = 0;
    if (tone_steps.restore_state == 2) return;                          /* a choice was made meanwhile */
    if (!menu_mode() || (FM_DRangePriority_toneRestoreReady && !FM_DRangePriority_toneRestoreReady())) {
        tone_steps.restore_state = 1;                                  /* not yet: the poll posts again */
        return;
    }
    for (i = 0; i < TONE_STEPS_AXES; ++i) {
        int word = tone_steps_word(tone_steps.loaded_tenths[i] / 5);
        if (!word) continue;
        int key = priority_baseline((unsigned int)i);
        if (key < 0) key = stock_key((unsigned int)i);
        if (key == tone_steps_word_under(word)) { tone_steps.word[i] = word; ++tone_steps.restores; }
        else ++dropped;             /* changed without the card: stock's value stands */
        tone_steps.loaded_tenths[i] = 0;
    }
    tone_steps.dropped += (unsigned int)dropped;
    tone_steps.restore_state = 2;
    if (dropped) request_save();
}
/* A changed manual stock value drops the fraction. Priority owns the working
 * values temporarily, so its integer settings leave the saved halves intact. */
X70_SHARED volatile int tone_steps_clear_posted;
#define clear_posted tone_steps_clear_posted
void tone_steps_clear_on_ui(void)
{
    int i, changed = 0;
    clear_posted = 0;
    for (i = 0; i < TONE_STEPS_AXES; ++i) {
        int word = tone_steps.word[i], key;
        if (!word || priority_baseline((unsigned int)i) >= 0) continue;
        key = stock_key((unsigned int)i);
        if (key >= 0 && key != tone_steps_word_under(word)) { tone_steps.word[i] = 0; ++tone_steps.clears; changed = 1; }
    }
    if (changed) request_save();
}
/* The poll timer's start (track_on: the UI task and the settings timer) and
 * its stop (poll, on the timer task) are one decision, made by one caller
 * at a time: x70_timer_start sets running only after the stock call
 * returns, so an unguarded check can pass on both sides at once, start the
 * periodic timer twice on one struct and leak the first handle, which no
 * later stop can then reach. A caller that arrives while a decision runs
 * asks for one more pass instead. */
static void track_follow(void)
{
    static volatile unsigned int taken, again;
    for (;;) {
        int want;
        if (!__sync_bool_compare_and_swap(&taken, 0, 1)) { again = 1; return; }
        again = 0;
        want = !(tone_steps.restore_state == 2 && !tone_steps.word[0] && !tone_steps.word[1] && !clear_posted);
        if (want && !tone_steps_poll_timer.running)
            (void)x70_timer_start(&tone_steps_poll_timer, X70_TIMER_PERIODIC, 500, poll);
        else if (!want && tone_steps_poll_timer.running)
            (void)x70_timer_stop(&tone_steps_poll_timer);
        __sync_lock_release(&taken);
        if (!again) return;
    }
}
static void poll(void)
{
    int i, stale = 0;
    ++tone_steps.polls;
    if (tone_steps.restore_state == 1) {
        /* Claim the posted state before posting: a choice made on the UI
         * task meanwhile stores 2, and either this claim fails (no post) or
         * the choice overwrites the claim and the restore below stands
         * down. Storing 3 after the post would erase that choice. */
        if (__sync_bool_compare_and_swap(&tone_steps.restore_state, 1, 3) &&
            x70_menu_post(tone_steps_restore_on_ui) != 0)
            __sync_bool_compare_and_swap(&tone_steps.restore_state, 3, 1);
        return;
    }
    if (tone_steps.restore_state == 3) return;          /* the posted restore has not run yet */
    if (tone_steps.restore_state == 0 && x70_settings_load_status(&tone_steps_settings) < 0) tone_steps.restore_state = 2;
    for (i = 0; i < TONE_STEPS_AXES; ++i) {
        int word = tone_steps.word[i], key;
        if (!word || priority_baseline((unsigned int)i) >= 0) continue;
        key = stock_key((unsigned int)i);
        if (key >= 0 && key != tone_steps_word_under(word)) stale = 1;
    }
    if (stale && !clear_posted && x70_menu_post(tone_steps_clear_on_ui) == 0) clear_posted = 1;
    track_follow();   /* whole steps only: nothing to follow */
}
/* The card's section was applied (settings timer). */
static void applied(int used)
{
    (void)used;
    if (tone_steps.loaded_tenths[0] || tone_steps.loaded_tenths[1]) { tone_steps.restore_state = 1; track_on(); }
    else tone_steps.restore_state = 2;
}
#ifndef XPP_TONE_STEPS_SETTINGS_SECTION
#define XPP_TONE_STEPS_SETTINGS_SECTION "x100f_tone_steps"
#endif
X70_SHARED struct x70_settings_file tone_steps_settings =
    X70_SETTINGS_SECTION(XPP_TONE_STEPS_SETTINGS_SECTION, decode, encode, settings_buffer, sizeof settings_buffer, applied);

/* ---- the choice (TONE CURVE, recipes), on the ui task ---- */
int tone_steps_xpp_current(unsigned int axis, unsigned int key)
{
    return axis < TONE_STEPS_AXES ? tone_steps_current_of(tone_steps.word[axis], key) : 2 * tone_steps_value_of_key(key);
}
static int select_half(unsigned int axis, int half, int persist, int save_unchanged)
{
    int key, word, now;
    if (axis >= TONE_STEPS_AXES || !tone_steps_valid(half)) { ++tone_steps.refused; return 0; }
    key = tone_steps_key_of_value(tone_steps_under_value(half));
    if (!key_offered(axis, key)) { ++tone_steps.refused; return 0; }
    FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, apply_fn)(setting[axis], (unsigned int)key);
    now = stock_key(axis);
    word = now == key ? tone_steps_word(half) : 0;       /* stock refused the value: no half step on it */
    ++tone_steps.selects;
    if (word != tone_steps.word[axis]) {
        tone_steps.word[axis] = word;
        if (tone_steps.restore_state != 2) tone_steps.restore_state = 2;   /* a choice outranks the card's */
        if (persist) request_save();
    } else if (persist && save_unchanged) {
        request_save();
    }
    if (word) track_on();
    return now == key;
}
int tone_steps_xpp_select(unsigned int axis, int half)
{
    return select_half(axis, half, 1, 0);
}
#ifdef XPP_RECIPES_FILES
int FM_ToneSteps_applyRecipe(unsigned int axis, int half, int persist)
{
    return select_half(axis, half, persist, 1);
}
void FM_ToneSteps_commitRecipe(void)
{
    request_save();
}
#endif

static void start(void)
{
    x70_settings_start(&tone_steps_settings, 300);
}
X70_INIT_LATE(start);
