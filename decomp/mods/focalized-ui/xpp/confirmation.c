#include "confirmation.h"
#include "Confirmation.h"
#include "focal_components.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "stock_text.h"
#include "xpp_focal_menu.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_lists.h"
#include <string.h>

/* ---- Stock's own confirmation dialogs -----------------------------------
 *
 * FORMAT, the two RESET rows and the other rows whose OK opens
 * stock's own dialog: the shared MenuConfirmation asks the question over the
 * page, and its answer is the key stock's dialog would receive (OK runs the
 * operation, BACK cancels it). Stock's dialog stays the operation's owner:
 * Focal answers it and never runs an operation itself. */
static struct Focal_Confirmation xpp_focal_confirm_dialog;
static struct Focal_Text xpp_focal_confirm_label;
static enum {
    CONFIRM_ASKING,
    CONFIRM_ACCEPTED,
    CONFIRM_CANCEL_QUEUED,
    CONFIRM_CANCEL_SENT,
} confirm_answer;
static unsigned int xpp_focal_confirm_serial;
static void (*confirm_clear_owner)(void);

int xpp_focal_native_dialog(void)
{
#ifdef XPP_FOCAL_NATIVE_DIALOG_FIRST
    extern volatile unsigned short ui_c_rec_menu_state;
    const unsigned int state = ui_c_rec_menu_state;
    return state >= XPP_FOCAL_NATIVE_DIALOG_FIRST && state <= XPP_FOCAL_NATIVE_DIALOG_LAST;
#else
    return 0;
#endif
}

int xpp_focal_confirm_accepted(void) { return confirm_answer == CONFIRM_ACCEPTED; }
int xpp_focal_confirm_cancelling(void) { return confirm_answer >= CONFIRM_CANCEL_QUEUED; }
int xpp_focal_confirm_cancel_sent(void) { return confirm_answer == CONFIRM_CANCEL_SENT; }
void xpp_focal_confirm_reset(void) { confirm_answer = CONFIRM_ASKING; }

void xpp_focal_confirm_named(const struct Focal_Row *row)
{
    if (row) Focal_textSet(&xpp_focal_confirm_label, row->label.utf8);
    else xpp_focal_confirm_label.utf8[0] = 0;
}

/* Mark the dispatch of this pair on the UI task, immediately before stock
 * receives its BACK press. The release follows the stock press handler. */
static int cancel_due(void)
{
    if (confirm_answer != CONFIRM_CANCEL_QUEUED) return 0;
    confirm_answer = CONFIRM_CANCEL_SENT;
    return 1;
}

void xpp_focal_confirm_answer(int accepted)
{
    if (!accepted) {
        /* Keep the Focal dialog over stock while BACK is queued. A new BACK
         * can retry a dropped pair. The queue refuses a duplicate check. */
        if (confirm_answer == CONFIRM_ASKING || confirm_answer == CONFIRM_CANCEL_QUEUED) {
            const int already_queued = confirm_answer == CONFIRM_CANCEL_QUEUED;
            confirm_answer = CONFIRM_CANCEL_QUEUED;
            if (xpp_menu_post_checked_key(XPP_KEY_DISP_B, cancel_due) && !already_queued)
                xpp_focal_confirm_reset();
        }
        return;
    }
    if (confirm_answer != CONFIRM_ASKING) return;
    /* Stock's dialogs open on CANCEL. Accepting moves to OK and lets stock
     * take over for the operation and any screen it opens. */
    confirm_answer = CONFIRM_ACCEPTED;
    confirm_clear_owner();
    (void)xpp_menu_post_key(XPP_KEY_UP);
    (void)xpp_menu_post_key(XPP_KEY_EXE_M);
    FM_FocalHost_redraw();
}

static void xpp_focal_confirm_selected(void *context, int accepted, int dismissed)
{
    (void)context;
    (void)dismissed;
    xpp_focal_confirm_answer(accepted);
}

static const struct Focal_ConfirmationDelegate xpp_focal_confirm_delegate = {
    .answered = xpp_focal_confirm_selected,
};

/* Stock's dialog strings for the row whose dialog is up, from the body's
 * facts (targets/xt20-211.h): which of stock's own messages the dialog shows,
 * named by the row's stock caption text id. */
struct xpp_focal_dialog_texts {
    unsigned int caption, title, first, second, accept, cancel;
};
static const struct xpp_focal_dialog_texts xpp_focal_dialog_texts[] = { XPP_CONFIRM_DIALOGS };

extern unsigned int FM_XppStock_tableRows(const struct menu_table *table);

/* The strings the open row names, or 0: a row whose dialog texts are not
 * recorded keeps the row's label and the standard buttons. Rows name their
 * caption in word 1 (a list page) or word 2 (a section page). */
