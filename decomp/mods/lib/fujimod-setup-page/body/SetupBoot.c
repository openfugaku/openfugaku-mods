/* BOOT SETUP's choices: MANUAL, AUTOMATIC and the way to BACK UP INTERNAL
 * DATA, each in a group of its own, above a failed backup's sentence. Both
 * modes write the internal flash, so a choice asks first, as stock's
 * dialogs do, with CANCEL focused. */
#include "setup_page_parts.h"

#include "Confirmation.h"

static void SetupBoot_answered(void *context, int accepted, int dismissed)
{
    (void)context;
    if (FM_SetupPage_unwritten() != FM_SETUP_PAGE_WRITTEN)
        FM_SetupPage_answerUnwritten(accepted && !dismissed);
    else
        FM_SetupPage_answerBoot(accepted && !dismissed);
}

static const struct Focal_ConfirmationDelegate SetupBoot_question = {
    .answered = SetupBoot_answered,
};

/* The page's one dialog: the question before a mode writes the internal
 * flash, or, after a boot block no attempt wrote, TRY AGAIN / GIVE UP and
 * the question before giving up. */
enum { SETUP_BOOT_NOTHING, SETUP_BOOT_MANUAL, SETUP_BOOT_AUTOMATIC, SETUP_BOOT_TRY_AGAIN,
       SETUP_BOOT_GIVE_UP };

static void SetupBoot_ask(enum FM_SetupBoot boot, enum FM_SetupPage_Unwritten unwritten)
{
    /* The dialog keeps its words while it leaves the screen, and each new
     * one asks for its focus again: TRY AGAIN, otherwise CANCEL. */
    static unsigned char shown = SETUP_BOOT_MANUAL, asking;
    static uint32_t serial;
    const unsigned char now = unwritten == FM_SETUP_PAGE_TRY_AGAIN ? SETUP_BOOT_TRY_AGAIN :
                              unwritten == FM_SETUP_PAGE_GIVE_UP ? SETUP_BOOT_GIVE_UP :
                              boot == FM_SETUP_BOOT_AUTOMATIC ? SETUP_BOOT_AUTOMATIC :
                              boot == FM_SETUP_BOOT_MANUAL ? SETUP_BOOT_MANUAL : SETUP_BOOT_NOTHING;
    struct Focal_Confirmation dialog = {.line_count = 2};
    if (now != SETUP_BOOT_NOTHING) {
        if (!asking || now != shown) ++serial;
        shown = now;
    }
    asking = now != SETUP_BOOT_NOTHING;
    Focal_textSet(&dialog.title.label, "BOOT SETUP");
    if (shown == SETUP_BOOT_TRY_AGAIN) {
        Focal_textSet(&dialog.lines[0], "Could not write the boot block.");
        Focal_textSet(&dialog.lines[1], "Do not switch the camera off.");
        Focal_textSet(&dialog.accept, "TRY AGAIN");
        Focal_textSet(&dialog.cancel, "GIVE UP");
    } else {
        if (shown == SETUP_BOOT_GIVE_UP) {
            Focal_textSet(&dialog.lines[0], "The camera may not start.");
            Focal_textSet(&dialog.lines[1], "Give up?");
        } else {
            Focal_textSet(&dialog.lines[0], shown == SETUP_BOOT_AUTOMATIC ?
                                            "BACK UP, THEN INSTALL?" : "RESTORE STOCK BOOT?");
            Focal_textSet(&dialog.lines[1], "KEEP THE CAMERA ON");
        }
        Focal_textSet(&dialog.accept, "OK");
        Focal_textSet(&dialog.cancel, "CANCEL");
    }
    FOCAL_CONFIRMATION(.id = FOCAL_ID("question").id, .dialog = &dialog,
                       .delegate = &SetupBoot_question,
                       .presented = asking, .attach_to_root = 1,
                       .accent = SETUP_ACCENT,
                       .focus = {.index = shown == SETUP_BOOT_TRY_AGAIN ? 0 : 1, .serial = serial},
                       .no_wrap = 1);     /* a held UP or DOWN stops at the end button */
}

static void SetupBoot(const struct FM_MenuView *view)
{
    const struct FM_SetupState *s = FM_Setup_state();
    int index;
    SETUP_PAGE("boot") {
        for (index = 0; index < view->node->child_count; ++index)
            FM_SetupPage_slotGroup(FM_Menu_getChildId(view->id, index));
        if (s->boot_job == FM_SETUP_BOOT_CHECKING) {
            SETUP_CARD("checking", 16, 16) {
                FM_SetupPage_text("Checking the SD boot files", SETUP_TEXT_DETAIL, SETUP_WHITE);
            }
        } else if (s->boot_job == FM_SETUP_BOOT_WRITING ||
                   s->boot_unwritten == FM_SETUP_UNWRITTEN_TRYING) {
            SETUP_CARD("writing", 16, 16) {
                FM_SetupPage_text("DO NOT TURN OFF THE CAMERA", SETUP_TEXT_DETAIL, SETUP_WARNING);
            }
        }
        if (s->boot_unwritten) {}
        else if (s->boot_job == FM_SETUP_BOOT_FAILED) FM_SetupPage_failureCard(&s->boot_error);
        else if (s->backup == FM_SETUP_BACKUP_FAILED) FM_SetupPage_failureCard(&s->backup_error);
    }
    SetupBoot_ask(FM_SetupPage_bootQuestion(), FM_SetupPage_unwritten());
}
FM_MENU_VIEW(SetupBoot);
