/* A value of the menu tree whose action is a range: its steps on the
 * toolkit's live slider. Moving previews the step, OK applies it, and
 * leaving any other way ends the preview. */
#include "MenuStack.h"

#include "LiveSlider.h"
#include "fm_action.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "live_slider.h"
#include "menu_observation.h"
#include "menu_rows.h"
#include <string.h>

struct menu_slider {
    struct MenuPageProps props;
    FM_ActionId action;
    struct FM_ActionReading reading; /* the steps as the slider shows them */
    int step;                  /* the step shown, by its place among the options */
    unsigned char opened;
    unsigned char applied;     /* a step was applied: nothing to restore */
    unsigned char previewing;  /* the shown step is staged, not written */
    unsigned char moved;       /* the shown step is the user's, not the action's */
};

/* A build without a body's slider answers no row, and the body's own
 * definition overrides this one. */
__attribute__((weak)) const struct Focalized_LiveSlider *Focalized_menuSlider(uint32_t row)
{
    (void)row;
    return 0;
}

/* The same for the body's slider content (X70 rows fill it): the title, the
 * artwork beside it and the footer. The step's caption and the range stay the
 * action's, which is what a stock scale's steps are. */
__attribute__((weak)) void Focalized_menuSliderContent(struct Focal_SliderContent *out,
                                                       const struct Focalized_LiveSlider *slider,
                                                       int level)
{
    (void)out;
    (void)slider;
    (void)level;
}

/* The body follows the page for its own tools (the X-T20 probe): the step it
 * shows, and when the page is gone. */
__attribute__((weak)) void Focalized_menuSliderShown(FM_MenuId row, int count,
                                                     int step, int opened)
{
    (void)row;
    (void)count;
    (void)step;
    (void)opened;
}

__attribute__((weak)) void Focalized_menuSliderClosed(FM_MenuId row)
{
    (void)row;
}

static int Focalized_MenuSlider_count(const struct menu_slider *slider)
{
    struct FM_Action action;
    return FM_Action_get(slider->action, &action) == FM_Result_DONE ? action.count : 0;
}

static void Focalized_MenuSlider_observe(const struct menu_slider *slider)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    const int read = FM_Action_get(slider->action, &action) == FM_Result_DONE;
    Focalized_MenuObservation_beginOptions(FOCALIZED_MENU_OPTIONS_SLIDER, slider->props.id, slider->action,
                                           read ? action.current : FM_ACTION_NONE);
    Focalized_MenuObservation_endOptions(
        FM_Action_getOption(slider->action, slider->step, &option) == FM_Result_DONE ?
            option.key : FM_ACTION_NONE,
        read ? action.count : 0, slider->step);
}

static void Focalized_MenuSlider_endPreview(struct menu_slider *slider)
{
    if (!slider->applied) (void)FM_Action_preview(slider->action, FM_ACTION_NONE);
    slider->previewing = 0;
    slider->applied = 0;
    slider->moved = 0;
}

/* The slider asks for a step: to show it, to accept the one shown, or to
 * cancel. Several can come before the next layout. */
static void Focalized_MenuSlider_request(void *context, unsigned int operation, int amount)
{
    struct menu_slider *slider = context;
    struct FM_ActionOption option;
    const int count = Focalized_MenuSlider_count(slider);
    int target = operation == FOCAL_SLIDER_SET ? amount :
        operation == FOCAL_SLIDER_STEP ? slider->step + amount : slider->step;
    if (target >= count) target = count - 1;
    if (target < 0) target = 0;
    if (operation == FOCAL_SLIDER_CANCEL) {
        Focalized_MenuSlider_endPreview(slider);
        slider->props.back(slider->props.context);
        return;
    }
    if (FM_Action_getOption(slider->action, target, &option) != FM_Result_DONE ||
        !option.allowed) return;
    if (operation == FOCAL_SLIDER_ACCEPT) {
        /* The action has ended or has other steps than the ones shown: show
         * those, and write nothing until OK accepts one of them. */
        if (!FM_Action_isCurrent(&slider->reading)) {
            Focal_relayout(slider);
            return;
        }
        if (FM_Action_apply(slider->action, option.key) != FM_Result_DONE) return;
        Focalized_MenuObservation_applied(slider->props.id, slider->action, option.key);
        slider->applied = 1;
        slider->previewing = 0;
        slider->props.back(slider->props.context);
        return;
    }
    if (target == slider->step) return;
    slider->step = target;
    /* The step shown is the user's from now on, whether the action shows
     * it too (a preview) or declares none (a mod's range): OK writes it. */
    slider->moved = 1;
    slider->previewing =
        FM_Action_preview(slider->action, option.key) == FM_Result_DONE;
    Focalized_MenuSlider_observe(slider);
    Focal_relayout(slider);
}

