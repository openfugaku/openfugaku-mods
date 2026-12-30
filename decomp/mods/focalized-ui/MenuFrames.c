/* The frame screen over stock's playback display: it shows the frame stock
 * shows, steps stock to the frame the user browses to, protects or erases
 * the frame OK acts on, and asks before erasing the marked frames. */
#include "MenuStack.h"

#include "Confirmation.h"
#include "assets.h"
#include "focal_components.h"
#include "focal_gesture.h"
#include "fm_focal_host.h"
#include "focal_transition.h"
#include "focal_ui.h"
#include "fm_menu_declare.h"
#include "frames.h"
#include "menu_frames.h"
#include "menu_observation.h"
#include "menu_rows.h"
#include "x70_action_resources.h"
#include <string.h>

#define FRAMES_MARK FOCAL_ID("mark")
#define FRAMES_LEGEND FOCAL_ID("legend")

/* ---- The selector's state ---------------------------------------------- */

void Focalized_Frames_format(char *out, unsigned int capacity, const char *format,
                         unsigned int count)
{
    unsigned int at = 0;
    if (!capacity) return;
    for (const char *c = format; *c && at + 1u < capacity; ++c) {
        if (c[0] == '%' && c[1] == 'u') {
            char digits[10];
            unsigned int n = 0, value = count;
            do { digits[n++] = (char)('0' + value % 10u); value /= 10u; }
            while (value && n < sizeof digits);
            while (n && at + 1u < capacity) out[at++] = digits[--n];
            ++c;
        } else out[at++] = *c;
    }
    out[at] = '\0';
}

static int marked(const struct Focalized_FramesState *state, unsigned int index)
{
    return state->marks && index < FOCALIZED_FRAME_MARKS &&
        (state->marks[index >> 3] >> (index & 7u)) & 1u;
}

static void toggle(struct Focalized_FramesState *state, unsigned int index)
{
    if (state->marks && index < FOCALIZED_FRAME_MARKS)
        state->marks[index >> 3] ^= (unsigned char)(1u << (index & 7u));
}

unsigned int Focalized_FramesState_marked(const struct Focalized_FramesState *state)
{
    unsigned int count = 0;
    if (!state || !state->marks) return 0;
    for (unsigned int i = 0; i < FOCALIZED_FRAME_MARK_BYTES; ++i)
        for (unsigned int bits = state->marks[i]; bits; bits &= bits - 1u) ++count;
    return count;
}

static int last_marked(const struct Focalized_FramesState *state, unsigned int count)
{
    for (unsigned int index = count < FOCALIZED_FRAME_MARKS ? count : FOCALIZED_FRAME_MARKS;
         index--;) {
        if (marked(state, index)) return (int)index;
    }
    return -1;
}

void Focalized_FramesState_open(struct Focalized_FramesState *state,
                             const struct Focalized_Frames *frames,
                             unsigned char *marks,
                             const struct Focalized_FramesDelegate *delegate, void *context)
{
    memset(state, 0, sizeof *state);
    state->marks = marks;
    if (marks) memset(marks, 0, FOCALIZED_FRAME_MARK_BYTES);
    state->frames = frames;
    state->delegate = delegate;
    state->context = context;
    state->phase = frames ? FOCALIZED_FRAMES_BROWSING : FOCALIZED_FRAMES_CLOSED;
    state->target = -1;
    state->protect_index = -1;
    state->erase_index = -1;
}

/* Input is judged against the playback the last step followed. */
void Focalized_FramesState_key(struct Focalized_FramesState *state,
                            const struct Focal_Event *event)
{
    const struct Focalized_PlaybackFrames *shown = &state->shown;
    if (state->phase != FOCALIZED_FRAMES_BROWSING || !shown->count) return;
    switch (event->kind) {
    case FOCAL_MOVE:
        if (event->direction == FOCAL_LEFT || event->direction == FOCAL_RIGHT) {
            const unsigned int current = state->target >= 0 ?
                (unsigned int)state->target : shown->index;
            state->target = (int)((current + (event->direction == FOCAL_LEFT ?
                shown->count - 1u : 1u)) % shown->count);
        }
        break;
    case FOCAL_ACTIVATE:
        if (state->target >= 0 && (unsigned int)state->target != shown->index) break;
        if (state->frames->mode == FOCALIZED_FRAMES_PROTECT) {
            if (shown->busy) break;
            state->protect_index = (int)shown->index;
            state->protect_value = (unsigned char)!shown->protected_frame;
            state->protect_pending = 1;
            state->protect_advanced = 0;
            state->target = (int)shown->index;
        } else if (!shown->protected_frame) {
            toggle(state, shown->index);
        }
        break;
    case FOCAL_BACK:
        if (state->frames->mode == FOCALIZED_FRAMES_ERASE &&
            Focalized_FramesState_marked(state)) {
            state->pending = FOCALIZED_FRAMES_CONFIRM;
        } else {
            state->phase = FOCALIZED_FRAMES_CLOSED;
            state->pending = FOCALIZED_FRAMES_LEAVE;
        }
        break;
    default:
        break;
    }
}

