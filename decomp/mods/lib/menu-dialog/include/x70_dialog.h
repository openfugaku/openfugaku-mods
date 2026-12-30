#ifndef X70_DIALOG_H
#define X70_DIALOG_H

/* Call from a lib/menu screen in the UI task. Legacy confirm/message
 * copy 1..27 printable ASCII characters. Opens return 1 on success, 0 when
 * busy, invalid or outside a menu. CANCEL is initially selected. */
/* A native tree presenter supplies its current ownership and requests its
 * own layout. Its session cancels only its dialogs when it unmounts. */
void FM_MenuDialog_setPresenter(int (*active)(void), void (*redraw)(void));
void FM_MenuDialog_cancelPresented(void);
/* Let the presenter route hardware keys through its own focus when it
 * renders the open menu dialog. */
int FM_MenuDialog_presenterOwnsInput(void);

#define X70_DIALOG_TEXT_MAX 27
int x70_dialog_confirm(const char *text, void (*done)(int ok));
/* Stock RESET title and two prompt lines. Title/line1 must be nonempty;
 * line2 may be NULL or empty. Printable ASCII is copied; an oversized
 * line is cut to its capacity with a final '.'. Existing confirm keeps
 * its 1..27-byte input contract and uses title CONFIRM / no second line. */
#define X70_DIALOG_TITLE_MAX 28
#define X70_DIALOG_LINE_MAX 28
int x70_dialog_confirm2(const char *title, const char *line1,
                        const char *line2, void (*done)(int ok));
int x70_dialog_message(const char *text);
/* Passive ownership of a menu warning. Observers must verify its rendered
 * text and warning icon, rather than the retained parent selection band. */
struct x70_dialog_message_state {
    unsigned int active;
    const void *owner;
    unsigned int owner_row;
    const char *text;
};
extern struct x70_dialog_message_state x70_dialog_message_state;
int x70_dialog_active(void);
/* Scrollable review in the stock confirmation frame. The caller keeps rows
 * and their strings immutable until done; title/buttons are copied. Native
 * value resources take precedence over text. The list displays six rows above
 * two side-by-side buttons. LEFT/RIGHT selects, UP/DOWN scrolls, and hardware
 * BACK cancels with result 2; initial_button is 0..1.
 * Result 0/1 identifies the button; 2 means cancellation, delivered once. */
struct x70_dialog_review_value { unsigned int resource; const char *text; };
struct x70_dialog_review_row {
    unsigned int icon;
    const char *label;
    struct x70_dialog_review_value before, after;
    const char *short_label; /* stock abbreviation when the full label exceeds its column */
};
#define X70_DIALOG_REVIEW_ROWS 32
#define X70_DIALOG_REVIEW_TITLE_MAX 95
/* Passive presentation state: selected_button is 0 (Save) or 1 (Discard).
 * The native parent cursor is retained; observers can verify this button's
 * actual pixels instead of mistaking the parent cursor for the modal one. */
struct x70_dialog_review_state {
    unsigned int active, count, selected_button, top;
    const void *owner;
    unsigned int owner_row;
};
extern struct x70_dialog_review_state x70_dialog_review_state;
int x70_dialog_review(const char *title, const struct x70_dialog_review_row *rows,
                       unsigned int count, const char *const buttons[2],
                       unsigned int initial_button, void (*done)(int));
/* The open menu dialog, for a list presenter that draws it itself over a
 * presented page (x70_menu_page_present): 0 when none. Its keys still go
 * through x70_dialog_input. Text and rows stay valid while it is open. */
enum x70_dialog_kind { X70_DIALOG_NONE, X70_DIALOG_CONFIRM, X70_DIALOG_NOTICE, X70_DIALOG_REVIEW };
struct x70_dialog_view {
    unsigned int kind;             /* enum x70_dialog_kind */
    const char *title, *line1, *line2; /* NOTICE: line1 only */
    unsigned int selected;         /* CONFIRM: 0 OK, 1 CANCEL; REVIEW: its button */
    /* REVIEW: its rows and its two buttons' labels. */
    const struct x70_dialog_review_row *rows;
    unsigned int count;
    const char *buttons[2];
};
int x70_dialog_describe(struct x70_dialog_view *out);
enum x70_dialog_notice_style { X70_DIALOG_INFO, X70_DIALOG_WARNING };
/* Live-host notices: stock status/warning panels, copied ASCII, no menu/cursor
 * changes. owner is a stable host identity. Same owner may replace its text.
 * The host owns the busy/input gate and explicitly cancels on close/clear.
 * Cancel is quiet: caller schedules its one redraw after the close barrier.
 * Draw preserves the host and appends the notice after it in menu bank 1. */
int x70_dialog_live_message(const void *owner, const char *text);
/* Explicit stock presentation: INFO has no warning stripe/icon; WARNING
 * retains NO CARD's panel. The two-argument API retains WARNING. */
int x70_dialog_live_message_style(const void *owner, const char *text,
                                  enum x70_dialog_notice_style style);
int x70_dialog_live_draw(const void *owner);
void x70_dialog_live_cancel(const void *owner);

/* Opt into menu-dialog/card-pages to present an owned dialog
 * before the parent renderer. No .draw callback is needed. Forward raw keys
 * through input first:
 * -1 means inactive, 0 means consumed. Keys/phases match x70_menu.input.
 * UP/DOWN select, OK accepts selected button, LEFT/BACK cancel. A notice
 * closes on OK/LEFT/BACK. Repeats cannot confirm. The cursor never moves.
 * Call cancel on X70_MENU_INACTIVE or before leaving the owning screen.
 * Legacy custom screens may still call draw first and return when it is 1;
 * it does not duplicate a dialog already drawn by the native card pass. */
int x70_dialog_draw(void);
int x70_dialog_input(unsigned int key, unsigned int phase);
void x70_dialog_cancel(void);

#endif