static void Focalized_MenuSlider_cleanup(void *state)
{
    struct menu_slider *slider = state;
    Focalized_MenuSlider_endPreview(slider);
    Focalized_menuSliderClosed(slider->props.id);
}

void MenuSlider(struct MenuPageProps props)
{
    FOCAL_COMPONENT(MenuSlider) {
        struct menu_slider *slider = FOCAL_STATE(struct menu_slider);
        struct FM_MenuNode node;
        struct FM_Action action;
        struct FM_ActionOption option;
        struct Focal_SliderContent content;
        const struct Focalized_LiveSlider *slider_body = Focalized_menuSlider(props.id);
        int index;
        const int opening = slider ? !slider->opened : 0;
        if (!slider) return;
        slider->props = props;
        /* A slider is not a list of options: the page shows it whole. */
        Focalized_MenuObservation_pickerList(0);
        if (FM_Menu_getNode(props.id, &node) != FM_Result_DONE ||
            FM_Action_get(node.action, &action) != FM_Result_DONE) return;
        slider->action = node.action;
        slider->reading = FM_Action_reading(node.action);
        if (!slider->opened) {
            slider->opened = 1;
            Focal_onCleanup(slider, Focalized_MenuSlider_cleanup);
        }
        /* It opens on the step the action holds now, and a slider presented
         * again takes that step again: the component keeps the step it showed
         * last time, which the value may no longer hold (OK wrote it, BACK put
         * the opening value back). Once the user moved it the step stays
         * theirs: a preview of ours makes the action hold that same step,
         * and an action without a preview holds its own until OK. */
        if (!slider->moved) {
            slider->applied = 0;
            for (index = 0; index < action.count; ++index)
                if (FM_Action_getOption(node.action, index, &option) == FM_Result_DONE &&
                    option.key == action.current) slider->step = index;
        }
        if (slider->step >= action.count) slider->step = action.count ? action.count - 1 : 0;
        Focalized_MenuObservation_tabs(0, 0, 0, 0);
        Focalized_MenuSlider_observe(slider);
        memset(&content, 0, sizeof content);
        /* The page as the action holds it: the row's caption, the step's own
         * caption and the range of steps. */
        Focal_textSet(&content.title, node.label.utf8);
        if (FM_Action_getOption(node.action, slider->step, &option) == FM_Result_DONE)
            Focal_textSet(&content.value, option.caption.utf8);
        content.minimum = 0;
        content.maximum = action.count ? action.count - 1 : 0;
        content.current = slider->step;
        /* The set and cancel the body's own scale screen names. */
        content.hints[0] = (struct Focal_FooterHint){
            FOCAL_FOOTER_GLYPH_CONFIRM, 0, "SET"};
        content.hints[1] = (struct Focal_FooterHint){
            FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"};
        /* A row with its own slider names the title artwork beside that
         * caption and the footer's hints. */
        if (slider_body) Focalized_menuSliderContent(&content, slider_body, slider->step);
        Focalized_menuSliderShown(props.id, action.count, slider->step, opening);
        Focalized_MenuObservation_title(node.label.utf8);
        Focalized_MenuObservation_focusedText(node.label.utf8, content.value.utf8);
        FOCAL_LIVE_SLIDER(.id = FOCAL_ID("slider").id, .content = &content,
                          .request = Focalized_MenuSlider_request, .context = slider);
    }
}