enum Focalized_FramesEvent Focalized_FramesState_step(
    struct Focalized_FramesState *state, const struct Focalized_PlaybackFrames *shown,
    unsigned int *index)
{
    *index = shown->index;
    if (!state || !state->frames) return FOCALIZED_FRAMES_NONE;
    state->shown = *shown;
    if (state->pending != FOCALIZED_FRAMES_NONE) {
        const enum Focalized_FramesEvent pending = state->pending;
        state->pending = FOCALIZED_FRAMES_NONE;
        return pending;
    }
    if (!shown->count) {
        state->phase = FOCALIZED_FRAMES_CLOSED;
        return FOCALIZED_FRAMES_LEAVE;
    }
    if (state->phase == FOCALIZED_FRAMES_CLOSED) return FOCALIZED_FRAMES_NONE;

    if (state->protect_pending) {
        if (shown->index != (unsigned int)state->protect_index)
            state->protect_advanced = 1;
        if (shown->index == (unsigned int)state->protect_index &&
            shown->protected_frame == state->protect_value && !shown->busy &&
            (state->protect_advanced || shown->count == 1u)) {
            state->protect_pending = 0;
            state->protect_advanced = 0;
        } else if (shown->index == (unsigned int)state->protect_index && !shown->busy &&
                   shown->protected_frame != state->protect_value) {
            *index = (unsigned int)state->protect_index;
            return state->protect_value ? FOCALIZED_FRAMES_MARKED : FOCALIZED_FRAMES_UNMARKED;
        } else {
            *index = (unsigned int)state->protect_index;
            return FOCALIZED_FRAMES_NONE;
        }
    }

    if (state->phase == FOCALIZED_FRAMES_ERASING) {
        if (state->erase_pending && shown->count < state->previous_count) {
            toggle(state, (unsigned int)state->erase_index);
            state->erase_pending = 0;
            state->target = -1;
            state->previous_count = shown->count;
        }
        if (!state->erase_pending) {
            const int target = last_marked(state, shown->count);
            if (target < 0) {
                state->phase = FOCALIZED_FRAMES_CLOSED;
                return FOCALIZED_FRAMES_LEAVE;
            }
            state->erase_index = target;
            state->previous_count = shown->count;
            state->erase_pending = 1;
            state->target = target;
        }
        *index = (unsigned int)state->erase_index;
        if ((unsigned int)state->erase_index == shown->index && !shown->busy)
            return FOCALIZED_FRAMES_MARKED;
        return FOCALIZED_FRAMES_NONE;
    }

    if (state->target >= 0 && (unsigned int)state->target >= shown->count)
        state->target = -1;
    if (state->target >= 0 && (unsigned int)state->target == shown->index)
        state->target = -1;
    *index = state->target >= 0 ? (unsigned int)state->target : shown->index;
    return FOCALIZED_FRAMES_NONE;
}

/* Delivers `event` from the step that produced it. A moved or marked event
 * waits while stock is busy. */
static void deliver(struct Focalized_FramesState *state, enum Focalized_FramesEvent event,
                    unsigned int index)
{
    const struct Focalized_FramesDelegate *delegate = state->delegate;
    if (!delegate) return;
    if (event == FOCALIZED_FRAMES_CONFIRM) {
        if (delegate->confirm) delegate->confirm(state->context);
    } else if (event == FOCALIZED_FRAMES_LEAVE) {
        if (delegate->leave) delegate->leave(state->context);
    } else if (!state->shown.busy) {
        if (index != state->shown.index) {
            if (delegate->moved) delegate->moved(state->context, index);
        } else if ((event == FOCALIZED_FRAMES_MARKED || event == FOCALIZED_FRAMES_UNMARKED) &&
                   delegate->marked) {
            delegate->marked(state->context, index, event == FOCALIZED_FRAMES_MARKED);
        }
    }
}

