#ifndef FM_SETUP_BOOT_DIALOG_H
#define FM_SETUP_BOOT_DIALOG_H

/* BOOT SETUP on a page stock draws, while the setup keeps the bytes of a boot
 * block no attempt wrote (FM_SetupState.boot_unwritten): the question to try
 * again and, when it is declined, the question to give up; declining that
 * asks the first again, so the bytes go only on OK to it. Stock's
 * confirmation has OK and CANCEL only, with CANCEL selected, and two lines
 * of at most 27 characters.
 *
 * For the one page of a body that shows BOOT SETUP: it includes this once.
 * The page calls FM_SetupBootDialog_show on the UI task whenever it is shown
 * and redraws, and in place of its own rows' actions. It opens the question
 * that is due unless a dialog is open, and returns 1 while the setup keeps
 * the bytes (the page then starts nothing else). `again` is the page's way
 * to be called once more from the UI task (a posted redraw); an answer asks
 * for it.
 *
 * Stock reports a canceled dialog like CANCEL. The page therefore calls
 * FM_SetupBootDialog_closed when its menu closes (X70_MENU_INACTIVE): the
 * open question is canceled without counting as an answer, the bytes stay
 * kept, and the next time the page is shown it asks to try again first. */
#include "fm_nand_backup.h"
#include "fm_setup.h"
#include "x70_dialog.h"

/* The installer's VERIFY: the block may be erased and no bytes are kept. */
#define FM_SETUP_BOOT_DIALOG_NOT_WRITTEN "NOT WRITTEN. KEEP CAMERA ON"

static unsigned char FM_SetupBootDialog_givingUp, FM_SetupBootDialog_asking, FM_SetupBootDialog_closing;
static void (*FM_SetupBootDialog_again)(void);

static void FM_SetupBootDialog_answered(int ok)
{
    FM_SetupBootDialog_asking = 0;
    if (FM_SetupBootDialog_closing)
        return;
    if (FM_Setup_state()->boot_unwritten != FM_SETUP_UNWRITTEN_ASKING) {
        FM_SetupBootDialog_givingUp = 0;
    } else if (FM_SetupBootDialog_givingUp) {
        FM_SetupBootDialog_givingUp = 0;
        if (ok) FM_Setup_giveUpBoot();
    } else if (ok) {
        if (FM_Setup_retryBoot() == FM_NAND_VERIFY)
            (void)x70_dialog_message(FM_SETUP_BOOT_DIALOG_NOT_WRITTEN);
    } else {
        FM_SetupBootDialog_givingUp = 1;
    }
    if (FM_SetupBootDialog_again) FM_SetupBootDialog_again();
}

static int FM_SetupBootDialog_show(void (*again)(void))
{
    const unsigned int unwritten = FM_Setup_state()->boot_unwritten;
    if (!FM_Setup_retryBoot || unwritten == FM_SETUP_UNWRITTEN_NONE) {
        FM_SetupBootDialog_givingUp = 0;
        return 0;
    }
    FM_SetupBootDialog_again = again;
    if (unwritten == FM_SETUP_UNWRITTEN_ASKING && !x70_dialog_active())
        FM_SetupBootDialog_asking = (FM_SetupBootDialog_givingUp ?
            x70_dialog_confirm2("BOOT SETUP", "CAMERA MAY NOT START", "GIVE UP?",
                                FM_SetupBootDialog_answered) :
            x70_dialog_confirm2("BOOT SETUP", "BOOT BLOCK NOT WRITTEN", "DO NOT SWITCH OFF. RETRY?",
                                FM_SetupBootDialog_answered)) != 0;
    return 1;
}

static void FM_SetupBootDialog_closed(void)
{
    if (FM_SetupBootDialog_asking) {
        FM_SetupBootDialog_closing = 1;
        x70_dialog_cancel();
        FM_SetupBootDialog_closing = 0;
        FM_SetupBootDialog_asking = 0;
    }
    FM_SetupBootDialog_givingUp = 0;
}

#endif
