/* UI navigation and key ownership. Geometry/drawing stay with the host. */
#include "internal.h"
#include "x70_canvas_host.h"
#include "x70_walkthrough_canvas.h"
#include "canvas_submit_internal.h"
X70_WALKTHROUGH_INLINE_LAYOUT;
#include "x70_dialog.h"
#undef x70_canvas_host_notice /* define the preserved two-argument symbol */
#undef x70_canvas_open_host

X70_SHARED static const struct x70_canvas_live_host *live_host;
X70_SHARED static const struct x70_canvas_screen *live_screen;
X70_SHARED static unsigned int live_row, live_busy, host_epoch, popup_entered;
const unsigned int x70_canvas_walkthrough_layout[]
__attribute__((used, aligned(4), section(".x70mod.walkthrough_canvas_layout"))) = {
    0x78575443u, 2, sizeof(struct x70_canvas_live_host),
    __builtin_offsetof(struct x70_canvas_live_host, screens),
    __builtin_offsetof(struct x70_canvas_live_host, screen_count),
    sizeof(struct x70_canvas_screen), __builtin_offsetof(struct x70_canvas_screen, id),
    (unsigned int)&live_host, (unsigned int)&live_screen, (unsigned int)&live_busy
};
X70_SHARED static unsigned int host_status, excess_streams;
X70_SHARED static unsigned int screen_rows[32];
struct host_stream { unsigned int key, epoch, active; };
X70_SHARED static struct host_stream streams[32];
int x70_menu_internal_overlay_mount(const struct x70_menu_item *, unsigned int);
int x70_menu_internal_overlay_unmount(const struct x70_menu_item *);


static int visible(const struct x70_canvas_live_host *host)
{
    return host && READ(live_host) == host && !x70_canvas_internal_closing() &&
        x70_menu_internal_overlay_screen() == host->overlay;
}
static void redraw(void)
{
    if (READ(live_host) && !READ(menu_cursor.active_1368) && !x70_canvas_internal_closing()) x70_menu_redraw();
}
static const struct x70_canvas_screen *screen_for(const struct x70_canvas_live_host *host, unsigned int id)
{
    unsigned int i;
    for (i = 0; i < host->screen_count; ++i)
        if (host->screens[i].id == id) return &host->screens[i];
    return 0;
}
static unsigned int rows_for(const struct x70_canvas_live_host *host, const struct x70_canvas_screen *screen)
{
    return READ(screen_rows[screen - host->screens]);
}
static unsigned int clamp_row(unsigned int row, unsigned int rows)
{
    return !rows ? 0 : row < rows ? row : rows - 1;
}
static int perform(struct x70_host_action action);
static int change_row(const struct x70_canvas_live_host *host, unsigned int row)
{
    struct x70_host_event event = {host->user, READ(live_screen)->id, row,
        READ(live_row), 0, X70_MENU_KEY_PRESS, -1};
    if (event.previous_row == row) return 0;
    WRITE(live_row, row); redraw();
    return host->callbacks.highlight_changed ? perform(FM_LOG_ACTION(host, host->callbacks.highlight_changed, Callback_Highlight, event.row, 1, host->callbacks.highlight_changed(&event))) : 0;
}
int x70_canvas_host_set_row(const struct x70_canvas_live_host *host, unsigned int row)
{
    if (!visible(host)) return -1;
    return change_row(host, clamp_row(row, rows_for(host, READ(live_screen))));
}
int x70_canvas_host_set_rows(const struct x70_canvas_live_host *host, unsigned int id, unsigned int rows)
{
    const struct x70_canvas_screen *screen;
    unsigned int row;
    if (!host || READ(live_host) != host || !(screen = screen_for(host, id))) return -1;
    row = clamp_row(READ(live_row), rows);
    if (screen == READ(live_screen) && row != READ(live_row) && !visible(host)) return -1;
    if (rows_for(host, screen) == rows) return 0;
    WRITE(screen_rows[screen - host->screens], rows);
    if (screen != READ(live_screen)) return 0;
    if (row != READ(live_row)) return change_row(host, row);
    redraw(); return 0;
}
unsigned int x70_canvas_host_screen(void) { return READ(live_screen) ? READ(live_screen)->id : 0; }
unsigned int x70_canvas_host_row(void) { return READ(live_row); }
unsigned int x70_canvas_host_status(void) { return READ(host_status); }
void x70_canvas_host_clear_status(unsigned int mask) { WRITE(host_status, READ(host_status) & ~mask); }

