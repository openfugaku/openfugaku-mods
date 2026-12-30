/* The stock-menu question about a boot block no attempt wrote
 * (fm_setup_boot_dialog.h): what opens, what each answer does, and that the kept
 * bytes go only on OK to GIVE UP. */
#include <assert.h>
#include <string.h>

#include "fm_setup.h"
#include "fm_setup_boot_dialog.h"
#include "x70_dialog.h"

static struct FM_SetupState state;
const struct FM_SetupState *FM_Setup_state(void) { return &state; }

static int retries, give_ups, retry_result;
int FM_Setup_retryBoot(void)
{
    ++retries;
    if (retry_result == 0 || retry_result == -6) state.boot_unwritten = FM_SETUP_UNWRITTEN_NONE;
    return retry_result;
}
void FM_Setup_giveUpBoot(void) { ++give_ups; state.boot_unwritten = FM_SETUP_UNWRITTEN_NONE; }

static const char *line1, *line2;
static void (*done)(int ok);
static int opens, posts;
static const char *message;
int x70_dialog_message(const char *text) { message = text; return 1; }
int x70_dialog_active(void) { return done != 0; }
/* Stock reports a canceled dialog as CANCEL. */
void x70_dialog_cancel(void)
{
    void (*answered)(int) = done;
    done = 0;
    if (answered) answered(0);
}
int x70_dialog_confirm2(const char *title, const char *first, const char *second, void (*answered)(int ok))
{
    assert(!done && strcmp(title, "BOOT SETUP") == 0);
    assert(strlen(first) <= X70_DIALOG_LINE_MAX - 1 && strlen(second) <= X70_DIALOG_LINE_MAX - 1);
    line1 = first;
    line2 = second;
    done = answered;
    ++opens;
    return 1;
}

static void again(void) { ++posts; }

/* The dialog closes, then reports; the page's posted redraw asks again. */
static void answer(int ok)
{
    void (*answered)(int) = done;
    const int before = posts;
    assert(answered);
    done = 0;
    answered(ok);
    assert(posts == before + 1);
}

static int asks(const char *first)
{
    return done && strcmp(line1, first) == 0;
}

int main(void)
{
    /* Nothing kept: nothing opens and the page goes on. */
    assert(FM_SetupBootDialog_show(again) == 0 && !opens);

    state.boot_unwritten = FM_SETUP_UNWRITTEN_ASKING;
    assert(FM_SetupBootDialog_show(again) == 1 && asks("BOOT BLOCK NOT WRITTEN"));
    assert(strcmp(line2, "DO NOT SWITCH OFF. RETRY?") == 0);
    /* Shown again while open: no second dialog. */
    assert(FM_SetupBootDialog_show(again) == 1 && opens == 1);

    /* CANCEL (or BACK) asks whether to give up; CANCEL there asks the
     * first question again. Nothing is given up. */
    answer(0);
    assert(FM_SetupBootDialog_show(again) == 1 && asks("CAMERA MAY NOT START"));
    assert(strcmp(line2, "GIVE UP?") == 0);
    answer(0);
    assert(FM_SetupBootDialog_show(again) == 1 && asks("BOOT BLOCK NOT WRITTEN"));
    assert(!retries && !give_ups);

    /* OK tries again; a round that again does not take asks again. */
    retry_result = -15;
    answer(1);
    assert(retries == 1 && FM_SetupBootDialog_show(again) == 1 && asks("BOOT BLOCK NOT WRITTEN"));

    /* While a retry waits for stock, nothing is asked and nothing starts. */
    done = 0;
    state.boot_unwritten = FM_SETUP_UNWRITTEN_TRYING;
    opens = 0;
    assert(FM_SetupBootDialog_show(again) == 1 && !opens);

    /* The menu closed under the retry question: stock cancels the dialog
     * and reports CANCEL. That is no answer: nothing is retried or given up,
     * no redraw is asked for, and the page asks to try again next time. */
    state.boot_unwritten = FM_SETUP_UNWRITTEN_ASKING;
    const int retries_before = retries, posts_before = posts;
    assert(FM_SetupBootDialog_show(again) == 1 && asks("BOOT BLOCK NOT WRITTEN"));
    FM_SetupBootDialog_closed();
    assert(!done && retries == retries_before && !give_ups && posts == posts_before);
    assert(FM_SetupBootDialog_show(again) == 1 && asks("BOOT BLOCK NOT WRITTEN"));

    /* The same under the give-up question: the first thing shown afterwards
     * is the retry question again. */
    answer(0);
    assert(FM_SetupBootDialog_show(again) == 1 && asks("CAMERA MAY NOT START"));
    FM_SetupBootDialog_closed();
    assert(!done && !give_ups);
    assert(FM_SetupBootDialog_show(again) == 1 && asks("BOOT BLOCK NOT WRITTEN"));

    /* A closed menu with no question open changes nothing else. */
    FM_SetupBootDialog_closed();
    FM_SetupBootDialog_closed();
    assert(!done && retries == retries_before && !give_ups);
    assert(FM_SetupBootDialog_show(again) == 1 && asks("BOOT BLOCK NOT WRITTEN"));
    answer(0);
    assert(FM_SetupBootDialog_show(again) == 1 && asks("CAMERA MAY NOT START") && !give_ups);

    /* OK there gives up, once. */
    answer(1);
    assert(give_ups == 1 && FM_SetupBootDialog_show(again) == 0);

    /* A retry that found the kept bytes damaged: no bytes are left, and the
     * page says not to switch off. */
    state.boot_unwritten = FM_SETUP_UNWRITTEN_ASKING;
    retry_result = -6;
    assert(FM_SetupBootDialog_show(again) == 1);
    answer(1);
    assert(message && strcmp(message, "NOT WRITTEN. KEEP CAMERA ON") == 0);
    assert(strlen(message) <= X70_DIALOG_TEXT_MAX);

    /* A retry that writes ends it. */
    state.boot_unwritten = FM_SETUP_UNWRITTEN_ASKING;
    retry_result = 0;
    assert(FM_SetupBootDialog_show(again) == 1 && asks("BOOT BLOCK NOT WRITTEN"));
    answer(1);
    assert(retries == 3 && FM_SetupBootDialog_show(again) == 0 && !done);
    return 0;
}