int Focalized_menuFramesFollow(struct Focalized_FramesState *state)
{
    struct Focalized_PlaybackFrames shown = {0};
    unsigned int index = 0;
    enum Focalized_FramesEvent event;
    if (!state || !state->frames) return 0;
    const struct Focalized_PlaybackFrames previous = state->shown;
    const enum Focalized_FramesPhase phase = state->phase;
    const int target = state->target;
    const int protect_pending = state->protect_pending;
    const int erase_pending = state->erase_pending;
    const unsigned int marked = Focalized_FramesState_marked(state);
    if (!Focalized_menuFramesRead(&shown)) {
        state->phase = FOCALIZED_FRAMES_CLOSED;
        state->pending = FOCALIZED_FRAMES_NONE;
        event = FOCALIZED_FRAMES_LEAVE;
    } else {
        if (state->protect_pending && shown.busy)
            (void)Focalized_menuFramesProgress();
        event = Focalized_FramesState_step(state, &shown, &index);
    }
    if (memcmp(&previous, &state->shown, sizeof previous) || phase != state->phase ||
        target != state->target || protect_pending != state->protect_pending ||
        erase_pending != state->erase_pending || marked != Focalized_FramesState_marked(state))
        Focal_invalidateCurrent();
    deliver(state, event, index);
    return state->phase != FOCALIZED_FRAMES_CLOSED && Focalized_FramesState_working(state);
}

int Focalized_FramesState_working(const struct Focalized_FramesState *state)
{
    return state->shown.busy || state->phase == FOCALIZED_FRAMES_ERASING ||
        state->protect_pending ||
        (state->target >= 0 && (unsigned int)state->target != state->shown.index);
}

void Focalized_FramesState_question(const struct Focalized_FramesState *state,
                                 struct Focal_Confirmation *out)
{
    const struct Focalized_Frames *frames = state->frames;
    struct Focalized_MenuItem title = {.label = frames->question_title};
    const unsigned int count = Focalized_FramesState_marked(state);
    memset(out, 0, sizeof *out);
    Focalized_menuRowLabel(&out->title, &title);
    Focalized_Frames_format(out->lines[0].utf8, sizeof out->lines[0].utf8,
                        count == 1u ? frames->question_one : frames->question_marked,
                        count);
    out->line_count = 1;
    Focalized_menuTextSet(&out->accept, x70_action_resource_caption(frames->accept, 0));
    Focalized_menuTextSet(&out->cancel, x70_action_resource_caption(frames->cancel, 0));
}

void Focalized_FramesState_eraseMarked(struct Focalized_FramesState *state)
{
    if (!state || !state->frames || !Focalized_FramesState_marked(state)) return;
    state->phase = FOCALIZED_FRAMES_ERASING;
    state->target = -1;
    state->erase_pending = 0;
    state->previous_count = state->shown.count;
}

