/* MANUAL or AUTOMATIC on BOOT SETUP: a check on the one in use, its name
 * and what it means. AUTOMATIC backs up internal data before it installs
 * the bootloader, and shows that backup's progress while it runs. */
#include "setup_page_parts.h"

#include "Checkmark.h"
#include "fm_id.h"

#define PADDING_LEFT 18u

static void SetupBootChoice(const struct FM_MenuView *view)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct FM_SetupState *s = FM_Setup_state();
    const int automatic = FM_Id_number(view->node->action) == FM_ACTION_setup_boot_automatic;
    const int current = s->boot == (automatic ? FM_SETUP_BOOT_AUTOMATIC : FM_SETUP_BOOT_MANUAL);
    const int disabled = view->node->status != FM_MenuStatus_ENABLED;
    const unsigned int stripe = view->focused ? theme->focus_stripe_width : 0u;
    struct FM_SetupPage_Line status = {0};
    if (automatic && !current && s->backup == FM_SETUP_BACKUP_RUNNING) {
        FM_SetupPage_put(&status, "Backing up: ");
        FM_SetupPage_putBackupAmount(&status, s);
    }
    CLAY(FOCAL_ID("choice"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}, .childGap = 12,
                   .padding = {(uint16_t)(PADDING_LEFT - stripe), theme->group.padding_right,
                               16, 16}},
        .backgroundColor = view->focused ? theme->group.focus : theme->group.group,
        .border = {.color = view->focused ? Focal_Theme_accent(theme, SETUP_ACCENT) :
                                            theme->group.hairline,
                   .width = {.left = (uint16_t)stripe, .top = 1}},
    }) {
        CLAY(FOCAL_ID("check"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(22), CLAY_SIZING_FIT(0)},
                       .padding = {0, 0, 4, 0}},
        }) {
            if (current) FOCAL_CHECKMARK(.text_size = SETUP_TEXT_CARD, .accent = SETUP_ACCENT);
        }
        CLAY(FOCAL_ID("words"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 8},
        }) {
            FM_SetupPage_text(view->node->label.utf8, SETUP_TEXT_CARD,
                              disabled ? theme->text_disabled : SETUP_WHITE);
            if (automatic)
                FM_SetupPage_paragraph(SETUP_AUTOMATIC_NOTE, SETUP_TEXT_DETAIL,
                                       SETUP_TEXT_DETAIL_LINE, theme->group.secondary);
            else
                FM_SetupPage_bootInstructions(theme->group.secondary);
            if (status.used) {
                FM_SetupPage_text(status.text, SETUP_TEXT_DETAIL, theme->group.secondary);
                FM_SetupPage_progress(
                    s->backup_total ? (float)s->backup_done / (float)s->backup_total : 0.0f,
                    SETUP_PROGRESS);
            }
        }
    }
}
FM_MENU_VIEW(SetupBootChoice);