int x70_canvas_host_ready(const struct x70_canvas_live_host *host)
{
    const struct x70_canvas_popup *popup;
    if (!visible(host) || READ(live_busy)) return 0;
    popup = READ(live_screen)->popup;
    if (popup && !READ(popup_entered)) {
        if (FM_LOG_INT(popup, popup->enter, Callback_PopupEnter, 0, 0, popup->enter(popup->user)) == -2) return 0;
        WRITE(popup_entered, 1);
    }
    return 1;
}
static int cancel_popup(void)
{
    const struct x70_canvas_popup *popup = READ(live_screen) ? READ(live_screen)->popup : 0;
    if (READ(popup_entered) != 1) return 0;
    if (x70_canvas_internal_closing() || READ(menu_cursor.active_1368)) return -1;
    WRITE(popup_entered, 2); /* clear before consumer preview/discard */
    FM_LOG_VOID(popup, popup->cancel, Callback_PopupCancel, 0, 1, popup->cancel(popup->user));
    return 0;
}
int x70_canvas_host_goto(const struct x70_canvas_live_host *host, unsigned int id)
{
    return x70_canvas_host_goto_row(host, id, 0);
}
int x70_canvas_host_goto_row(const struct x70_canvas_live_host *host, unsigned int id, unsigned int row)
{
    const struct x70_canvas_screen *screen;
    if (!host || READ(live_host) != host || !(screen = screen_for(host, id))) return -1;
    if (cancel_popup() != 0) return -1;
    if (READ(live_screen) != screen || READ(live_row) != clamp_row(row, rows_for(host, screen)))
        FM_LOG(CanvasHost_Screen,host,id,clamp_row(row, rows_for(host, screen)));
    WRITE(live_screen, screen); WRITE(live_row, clamp_row(row, rows_for(host, screen)));
    WRITE(popup_entered, 0);
    WRITE(host_epoch, READ(host_epoch) + 1);
    x70_canvas_select(screen->slots);
    x70_canvas_host_ready(host);
    redraw();
    return 0;
}
int x70_canvas_open_host(const struct x70_menu_item *owner,
                         const struct x70_canvas_live_host *host, unsigned int id)
{
    unsigned int i, j, mask;
    if (!owner || !host || !host->overlay || !host->overlay->draw || !host->slots ||
        !host->slot_count || host->slot_count > 32 || !host->screens ||
        !host->screen_count || host->screen_count > 32 || READ(live_host) ||
        (READ(x70_menu_overlay_item) && READ(x70_menu_overlay_item) != host->overlay)) return -1;
    mask = host->slot_count == 32 ? ~0u : (1u << host->slot_count) - 1;
    for (i = 0; i < host->screen_count; ++i) {
        const struct x70_canvas_screen *s = &host->screens[i];
        if ((s->slots & ~mask) || s->focus > host->slot_count ||
            (s->flags & ~X70_CANVAS_SCREEN_WRAP) ||
            (s->focus && !(s->slots & (1u << (s->focus - 1)))) ||
            (s->popup && (s->focus || s->inline_choice ||
             !s->popup->enter || !s->popup->move || !s->popup->accept || !s->popup->cancel))) return -1;
        for (j = 0; j < i; ++j) if (host->screens[j].id == s->id) return -1;
    }
    if (!screen_for(host, id) || x70_canvas_mount(host->overlay, host->slots, host->slot_count) != 0) return -1;
    for (i = 0; i < host->screen_count; ++i) WRITE(screen_rows[i], host->screens[i].rows);
    WRITE(live_host, host); WRITE(live_busy, 0); WRITE(popup_entered, 0);
    FM_LOG(CanvasHost_Open, host, id, 0);
    x70_menu_internal_overlay_mount(host->overlay, X70_MENU_OVERLAY_HIDE_INFO);
    return x70_canvas_host_goto(host, id);
}
int x70_canvas_host_close(const struct x70_canvas_live_host *host)
{
    if (!host || READ(live_host) != host) return -1;
    if (cancel_popup() != 0) return -1;
    x70_dialog_live_cancel(host);
    FM_LOG(CanvasHost_Close, host, 0, 0);
    WRITE(live_host, (const struct x70_canvas_live_host *)0);
    WRITE(live_screen, (const struct x70_canvas_screen *)0); WRITE(live_busy, 0);
    WRITE(host_epoch, READ(host_epoch) + 1);
    x70_canvas_unmount();
    x70_menu_internal_overlay_unmount(host->overlay);
    if (!READ(menu_cursor.active_1368) && !x70_canvas_internal_closing()) x70_menu_redraw();
    return 0; /* held streams keep ownership until their release */
}
int x70_canvas_host_busy(const struct x70_canvas_live_host *host, unsigned int busy)
{
    unsigned int i;
    if (!host || READ(live_host) != host) return -1;
    if (busy) for (i = 0; i < 32; ++i)
        if (READ(streams[i].active)) WRITE(streams[i].epoch, 0);
    if (READ(live_busy) != !!busy) FM_LOG(CanvasHost_Busy, host, !!busy, 0);
    WRITE(live_busy, !!busy);
    if (!busy) x70_dialog_live_cancel(host);
    redraw();
    return 0;
}
int x70_canvas_host_notice(const struct x70_canvas_live_host *host, const char *text)
{
    return x70_canvas_host_notice_style(host, text, X70_DIALOG_WARNING);
}
int x70_canvas_host_notice_style(const struct x70_canvas_live_host *host, const char *text,
                                enum x70_dialog_notice_style style)
{
    if (!visible(host)) return -1;
    return x70_dialog_live_message_style(host, text, style) ? 0 : -1;
}
int x70_canvas_host_draw_notice(const struct x70_canvas_live_host *host)
{
    return visible(host) ? x70_dialog_live_draw(host) : 0;
}
static int perform(struct x70_host_action action)
{
    if (action.kind == X70_HOST_STAY) return 0;
    if (action.kind == X70_HOST_GOTO) return x70_canvas_host_goto_row(READ(live_host), action.screen, action.row);
    if (action.kind == X70_HOST_CLOSE) return x70_canvas_host_close(READ(live_host));
    return -1;
}
int x70_canvas_host_choice_selected(const struct x70_canvas_live_host *host, int value)
{
    struct x70_host_event event;
    if (!visible(host) || READ(live_busy)) return -1;
    event = (struct x70_host_event){host->user, READ(live_screen)->id,
        READ(live_row), READ(live_row), 1, X70_MENU_KEY_PRESS, value};
    return host->callbacks.choice_selected ? perform(FM_LOG_ACTION(host, host->callbacks.choice_selected, Callback_Choice, event.value, 1, host->callbacks.choice_selected(&event))) : 0;
}
static void host_key(unsigned int key, unsigned int phase)
{
    const struct x70_canvas_live_host *host = READ(live_host);
    const struct x70_canvas_screen *screen = READ(live_screen);
    const struct x70_canvas_popup *popup = screen->popup;
    struct x70_host_event event = {host->user, screen->id, READ(live_row),
        READ(live_row), key, phase, -1};
    struct x70_host_action (*callback)(const struct x70_host_event *) = 0;
    if (!x70_canvas_host_ready(host)) return;
    if (key >= 2 && key <= 5 && screen->focus) {
        const struct x70_canvas *slot = &host->slots[screen->focus - 1];
        if (slot->input) FM_LOG_INT(slot, slot->input, Callback_Input, (key | (phase << 16)), 1, slot->input(key, phase, slot->user));
        return; /* focused directions cannot escape to live view */
    }
    if (popup) {
        if (READ(popup_entered) != 1) return;
        if (key >= 2 && key <= 5) {
            int index = FM_LOG_INT(popup, popup->move, Callback_PopupMove, (key | (phase << 16)), 1, popup->move(key, phase, popup->user));
            if (index >= 0) {
                event.row = index; WRITE(live_row, index);
                event.value = index; callback = host->callbacks.highlight_changed;
                redraw();
            }
        } else if (phase == X70_MENU_KEY_PRESS && key == 1) {
            int index = FM_LOG_INT(popup, popup->accept, Callback_PopupAccept, 0, 1, popup->accept(popup->user));
            if (index != -2) { WRITE(popup_entered, 2); event.value = index; callback = host->callbacks.choice_selected; }
        } else if (phase == X70_MENU_KEY_PRESS && key == 9) {
            cancel_popup(); callback = host->callbacks.back;
        }
    } else if ((key == 4 || key == 5) && screen->inline_choice) {
        if (!rows_for(host, screen)) return;
        int index = FM_LOG_INT(host, screen->inline_choice, Callback_Choice, event.row, 1, screen->inline_choice(event.row, key, phase, host->user));
        if (index >= 0) { event.value = index; callback = host->callbacks.choice_selected; }
    } else if (key == 2 || key == 3) {
        unsigned int rows = rows_for(host, screen);
        if (key == 2 && event.row) --event.row;
        else if (key == 2 && rows && (screen->flags & X70_CANVAS_SCREEN_WRAP)) event.row = rows - 1;
        if (key == 3 && event.row + 1 < rows) ++event.row;
        else if (key == 3 && rows && (screen->flags & X70_CANVAS_SCREEN_WRAP)) event.row = 0;
        if (event.row == event.previous_row) return;
        WRITE(live_row, event.row); callback = host->callbacks.highlight_changed;
        redraw();
    } else if (phase == X70_MENU_KEY_PRESS) {
        if ((key == 1 || key == 5) && (screen->focus || rows_for(host, screen))) callback = host->callbacks.activate;
        if (key == 9 || key == 4) callback = host->callbacks.back;
    }
    if (callback) perform(FM_LOG_ACTION(host, callback, Callback_Event, event.key, 1, callback(&event)));
}
/* Private overlay extension. -2: ordinary overlay routing; 0: bypass it and
 * pass unchanged to stock; 1: owned. Packet rewrite runs BEFORE this call. */