void Focalized_FramesState_props(const struct Focalized_FramesState *state,
                              struct Focalized_FramesView *view)
{
    const struct Focalized_Frames *frames = state->frames;
    const struct Focalized_PlaybackFrames *shown = &state->shown;
    const unsigned int count = frames->mode == FOCALIZED_FRAMES_ERASE ?
        Focalized_FramesState_marked(state) : 0;
    struct Focalized_MenuItem title = {.label = frames->title};
    Focalized_menuRowLabel(&view->title, &title);
    if (frames->title_suffix && *frames->title_suffix) {
        struct Focalized_MenuItem suffix = {.label_text = frames->title_suffix};
        struct Focal_Row row;
        unsigned int at = (unsigned int)strlen(view->title.label.utf8);
        Focalized_menuRowLabel(&row, &suffix);
        for (const char *c = row.label.utf8; *c && at + 2u < sizeof view->title.label.utf8;
             ++c) {
            if (c == row.label.utf8) view->title.label.utf8[at++] = ' ';
            view->title.label.utf8[at++] = *c;
        }
        view->title.label.utf8[at] = 0;
    }
    if (shown->count) {
        unsigned int at;
        Focalized_Frames_format(view->title.value.utf8, sizeof view->title.value.utf8,
                            "%u/", shown->index + 1u);
        at = (unsigned int)strlen(view->title.value.utf8);
        Focalized_Frames_format(view->title.value.utf8 + at,
                            sizeof view->title.value.utf8 - at, "%u", shown->count);
    }
    view->frames = frames;
    view->protected_frame = shown->protected_frame;
    view->mark = frames->mode != FOCALIZED_FRAMES_ERASE || shown->protected_frame ?
        FOCALIZED_FRAME_MARK_NONE :
        marked(state, shown->index) ? FOCALIZED_FRAME_MARK_SET : FOCALIZED_FRAME_MARK_OPEN;
    view->ok = frames->mode == FOCALIZED_FRAMES_PROTECT && shown->protected_frame ?
        frames->ok_protected : frames->ok;
    view->back = !count ? frames->back : count == 1u ? frames->back_one : frames->back_marked;
    view->marked = count;
    view->working = (unsigned char)Focalized_FramesState_working(state);
}

/* ---- The screen -------------------------------------------------------- */

static void back_tapped(void *context)
{
    (void)context;
    Focalized_MenuStack_requestBack();
}

/* `format` with its %u replaced by `count`, in this pass's text memory. */
static const char *formatted(const char *format, unsigned int count)
{
    unsigned int capacity = (unsigned int)strlen(format) + 11u;
    char *out = Focal_layoutText(capacity);
    if (!out) return format;
    Focalized_Frames_format(out, capacity, format, count);
    return out;
}

static void mark(unsigned char accent_kind,
                 const struct Focalized_FramesView *view)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_FramesStyle *style = &theme->frames;
    const int set = view->mark == FOCALIZED_FRAME_MARK_SET;
    const Clay_Color accent = Focal_Theme_accent(theme, accent_kind);
    CLAY(FRAMES_MARK, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(style->mark_size),
                              CLAY_SIZING_FIXED(style->mark_size)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                      .y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.offset = {-(float)style->mark_inset_right,
                                (float)(theme->title_height + style->mark_top)},
                     .attachPoints = {.element = CLAY_ATTACH_POINT_RIGHT_TOP,
                                      .parent = CLAY_ATTACH_POINT_RIGHT_TOP},
                     .attachTo = CLAY_ATTACH_TO_PARENT},
        .backgroundColor = set ? accent : (Clay_Color){0},
        .cornerRadius = CLAY_CORNER_RADIUS(style->mark_size / 2u),
        .border = {.color = style->ring,
                   .width = CLAY_BORDER_ALL(style->mark_ring_width)},
        .interactive = true,
    }) {
        if (set) FOCAL_CHECKMARK(.text_size = style->check_text_size,
                                 .accent = accent_kind,
                                 .tone = FOCAL_CHECKMARK_CONTRAST);
    }
}

static void badge(const struct Focalized_FramesView *view)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_FramesStyle *style = &theme->frames;
    const struct Focalized_MenuItem item = {.label = view->frames->badge};
    struct Focal_Row row;
    Focalized_menuRowLabel(&row, &item);
    struct Focal_TitleIcon icon = Focalized_TitleIcon_resolve(&row);
    char *glyph = Focal_layoutText(sizeof icon.text);
    CLAY(FOCAL_ID("focalized-ui-frames-badge"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(style->badge_size),
                              CLAY_SIZING_FIXED(style->badge_size)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                      .y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.offset = {(float)style->badge_left,
                                (float)(theme->title_height + style->badge_top)},
                     .attachTo = CLAY_ATTACH_TO_PARENT},
        .backgroundColor = style->badge_background,
        .cornerRadius = CLAY_CORNER_RADIUS(style->badge_radius),
    }) {
        if (icon.glyph && glyph) {
            memcpy(glyph, icon.text, sizeof icon.text);
            CLAY_TEXT(((Clay_String){.chars = glyph,
                                    .length = (int32_t)strlen(glyph)}),
                      CLAY_TEXT_CONFIG({.fontSize = style->badge_icon_size,
                                        .textColor = style->badge_icon,
                                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
        } else if (icon.vector) {
            CLAY(FOCAL_ID("focalized-ui-frames-badge-vector"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(style->badge_icon_size),
                                      CLAY_SIZING_FIXED(style->badge_icon_size)}},
                .backgroundColor = style->badge_icon,
                .image = {.imageData = (void *)(uintptr_t)icon.vector},
            }) {}
        }
    }
}

