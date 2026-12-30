/* Button Remap over lib/input's key filters, for a body whose input provider
 * runs them: an AE-L press in the shooting display becomes one whole press of
 * the movie record button, posted to stock, and the rest of that AE-L press
 * stays from stock. The two buttons' codes are the body's (FM_Input_buttonCode):
 * on a body with one AEL/AFL button (X-E5) that button. */
#include "x70mod.h"
#include "x70_settings.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_input.h"
#include "fm_input_keys.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_screen_rows.h"
#include "../include/fm_button_remap.h"

FM_FEATURE("BUTTON REMAP");

extern struct x70_settings_file fm_button_remap_settings;

/* The press under way was remapped; UI task only. */
X70_SHARED static int held;

static int remap_key_filter(unsigned int code, unsigned int argument, unsigned int phase)
{
    (void)argument;
    if (code != FM_Input_buttonCode(FM_InputButton_AE_LOCK))
        return 0;
    FM_buttonRemapProbe.last_code = code;
    FM_buttonRemapProbe.last_phase = phase;
    if (phase != FM_INPUT_KEY_PRESS) {
        const int kept = held;
        if (phase == FM_INPUT_KEY_RELEASE)
            held = 0;
        if (kept)
            ++FM_buttonRemapProbe.release_consumes;
        FM_buttonRemapProbe.last_result = kept;
        return kept;
    }
    /* Stock's shooting display with no menu of its own over it. A menu of
     * ours over it takes the keys ahead of this filter (filters run newest
     * first, and a page registers its own when it starts). */
    held = FM_ButtonRemap_remaps(FM_Screen_shootingShown(), 0, 0, FM_FEATURE_HIDDEN());
    /* Stock's queue takes the key behind what it already holds; a refused
     * post leaves AE-L kept and nothing recorded. */
    if (held) {
        ++FM_buttonRemapProbe.press_rewrites;
        (void)FM_Input_codeToStock(FM_Input_buttonCode(FM_InputButton_MOVIE_REC));
    }
    FM_buttonRemapProbe.last_result = held;
    return held;
}

static const struct FM_ActionChoiceDeclaration actions[] = {
    {"DEFAULT", FM_BUTTON_REMAP_DEFAULT, 0, "default"},
    {"MOVIE REC", FM_BUTTON_REMAP_MOVIE_REC, 0, "movie_rec"},
};

static void changed(uint32_t item, int value)
{
    (void)item;
    (void)value;
    FM_ButtonRemap_settingsChanged();
}

FM_ACTION(button_remap_ae_l, .label = "AE-L BUTTON", .value = &FM_buttonRemapAeLock,
          FM_CHOICES(actions), .changed = changed, .settings = &fm_button_remap_settings);
FM_MENU(button_remap_ae_l, VALUE(button_remap_ae_l));
FM_MENU_ATTACH(button_remap_ae_l, IN(fujimod_page), ORDER(30));

static void start(void)
{
    (void)x70_settings_start(&fm_button_remap_settings, 300);
    if (FM_Input_keyFilterRegister(remap_key_filter) == 0)
        FM_buttonRemapProbe.registered = 1u;
}
FM_ON(FM_BootBackground, start);
