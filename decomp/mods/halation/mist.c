/* MIST FILTER: a diffusion filter over a still's developed picture (lib/mist),
 * after HALATION, on the cameras with memory for it (fm_still_diffusion.h).
 * TYPE BLACK, WHITE or WARM and a grade from 1/8 to 1; OFF, the picture is
 * never read. */
#include "fm_still_diffusion.h"
#include "fm_still_effects.h"

#if FM_STILL_HAS_DIFFUSION
#include "fm_action_declare.h"
#include "fm_custom_setting.h"
#include "fm_look_order.h"
#include "fm_menu_declare.h"
#include "fm_still_effect_availability.h"
#include "mist_settings.h"
#include "words.h"

/* MIST FILTER's own key in HIDE FEATURES, beside HALATION's. */
enum { MIST_FEATURE = 387 };

/* ---- The shot. ---- */

static FM_StillDiffusionLook chosen_look(void)
{
    return (FM_StillDiffusionLook){mist_type, mist_grade};
}

static int look_valid(const FM_StillDiffusionLook *look)
{
    return (unsigned int)look->type < X70_MIST_TYPES && (unsigned int)look->grade < X70_MIST_GRADES;
}

static void mist_chosen(void)
{
    const FM_StillDiffusionLook look = chosen_look();
    FM_StillDiffusionChosen(&look);
}

static int wanted(void)
{
    const FM_StillDiffusionLook look = chosen_look();
    return look.grade != X70_MIST_OFF && look_valid(&look);
}

static const void *latch(const FM_StillShot *shot)
{
    static FM_StillDiffusionLook look;
    struct FM_StillEffects asked;
    if (!FM_StillInTime(shot))
        return NULL;
    look = FM_StillEffectsOf(shot, &asked) ? (FM_StillDiffusionLook){asked.mist_type, asked.mist} : chosen_look();
    return look.grade != X70_MIST_OFF && look_valid(&look) ? &look : NULL;
}

FM_STILL_DIFFUSION(mist, MIST_FEATURE, latch, wanted);

/* ---- Menu. ---- */

#define MIST_OFF_MODES (FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_HEIF)
FM_STILL_EFFECT_ACTION_ENABLED(MistFilter_stillEffectEnabled, MIST_OFF_MODES)

extern const struct x70_menu_item mist_type_item, mist_grade_item;

static const char *const type_words[X70_MIST_TYPES] = {"BLACK", "WHITE", "WARM"};
static const char *const grade_words[X70_MIST_GRADES] = {"OFF", "1/8", "1/4", "1/2", "1"};
static const struct FM_ActionChoiceDeclaration type_choices[] = {
    {"BLACK", X70_MIST_BLACK}, {"WHITE", X70_MIST_WHITE}, {"WARM", X70_MIST_WARM},
};
static const struct FM_ActionChoiceDeclaration grade_choices[] = {
    {"OFF", X70_MIST_OFF}, {"1/8", 1}, {"1/4", 2}, {"1/2", 3}, {"1", 4},
};

static void changed(const void *row)
{
    FilmEffects_changed(row);
    mist_chosen();
}
static void changed_type(uint32_t item, int value) { (void)item; (void)value; changed(FM_FILM_EFFECTS_RECORD(mist_type)); }
static void changed_grade(uint32_t item, int value) { (void)item; (void)value; changed(FM_FILM_EFFECTS_RECORD(mist_grade)); }

FM_ACTION(mist_type, .label = MIST_TYPE_WORD, .short_label = "MIST TYPE", .value = &mist_type,
          .enabled = MistFilter_stillEffectEnabled, .assign = FM_FILM_EFFECTS_ASSIGN,
          FM_CHOICES(type_choices), .changed = changed_type, .settings = &mist_settings);
FM_ACTION(mist_grade, .label = MIST_GRADE_WORD, .short_label = "MIST FILTER", .value = &mist_grade,
          .enabled = MistFilter_stillEffectEnabled, .assign = FM_FILM_EFFECTS_ASSIGN,
          FM_CHOICES(grade_choices), .changed = changed_grade, .settings = &mist_settings);

#if FM_FILM_EFFECTS_PAGES
FM_STILL_EFFECT_MENU_STATUS(MistFilter_stillEffectStatus, MIST_OFF_MODES)

static const char *const summaries[X70_MIST_TYPES][X70_MIST_GRADES] = {
    {"OFF", "BLACK 1/8", "BLACK 1/4", "BLACK 1/2", "BLACK 1"},
    {"OFF", "WHITE 1/8", "WHITE 1/4", "WHITE 1/2", "WHITE 1"},
    {"OFF", "WARM 1/8", "WARM 1/4", "WARM 1/2", "WARM 1"},
};

/* The row shows the type and the grade. */
void MistFilter_pageText(struct FM_Text *out)
{
    const FM_StillDiffusionLook look = chosen_look();
    FilmEffects_text(out, look_valid(&look) ? summaries[look.type][look.grade] : "OFF");
}

FM_MENU(mist, PAGE("MIST FILTER", TEXT(MistFilter_pageText), STATUS(MistFilter_stillEffectStatus)));
FM_MENU_ATTACH(mist, FM_FILM_EFFECTS_PAGE_PLACE(15));
#endif
FM_MENU(mist_type, VALUE(mist_type));
FM_MENU_ATTACH(mist_type, FM_FILM_EFFECTS_ROW_PLACE(mist, 10, 349));
FM_MENU(mist_grade, VALUE(mist_grade));
FM_MENU_ATTACH(mist_grade, FM_FILM_EFFECTS_ROW_PLACE(mist, 11, 350));

/* ---- Custom settings carry the type and the grade. ---- */

static int custom_current(int *values)
{
    const FM_StillDiffusionLook look = chosen_look();
    if (!look_valid(&look))
        return 0;
    values[0] = look.type;
    values[1] = look.grade;
    return 1;
}

static void choose(int type, int grade, int persist)
{
    mist_type = type;
    mist_grade = grade;
    mist_chosen();
    if (persist)
        FM_NativeSettingsRequestSave(&mist_settings, 0);
    else
        FM_NativeSettingsPublish(&mist_settings);
}

static void custom_apply(const int *values, int persist)
{
    choose(values[0], values[1], persist);
}

static unsigned int custom_snapshot(void)
{
    return (unsigned int)mist_type | (unsigned int)mist_grade << 8;
}

static void custom_restore(unsigned int saved)
{
    choose((int)(saved & 255u), (int)(saved >> 8 & 255u), 0);
}

static const struct FM_CustomValue custom_values[] = {
    {"MIST TYPE", "TYPE", type_words, FM_FILM_EFFECTS_RECORD(mist_type), "mist_type"},
    {"MIST STRENGTH", "MIST FILTER", grade_words, FM_FILM_EFFECTS_RECORD(mist_grade), "mist_grade"},
};
FM_CUSTOM_SETTING(mist) = {
    .values = custom_values, .current = custom_current, .apply = custom_apply,
    .snapshot = custom_snapshot, .restore = custom_restore,
};
#endif