static void footer_selected(void *context, unsigned int index)
{
    (void)context;
    struct Focal_Event event = {.kind = index ? FOCAL_BACK : FOCAL_ACTIVATE,
                                     .time_ms = Focal_nowMs()};
    (void)Focal_dispatchCurrent(&event);
}
static const struct Focal_KeyActionRowDelegate footer_delegate = {.selected = footer_selected};

void Focalized_drawFrames(const struct Focalized_FramesView *view, unsigned char accent_kind,
                           Focal_GestureAction mark_tapped, void *context)
{
    FOCAL_COMPONENT(FramesChrome) {
        const struct Focal_Theme *theme = Focal_theme();
        struct Focal_FooterHint hints[2] = {view->ok, view->back};
        if (hints[1].text && view->marked) hints[1].text = formatted(hints[1].text, view->marked);
        CLAY(FOCAL_ID("focalized-ui-frames-title"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->title_height)},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = theme->live_title_background,
        }) {
            FOCAL_FULL_PAGE_TITLE(.title = &view->title,
                                  .appearance = FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE);
        }
        FOCAL_BACK_BUTTON(.on_back = back_tapped);
        if (view->protected_frame) badge(view);
        else if (view->mark != FOCALIZED_FRAME_MARK_NONE) {
            mark(accent_kind, view);
            Focal_Gesture_attach(FRAMES_MARK.id, FOCAL_GESTURE_TAP, 0, mark_tapped, context);
        }
        CLAY(FRAMES_LEGEND, {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}
        }) {}
        FOCAL_KEY_ACTION_ROW(
            .hints = hints, .count = 2, .placement = FOCAL_KEY_ACTION_BAR,
            .anchor = FRAMES_LEGEND.id, .delegate = &footer_delegate,
        );
    }
}

/* ---- The view ---------------------------------------------------------- */

struct menu_frames {
    struct Focalized_FramesState selector;
    struct Focalized_FramesView view;
    const struct Focalized_Frames *frames;
    struct Focal_Confirmation question;
    struct Focal_FocusRequest confirm_focus;
    unsigned char marks[FOCALIZED_FRAME_MARK_BYTES];
    FM_MenuId row;
    unsigned int confirmed;
    unsigned char opened, confirming, confirm_visible;
};

static void frames_moved(void *context, unsigned int index)
{
    const struct menu_frames *state = context;
    const struct Focalized_PlaybackFrames *shown = &state->selector.shown;
    Focalized_menuFramesMove(index, shown->index, shown->count);
}

static void frames_marked(void *context, unsigned int index, int marked)
{
    const struct menu_frames *state = context;
    (void)index;
    Focalized_menuFramesMark(state->frames, marked);
}

static void frames_confirm(void *context)
{
    struct menu_frames *state = context;
    Focalized_FramesState_question(&state->selector, &state->question);
    state->confirming = state->confirm_visible = 1;
    state->confirmed = state->confirm_focus.index = 1;
    ++state->confirm_focus.serial;
    Focal_waitForLayout();
}

/* As stock's frame screens, it leaves for the playback display. */
static void frames_leave(void *context)
{
    (void)context;
    Focal_invalidateCurrent();
    Focalized_MenuStack_requestClose();
}

static const struct Focalized_FramesDelegate frames_delegate = {
    .moved = frames_moved, .marked = frames_marked,
    .confirm = frames_confirm, .leave = frames_leave,
};

static int follow(void *record)
{
    struct menu_frames *state = record;
    const int open = Focalized_menuFramesFollow(&state->selector);
    if (open)
        Focal_work(state, FM_FOCAL_CHANGE_STOCK, follow);
    return open;
}

static void answered(void *context, int accepted, int dismissed)
{
    struct menu_frames *state = context;
    (void)dismissed;
    state->confirming = 0;
    if (accepted) {
        Focalized_FramesState_eraseMarked(&state->selector);
        Focal_work(state, FM_FOCAL_CHANGE_STOCK, follow);
    }
    Focal_invalidateCurrent();
}