static const struct xpp_focal_dialog_texts *xpp_focal_dialog_texts_for(
    const struct menu_table *table, unsigned int raw)
{
    unsigned int caption;
    if (!table || !table->resources || raw >= FM_XppStock_tableRows(table)) return 0;
    caption = table->resources[raw].words[1];
    if (!caption) caption = table->resources[raw].words[2];
    if (!caption) return 0;
    for (unsigned int i = 0; i < sizeof xpp_focal_dialog_texts / sizeof xpp_focal_dialog_texts[0]; ++i)
        if (xpp_focal_dialog_texts[i].caption == caption) return &xpp_focal_dialog_texts[i];
    return 0;
}

static void xpp_focal_dialog_text(struct Focal_Text *out, unsigned int resource)
{
    out->utf8[0] = 0;
    if (resource) (void)FM_XppFocal_stockText(resource, out->utf8, sizeof out->utf8);
}

/* Stock's dialog strings are read once, when the menu page prepares: the text
 * catalog is loaded by then, and a dialog opening never waits on stock's
 * catalog reader. */
struct xpp_focal_dialog_strings {
    struct Focal_Text title, first, second, accept, cancel;
};
static struct xpp_focal_dialog_strings xpp_focal_dialog_strings[
    sizeof xpp_focal_dialog_texts / sizeof xpp_focal_dialog_texts[0]];
static unsigned int xpp_focal_dialog_strings_ready;

static void xpp_focal_dialog_strings_load(void)
{
    unsigned int complete = 1;
    for (unsigned int i = 0; i < sizeof xpp_focal_dialog_texts / sizeof xpp_focal_dialog_texts[0]; ++i) {
        const struct xpp_focal_dialog_texts *texts = &xpp_focal_dialog_texts[i];
        struct xpp_focal_dialog_strings *out = &xpp_focal_dialog_strings[i];
        memset(out, 0, sizeof *out);
        xpp_focal_dialog_text(&out->title, texts->title);
        xpp_focal_dialog_text(&out->first, texts->first);
        xpp_focal_dialog_text(&out->second, texts->second);
        xpp_focal_dialog_text(&out->accept, texts->accept);
        xpp_focal_dialog_text(&out->cancel, texts->cancel);
        if (!out->title.utf8[0] || !out->accept.utf8[0] || !out->cancel.utf8[0] ||
            (texts->first && !out->first.utf8[0]) || (texts->second && !out->second.utf8[0]))
            complete = 0;
    }
    /* The text catalog was not loaded yet: retry when a dialog opens. */
    xpp_focal_dialog_strings_ready = complete;
}

void xpp_focal_confirm_load(void)
{
    if (!xpp_focal_dialog_strings_ready) xpp_focal_dialog_strings_load();
}

/* The dialog's title, question and buttons in stock's own words. */
void xpp_focal_confirm_prepare(const void *table, unsigned int raw, void (*clear_owner)(void))
{
    const struct xpp_focal_dialog_texts *texts = xpp_focal_dialog_texts_for(table, raw);
    confirm_clear_owner = clear_owner;
    struct Focal_Text title = xpp_focal_confirm_label;
    memset(&xpp_focal_confirm_dialog, 0, sizeof xpp_focal_confirm_dialog);
    Focal_textSet(&xpp_focal_confirm_dialog.accept, "OK");
    Focal_textSet(&xpp_focal_confirm_dialog.cancel, "CANCEL");
    if (texts) {
        const struct xpp_focal_dialog_strings *words;
        unsigned int index = (unsigned int)(texts - xpp_focal_dialog_texts);
        if (!xpp_focal_dialog_strings_ready) xpp_focal_dialog_strings_load();
        words = &xpp_focal_dialog_strings[index];
        if (words->title.utf8[0]) title = words->title;
        xpp_focal_confirm_dialog.lines[0] = words->first;
        xpp_focal_confirm_dialog.lines[1] = words->second;
        xpp_focal_confirm_dialog.line_count = (unsigned char)(
            (texts->first != 0) + (texts->second != 0));
        if (words->accept.utf8[0]) xpp_focal_confirm_dialog.accept = words->accept;
        if (words->cancel.utf8[0]) xpp_focal_confirm_dialog.cancel = words->cancel;
    }
    memcpy(xpp_focal_confirm_dialog.title.label.utf8, title.utf8,
           sizeof xpp_focal_confirm_dialog.title.label.utf8);
    xpp_focal_confirm_reset();
    if (++xpp_focal_confirm_serial == 0) xpp_focal_confirm_serial = 1;
}

void xpp_focal_confirm_window(void)
{
    FOCAL_CONFIRMATION(
        .id = FOCAL_ID("xt20-confirm").id,
        .dialog = &xpp_focal_confirm_dialog,
        .delegate = &xpp_focal_confirm_delegate,
        .focus = {.index = 1, .serial = xpp_focal_confirm_serial},
        .presented = 1,
        .accent = FOCAL_ACCENT_BLUE,
        .no_wrap = 1,
    );
}