int x70_canvas_overlay_read(unsigned int key, unsigned int phase)
{
    struct host_stream *stream = 0, *free_stream = 0;
    unsigned int i;
    int raw_owned = 0;
    int active = visible(READ(live_host));
    for (i = 0; i < 32; ++i) {
        if (READ(streams[i].active)) {
            if (READ(streams[i].key) == key) stream = &streams[i];
        } else if (!free_stream) free_stream = &streams[i];
    }
    if (stream) {
        if (phase == X70_MENU_KEY_RELEASE) WRITE(stream->active, 0);
        else if (phase == X70_MENU_KEY_REPEAT && active && !READ(live_busy) &&
                 !READ(live_host)->raw_input &&
                 READ(stream->epoch) == READ(host_epoch) && key >= 2 && key <= 5) host_key(key, phase);
        return 1;
    }
    if (READ(excess_streams)) {
        if (phase == X70_MENU_KEY_PRESS) WRITE(excess_streams, READ(excess_streams) + 1);
        if (phase == X70_MENU_KEY_RELEASE) WRITE(excess_streams, READ(excess_streams) - 1);
        return 1;
    }
    if (active && !READ(live_busy) && READ(live_host)->raw_input) {
        const struct x70_canvas_live_host *host = READ(live_host);
        if (FM_LOG_INT(host, host->raw_input, Callback_Input, (key | (phase << 16)), 1,
                        host->raw_input(key, phase, host->user)) == -1) return 0;
        raw_owned = 1;
        redraw();
    }
    /* Busy owns scanner inputs even before the entry close finishes.
     * Their held streams must survive a busy clear at that boundary. */
    if (!active && !(READ(live_host) && READ(live_busy))) return -2;
    if (!raw_owned && !READ(live_busy) && key != 1 && key != 9 && (key < 2 || key > 5)) return 0;
    if (phase == X70_MENU_KEY_RELEASE) return 1;
    if (free_stream) {
        WRITE(free_stream->key, key);
        WRITE(free_stream->epoch, READ(live_busy) || phase != X70_MENU_KEY_PRESS ? 0 : READ(host_epoch));
        WRITE(free_stream->active, 1);
    } else {
        WRITE(excess_streams, 1); WRITE(host_status, READ(host_status) | X70_CANVAS_HOST_STREAM_OVERFLOW);
        return 1;
    }
    if (!raw_owned && !READ(live_busy) && phase == X70_MENU_KEY_PRESS) host_key(key, phase);
    return 1;
}