static void confirmed_focus(void *context, unsigned int index)
{
    struct menu_frames *state = context;
    state->confirmed = index;
    /* The list moves its highlight without another render of this view. */
    Focalized_MenuObservation_question((int)state->confirm_visible, (int)index);
}

static void confirmation_moved_out(void *context)
{
    struct menu_frames *state = context;
    state->confirm_visible = 0;
    Focal_invalidateCurrent();
}

static const struct Focal_ConfirmationDelegate confirmation_delegate = {
    .focused = confirmed_focus, .answered = answered, .moved_out = confirmation_moved_out,
};

static int respond(void *context, uint16_t layer, const struct Focal_Event *event)
{
    struct menu_frames *state = context;
    (void)layer;
    if (state->confirm_visible) return 0;
    if (event->kind == FOCAL_MOVE || event->kind == FOCAL_ACTIVATE ||
        event->kind == FOCAL_BACK) {
        Focalized_FramesState_key(&state->selector, event);
        follow(state);
    }
    /* The screen covers playback: no key it does not interpret is stock's. */
    return 1;
}

static int mark_tap(void *context, const struct Focal_Gesture *gesture)
{
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) {
        const struct Focal_Event event = {.kind = FOCAL_ACTIVATE, .time_ms = gesture->time_ms};
        (void)respond(context, FOCAL_LAYER_NONE, &event);
    }
    return 1;
}

/* As in Photos: a swipe to the left shows the next frame. */
static int pan(void *context, const struct Focal_Gesture *gesture)
{
    if (gesture->phase == FOCAL_GESTURE_SHOULD_BEGIN) return Focal_TransitionPan_begins(gesture);
    if (gesture->phase != FOCAL_GESTURE_ENDED) return 1;
    struct Focal_Event event = {.kind = FOCAL_MOVE, .time_ms = gesture->time_ms};
    if (gesture->swipe == 1u + FOCAL_LEFT) event.direction = FOCAL_RIGHT;
    else if (gesture->swipe == 1u + FOCAL_RIGHT) event.direction = FOCAL_LEFT;
    else return 1;
    return respond(context, FOCAL_LAYER_NONE, &event);
}

void MenuFrames(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(MenuFrames) {
        struct menu_frames *state = FOCAL_STATE(struct menu_frames);
        if (!state || !view) return;
        if (!state->opened) {
            struct Focalized_PlaybackFrames shown = {0};
            state->opened = 1;
            state->row = view->id;
            if (!Focalized_menuFrames(view->id, &state->frames)) {
                Focalized_MenuStack_requestBack();
                return;
            }
            Focalized_FramesState_open(&state->selector, state->frames, state->marks,
                                       &frames_delegate, state);
            if (!Focalized_menuFramesRead(&shown)) {
                Focalized_MenuStack_requestBack();
                return;
            }
            state->selector.shown = shown;
            Focal_work(state, FM_FOCAL_CHANGE_STOCK, follow);
        }
        if (!state->frames) return;
        Focalized_FramesState_props(&state->selector, &state->view);
        const Clay_ElementId screen = {.id = view->id};
        FOCAL_LAYER(screen,
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .interactive = true) {
            Focalized_drawFrames(&state->view, FOCAL_ACCENT_BLUE, mark_tap, state);
        }
        Focal_own(screen.id, respond, 0, 0, state);
        Focal_Gesture_attach(screen.id, FOCAL_GESTURE_PAN, 0, pan, state);
        if (!state->confirm_visible) Focal_focus(screen.id, screen.id);
        if (state->confirm_visible) {
            FOCAL_CONFIRMATION(
                .dialog = &state->question, .delegate = &confirmation_delegate,
                .context = state, .focus = state->confirm_focus,
                .presented = state->confirming, .accent = FOCAL_ACCENT_BLUE,
            );
        }
        Focalized_MenuObservation_frames(1, (int)state->selector.shown.index,
                                         (int)state->selector.shown.count);
        Focalized_MenuObservation_question((int)state->confirm_visible, (int)state->confirmed);
    }
}
FM_MENU_VIEW(MenuFrames);
