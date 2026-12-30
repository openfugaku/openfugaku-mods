/* lib/menu: Live-view overlay lifetime and input routing. */
#include "x70mod.h"
#include "fm_event.h"
#include "internal.h"
#include "x70_menu_body.h"
#include "cards.h"
#include "api.h"
#include "x70_canvas.h"
#include "x70_picker.h"
#include "x70_screen_overlay.h"

extern struct x70_menu_node ui_shooting_menu_node;
#include "menu_roots.h"
#include "fm_event_rows.h"
/* This lib/menu helper has no public header and is not a firmware API entry. */
void x70_menu_foreground_clear_outlines(void);

X70_SHARED unsigned int x70_menu_draws; /* live-overlay visits only */
X70_SHARED void (*x70_menu_footer_layout)(unsigned int resource, int *left, int *right, int *top);

/* Live-view overlay (x70_menu_overlay_open): the item shown while no menu is
 * active, and physical/scanner keys below X70_MENU_KEY_NOTIFICATION_MIN whose releases are due. */
X70_SHARED const struct x70_menu_item *x70_menu_overlay_item;
X70_SHARED unsigned int x70_menu_overlay_swallowed[24];
X70_SHARED unsigned int x70_menu_overlay_flags;
/* Optional canvas prototype: its directions repeat while the initial
 * consumed press continues to own the release. Other overlays keep their
 * original once-per-held-key input behavior. */
/* Weak because the canvas draw-order scope is optional in smaller links. */
extern int x70_canvas_overlay_order_begin(void) __attribute__((weak));
/* Weak because the canvas draw-order scope is optional in smaller links. */
extern void x70_canvas_overlay_order_end(void) __attribute__((weak));
/* Weak because picker scenes are optional in smaller links. */
extern int x70_picker_scene(void) __attribute__((weak));
/* Weak because picker overlay routing is optional in smaller links. */
extern int x70_picker_overlay_repeats(const struct x70_menu_item *) __attribute__((weak));
/* Weak because picker scenes are optional in smaller links. */
extern int x70_picker_tick_suppressed(void) __attribute__((weak));
/* Weak because canvas overlay routing is optional in smaller links. */
extern int x70_canvas_overlay_repeats(const struct x70_menu_item *) __attribute__((weak));
/* No shared header declares this optional canvas input adapter. */
extern int x70_canvas_overlay_read(unsigned int key, unsigned int phase) __attribute__((weak));
/* No shared header declares this optional canvas pass-through adapter. */
extern int x70_canvas_overlay_pass(unsigned int key, unsigned int phase) __attribute__((weak));
/* Internal helper is defined below and is not a firmware API entry. */
int x70_menu_internal_overlay_mount(const struct x70_menu_item *item, unsigned int flags);
/* overlay_draw_grid_resource consumers: MENU TAP records the geometry of
 * the resources it targets; lib/menu-dialog substitutes its frame text and
 * returns -1 when stock should draw. */
/* Weak because MENU TAP is an optional menu-dialog integration. */
extern void x70_menu_tap_grid_resource(int column, int row, unsigned int resource) __attribute__((weak));
/* Weak because menu-dialog resource substitution is optional. */
extern int x70_dialog_resource(int column, int row, unsigned int resource) __attribute__((weak));
/* UILIB-only transaction scope; UI opens/closes through the shared flag. */
static int overlay_rendering_clean;
static unsigned int overlay_saved_scene;
static int overlay_owns_scene;
/* File-local helper is defined below and is not a firmware API entry. */
static int foreground_is_visible(void);
/* Stock's renderer skips its whole shooting-information layer for the
 * selected firmware's film setting (X70 0x19a, X-E2 and X-E2S 0x198). */
#define FILM_PICKER_SETTING X70_MENU_FILM_SETTING
#define RECORD_MENU_SCENE FUJIMOD_SCENE_RECMENU
#define REC_QMENU_SCENE FUJIMOD_SCENE_RECQMENU
#define SETUP_LIST_SCENE FUJIMOD_SCENE_SETUP
/* Weak because the QFN scene return hook is supplied by an optional library. */
extern unsigned int x70_qfn_fn_return_scene(unsigned int scene) __attribute__((weak));
extern void x70_canvas_text_settle(void) __attribute__((weak));
/* Weak because menu-dialog scene resolution is supplied by an optional library. */
extern unsigned int x70_dialog_resolve_scene(unsigned int event) __attribute__((weak));
extern unsigned int FM_TextEntry_nativeScene(unsigned int event) __attribute__((weak));
/* Optional stock keyboard presentation on a native card. */
/* Weak because screen caching is supplied by an optional library. */
extern void x70_screen_cache_begin(void) __attribute__((weak));
/* Weak because screen caching is supplied by an optional library. */
extern void x70_screen_cache_end(void) __attribute__((weak));
X70_SHARED static int (*menu_scene_claims)(unsigned int event);
/* The last menu scene stock drew was claimed: stock's scene stays empty
 * until stock draws it again (x70_menu_takeover_released). */
X70_SHARED static volatile unsigned int scene_withheld;

/* Whether the takeover owner draws `event` in stock's place. */
static int scene_claimed(unsigned int event)
{
    int (*claims)(unsigned int) = READ(menu_scene_claims);
    int claimed = claims && claims(event);
    WRITE(scene_withheld, (unsigned int)claimed);
    return claimed;
}

enum { MENU_SELECTION_TREE_HANDLERS = 8 };
X70_SHARED static const struct x70_menu_selection_tree_handler *selection_tree_handlers[MENU_SELECTION_TREE_HANDLERS];
X70_SHARED static unsigned int selection_tree_handler_count;

int x70_menu_selection_tree_register(const struct x70_menu_selection_tree_handler *handler)
{
    unsigned int i, count = READ(selection_tree_handler_count);
    if (!handler || (!handler->resolve_parent && !handler->before_stock && !handler->after_stock)) return -1;
    for (i = 0; i < count; i++)
        if (READ(selection_tree_handlers[i]) == handler) return 0;
    if (count >= MENU_SELECTION_TREE_HANDLERS) return -1;
    WRITE(selection_tree_handlers[count], handler);
    WRITE(selection_tree_handler_count, count + 1);
    return 0;
}

/* UILIB's list query context is separate from the UI task's live cursor. */
static const struct x70_menu_node *selection_tree_node;
const struct x70_menu_node *x70_menu_list_node(void)
{
    if (selection_tree_node && (dispatch_current_task() & 0xffff) == 0x21)
        return selection_tree_node;
    return READ(menu_cursor.node_0);
}

int x70_menu_in_shooting_menu(void)
{
    const struct x70_menu_node *node = x70_menu_list_node();
    if (!node) return 0;
    return node == &ui_shooting_menu_node || node == READ(ui_shooting_menu_node.parent_14) ||
           (READ(node->parent_14) == &ui_shooting_menu_node &&
            READ(node->index_0) == READ(ui_shooting_menu_node.index_0));
}

static void selection_tree_dispatch(unsigned int event, unsigned int mode)
{
    unsigned int i, count = READ(selection_tree_handler_count);
    const struct x70_menu_node *previous = selection_tree_node;
    selection_tree_node = event < 188 ? READ(menu_tree_roots[event]) : 0;
    int stock_drawn = !scene_claimed(event == 0xad ? REC_QMENU_SCENE : event);
    for (i = 0; i < count; i++) {
        const struct x70_menu_selection_tree_handler *handler = READ(selection_tree_handlers[i]);
        if (handler && handler->before_stock && handler->before_stock(event, mode)) {
            stock_drawn = 0;
            break;
        }
    }
    if (stock_drawn) {
        if (event == 0xad) overlay_draw_four_column_choices();
        else overlay_draw_selection_tree(event, mode);
    }
    for (i = 0; i < count; i++) {
        const struct x70_menu_selection_tree_handler *handler = READ(selection_tree_handlers[i]);
        if (handler && handler->after_stock)
            handler->after_stock(event, mode, stock_drawn);
    }
    selection_tree_node = previous;
}
FM_HOOK_CALL(overlay_render_dispatched_panel_item, overlay_draw_selection_tree, 1,
              selection_tree_dispatch);
/* Every ordinary tree caller needs the same rendered-node query scope.
 * MENU TAP observes these draws through its registered after_stock callback. */
FM_HOOK_CALL(overlay_render_menu_panel_item_with_event_frame, overlay_draw_selection_tree, 1,
              selection_tree_dispatch);
FM_HOOK_CALL(overlay_render_menu_panel_item_with_alternate_frame, overlay_draw_selection_tree, 1,
              selection_tree_dispatch);
FM_HOOK_CALL(overlay_draw_value_list_panel, overlay_draw_selection_tree, 1,
              selection_tree_dispatch);
FM_HOOK_CALL(overlay_draw_button_assignment_preview, overlay_draw_selection_tree, 1,
              selection_tree_dispatch);

/* Q shares selection-tree decorators, with its own stock tile painter.
 * The native controller and the framing pass still run when a UI takes over. */
static void q_choices_dispatch(void) { selection_tree_dispatch(0xad, 0); }
FM_HOOK_CALL(overlay_render_parameter_options_view, overlay_draw_four_column_choices, 1,
              q_choices_dispatch);

/* Stock's selection panel maps known submenu IDs to their tabbed ancestor.
 * Leased card roots are absent from that switch and fall through to SET-UP
 * (0x49). Resolve their actual stock ancestor before drawing its saved report.
 * Nested cards share that ancestor; their own foreground stays native. */
static unsigned int card_parent_event(unsigned int event, unsigned int mode)
{
    const struct x70_menu_node *node;
    unsigned int depth;
    /* Stock popups keep stock's own mapping; only the native roots that
     * cards lease are missing from its switch. */
    if ((mode == 5 || mode == 6) && READ(menu_cursor.active_1368) &&
        x70_menu_page_slot_root(event)) {
        node = READ(menu_cursor.node_0);
        /* The card can already be dismissed by the time UILIB replays its
         * parent pass. The active stock list is then the parent itself. */
        if (!x70_menu_internal_current_page()) {
            unsigned int root = node ? (unsigned int)node->index_0 : 0;
            if (root == 1 || root == 0x37 || root == 0x38 || root == 0x49 || root == 0x82)
                return root;
            return event;
        }
        for (depth = 0; node && depth < 10; ++depth, node = node->parent_14) {
            /* Stop at the tabbed list, not its parent tab rail (root 0).
             * These are the same background lists named by stock's switch
             * in overlay_draw_selection_panel, selection_renderer.c:227. */
            unsigned int root = (unsigned int)node->index_0;
            if (root == 1 || root == 0x37 || root == 0x38 ||
                root == 0x49 || root == 0x82) {
                event = root;
                break;
            }
        }
    }
    return event;
}
static const struct x70_menu_selection_tree_handler card_parent_handler = {
    .resolve_parent = card_parent_event
};
static void selection_parent_init(void)
{
    x70_menu_selection_tree_register(&card_parent_handler);
}
FM_ON(FM_BootSettings, selection_parent_init);

/* Sole owner of the selection-panel BL (X70 1.10 0x19ff154): consumers
 * register a resolve_parent callback instead of patching the same word.
 * This call paints only the background list under a popout, so it runs the
 * resolvers and the row-query scope but not the takeover or the
 * before/after observers: publishing the dimmed background as the drawn
 * list moved MENU TAP's targets and its X100VI tab focus on return. */
void x70_menu_card_parent_tree(unsigned int event, unsigned int mode)
{
    unsigned int i, count = READ(selection_tree_handler_count);
    const struct x70_menu_node *previous = selection_tree_node;
    for (i = 0; i < count; ++i) {
        const struct x70_menu_selection_tree_handler *handler = READ(selection_tree_handlers[i]);
        if (handler && handler->resolve_parent) event = handler->resolve_parent(event, mode);
    }
    selection_tree_node = event < 188 ? READ(menu_tree_roots[event]) : 0;
    /* A UI that owns the menu scene (Focalized UI) also owns this background. */
    if (!scene_claimed(event)) overlay_draw_selection_tree(event, mode);
    selection_tree_node = previous;
}
FM_HOOK_CALL(overlay_draw_selection_panel, overlay_draw_selection_tree, 1,
              x70_menu_card_parent_tree);

int x70_menu_takeover_register(int (*claims)(unsigned int event))
{
    if (!claims || (READ(menu_scene_claims) && READ(menu_scene_claims) != claims))
        return -1;
    WRITE(menu_scene_claims, claims);
    return 0;
}

int x70_menu_takeover_claims(unsigned int event)
{
    int (*claims)(unsigned int) = READ(menu_scene_claims);
    return claims && claims(event);
}

/* Stock replays its current scene once (the 41e9 redraw runs its draw
 * callbacks again), so a menu left open shows on the panel again. */
int x70_menu_takeover_released(void)
{
    if (!__sync_lock_test_and_set(&scene_withheld, 0) || !x70_menu_cursor_active()) return 0;
    playback_post_event_41e9(REDRAW);
    return 1;
}

/* X70 1.10:
 * overlay_event_table at 0x1b43878, row 0x17c, has null header/footer words
 * and draw callback overlay_dispatch_date_category_notice (0x19ef434;
 * category_value_notices.c:720). Its normal branch records
 * menu_cache.last_notice=0x17c, then calls overlay_render_dispatched_panel_item
 * (overlay_ui_task.c:4235) -> overlay_draw_selection_tree (0x19fd238), which
 * draws the SET-UP list. The alternate branches draw title/date notices.
 * last_notice is renderer bookkeeping read by overlay notice renderers, not
 * menu input; see the side-effect catalog. Only this draw word is routed;
 * scenes and callbacks that do other work keep their stock entries. */
static void menu_setup_draw_dispatch(void)
{
    if (scene_claimed(SETUP_LIST_SCENE)) return;
    overlay_dispatch_date_category_notice();
}

/* Repeat-aware hosts schedule their own redraws when selection changes. */
static int overlay_repeats(const struct x70_menu_item *item)
{
    return (x70_canvas_overlay_repeats && x70_canvas_overlay_repeats(item)) ||
           (x70_picker_overlay_repeats && x70_picker_overlay_repeats(item));
}
/* ---- live-view overlay ---- */

/* The overlay item, only while no menu is active: inside a menu the
 * existing item and page routing wins. */
const struct x70_menu_item *x70_menu_internal_overlay_screen(void)
{
    const struct x70_menu_item *item = READ(x70_menu_overlay_item);
    return item && !READ(menu_cursor.active_1368) ? item : 0;
}

/* Permanent overlay presentation, separate from legacy event/card painters.
 * No extra hook word. Optional canvas owns its bounded UILIB cache scope. */
int x70_menu_internal_overlay_draw(void)
{
    const struct x70_menu_item *item = x70_menu_internal_overlay_screen();
    int ordered = 0;
    if (!item) return 0;
    WRITE(x70_menu_draws, READ(x70_menu_draws) + 1);
    if (x70_canvas_overlay_order_begin && x70_canvas_overlay_order_end)
        ordered = x70_canvas_overlay_order_begin();
    FM_LOG_VOID(item, item->draw, Callback_Draw, 0, 0, item->draw(item));
    if (ordered) x70_canvas_overlay_order_end();
    return 1;
}

int x70_menu_overlay_open(const struct x70_menu_item *item)
{
    return x70_menu_overlay_open_flags(item, 0);
}

int x70_menu_overlay_open_flags(const struct x70_menu_item *item, unsigned int flags)
{
    if (x70_menu_internal_overlay_mount(item, flags) != 0) return -1;
    x70_menu_redraw();
    return 0;
}

/* Canvas records its host before rewritten BACK closes the menu, but must
 * not add redraw packets during that stock transition. No new hook word. */
int x70_menu_internal_overlay_mount(const struct x70_menu_item *item, unsigned int flags)
{
    if (!item || !item->draw || (flags & ~X70_MENU_OVERLAY_HIDE_INFO)) return -1;
    if (READ(x70_menu_overlay_item) != item || READ(x70_menu_overlay_flags) != flags)
        FM_LOG(Overlay_Mount, item, flags, 0);
    WRITE(x70_menu_overlay_item, item);
    WRITE(x70_menu_overlay_flags, flags);
    return 0;
}
int x70_menu_internal_overlay_unmount(const struct x70_menu_item *item)
{
    if (READ(x70_menu_overlay_item) != item) return -1;
    if (READ(x70_menu_overlay_item)) FM_LOG(Overlay_Unmount, READ(x70_menu_overlay_item), 0, 0);
    WRITE(x70_menu_overlay_item, (const struct x70_menu_item *)0);
    WRITE(x70_menu_overlay_flags, 0);
    return 0;
}

void x70_menu_overlay_close(void)
{
    if (READ(x70_menu_overlay_item)) FM_LOG(Overlay_Unmount, READ(x70_menu_overlay_item), 0, 0);
    WRITE(x70_menu_overlay_item, (const struct x70_menu_item *)0);
    WRITE(x70_menu_overlay_flags, 0);
    x70_menu_redraw();
}

int x70_menu_overlay_active(void)
{
    return READ(x70_menu_overlay_item) != 0;
}

/* Overlay keys: every physical/scanner code below X70_MENU_KEY_NOTIFICATION_MIN
 * goes to input before the 1-9 menu
 * filter. Returns the packet result, or -2 to continue with menu routing
 * (no overlay, a code it passed on, or a release it did not take). A taken
 * press swallows its repeats and release, also after the overlay closed. */
int x70_menu_internal_overlay_read(struct key_event *packet)
{
    const struct x70_menu_item *item;
    unsigned int key = packet->code, phase = packet->mods & X70_MENU_KEY_PHASE_MASK, word, bit;
    int host_result, taken;
    /* Stock operation notifications (302/304..31a, 7xx..axx, etc.) are
     * separate from physical/scanner keys (including AE/AF-LOCK 211).
     * A busy host must not swallow REC teardown completion. */
    if (key >= X70_MENU_KEY_NOTIFICATION_MIN) return -2;
    host_result = x70_canvas_overlay_read ? x70_canvas_overlay_read(key, phase) : -2;
    if (host_result == 0) return -2; /* unused host key bypasses consumer input */
    if (host_result == 1)
        /* Only menu keys have direction flags to retire here. Host busy also
         * owns arbitrary codes; do not index stock's setting bitset for them. */
        return key <= 9 ? x70_menu_internal_consume_key(key, phase) : 1;
    word = key >> 5; bit = 1u << (key & 31);
    if (x70_canvas_overlay_pass && x70_canvas_overlay_pass(key, phase)) return -2;
    if (READ(x70_menu_overlay_swallowed[word]) & bit) {
        if (phase == X70_MENU_KEY_RELEASE)
            WRITE(x70_menu_overlay_swallowed[word], READ(x70_menu_overlay_swallowed[word]) & ~bit);
        else if (phase == X70_MENU_KEY_REPEAT && key >= 2 && key <= 5 &&
                 (item = x70_menu_internal_overlay_screen()) && overlay_repeats(item)) {
            FM_LOG_INT(item, item->input, Callback_Input, (key | (phase << 16)), 1, item->input(item, key, phase));
        }
        return key <= 9 ? x70_menu_internal_consume_key(key, phase) : 1;
    }
    item = x70_menu_internal_overlay_screen();
    if (!item || phase == X70_MENU_KEY_RELEASE || !item->input) return -2;
    taken = FM_LOG_INT(item, item->input, Callback_Input, (key | (phase << 16)), 1, item->input(item, key, phase));
    if (taken == -1) return -2;
    if (key <= 9 && taken <= X70_MENU_KEY_TO_STOCK(0) && taken >= X70_MENU_KEY_TO_STOCK(63)) {
        /* Hand the key to stock as another code; its repeats and release
         * follow through the shared rewrite (input.c). */
        unsigned int code = (unsigned int)(X70_MENU_KEY_TO_STOCK(0) - taken);
        WRITE(x70_menu_rewrite_code[key], (unsigned char)code);
        WRITE(x70_menu_rewrite_keys, READ(x70_menu_rewrite_keys) | (1u << key));
        packet->code = code;
        return 0;
    }
    WRITE(x70_menu_overlay_swallowed[word], READ(x70_menu_overlay_swallowed[word]) | bit);
    if (!overlay_repeats(item)) x70_menu_redraw();
    return 1;
}

/* Stock's shooting-menu film picker uses scene e3 with report setting 19a.
 * In overlay_render_event, that setting selects the existing branch around
 * the shooting-information layer (X70 19d5aa8 -> 19d67fc). Keep the real
 * cursor, record state and display preference unchanged: only this local
 * render report describes the overlay canvas. */
int x70_menu_overlay_render_report(struct x70_menu_overlay_report *report)
{
    int result = ui_menu_collect_current_report((struct state_info *)report);
    if (report && overlay_rendering_clean) report->setting = FILM_PICKER_SETTING;
    return result;
}

static int hide_shooting_info(void)
{
    return foreground_is_visible() || (x70_menu_internal_overlay_screen() &&
        (READ(x70_menu_overlay_flags)&X70_MENU_OVERLAY_HIDE_INFO));
}

static void footer_hints_scene(unsigned int scene, const struct x70_menu_node *node);
unsigned int x70_menu_overlay_resolve_scene(unsigned int event)
{
    unsigned int resolved = overlay_resolve_event_alias(event), shooting;
    if (x70_qfn_fn_return_scene) resolved = x70_qfn_fn_return_scene(resolved);
    if (x70_canvas_text_settle) x70_canvas_text_settle();
    if (x70_dialog_resolve_scene) resolved = x70_dialog_resolve_scene(resolved);
    if (FM_TextEntry_nativeScene) resolved = FM_TextEntry_nativeScene(resolved);
    /* After every library's handback: a card or its dismissed dialog must not
     * replay the card screen once the menu has closed. */
    shooting = x70_menu_cards_closed_scene(resolved);
    if (shooting != resolved) resolved = overlay_resolve_event_alias(shooting);
    /* Choose before stock tests the scene's alternate-renderer flag. REC
     * normally uses overlay_render_event_view; the picker uses the ordinary
     * renderer and its shooting-information suppression branch. */
    if (hide_shooting_info() && FUJIMOD_SCENE_REC_SHOOTING(resolved)) {
        overlay_saved_scene = resolved;
        overlay_owns_scene = 1;
        return RECORD_MENU_SCENE;
    }
    if (READ(menu_cursor.active_1368) || FUJIMOD_SCENE_REC_SHOOTING(resolved))
        overlay_owns_scene = 0;
    /* The menu node too: the WHITE BALANCE picker opens in the menu's own
     * scene and draws its SET/SHIFT bar without recorded hints. */
    footer_hints_scene(resolved, READ(menu_cursor.node_0));
    return resolved;
}

/* Stock redraw reuses the last rendered scene (g_018d0c98 + 430). Once
 * our canvas closes, restore the live scene it replaced, through stock's
 * ordinary redraw path. This stays in UILIB; the UI task never edits its
 * renderer cache, and a real menu or another stock scene keeps priority. */
unsigned short x70_menu_overlay_redraw_scene(void)
{
    unsigned short scene = overlay_current_event_reset_alias();
    if (x70_dialog_resolve_scene) scene = x70_dialog_resolve_scene(scene);
    if (FM_TextEntry_nativeScene) scene = FM_TextEntry_nativeScene(scene);
    /* Fn restoration belongs to the final resolve gate above. Consuming
     * it here lets the subsequent native alias lookup replace the scene. */
    if (overlay_owns_scene && scene == RECORD_MENU_SCENE &&
        !READ(menu_cursor.active_1368) &&
        !hide_shooting_info()) {
        return overlay_saved_scene;
    }
    return scene;
}

/* A frame drawn right after the menu changes screen can stay unseen: the
 * first scene drawn after a popup's close animation is still composed with
 * the slide's last state (dimmed, no values), and after leaving a card the
 * parent's first frame can leave the card on screen. A still menu has no
 * blink or timer to redraw it. So when a menu renders a different list than
 * its previous render, or a menu's finite animation is switched off, the
 * change is unsettled until a render composed after it has reached the
 * display: a render that starts once a frame has completed since the change,
 * with no menu animation playing and no frame queued (ov48b_updates.busy).
 * Each display completion while unsettled posts one ordinary redraw if no
 * render has started since the last one, at most SETTLE_REDRAWS per change;
 * the first completion after a clean render settles it. One redraw used to
 * follow the next frame, which camera timing could still compose with the
 * slide (RECIPES rebuilt in the collapsed "half" framing after BACK).
 * x70_menu_settle_counters: [0] renders composed before their change settled
 * (under the slide or with a frame queued), [1] redraws posted; the bug
 * report saves both. */
#define SETTLE_REDRAWS 3
/* ov48b_updates.busy: a rendered frame is queued and not yet on the display. */
struct overlay_update_view {
    unsigned char reserved_0000[0x4be0];
    int busy;
};
extern struct overlay_update_view ov48b_updates;

void *x70_menu_retire_handle(void *handle, unsigned int kind)
{
    if (!handle) return 0;
    while (ov48b_updates.busy == 1) dispatch_delay_ticks(3);
    if (kind - 4U < 3)
        ov48b_request_display_update((struct VglibObject *)handle);
    else
        ov48b_request_display_refresh((struct VglibObject *)handle);
    return 0;
}
X70_SHARED static unsigned int completion_dispatches; /* ov48b_dispatch_completion */
X70_SHARED static unsigned int settle_armed, settle_since, settle_clean, settle_posted, settle_outstanding;
X70_SHARED unsigned int x70_menu_settle_counters[2];
static int menu_animation_playing(void);
static void settle_arm(void)
{
    WRITE(settle_since, READ(completion_dispatches));
    WRITE(settle_clean, 0);
    WRITE(settle_posted, 0);
    WRITE(settle_outstanding, 0);
    WRITE(settle_armed, 1);
}
/* One settling redraw, at most SETTLE_REDRAWS per change. */
static void settle_post(void)
{
    if (READ(settle_outstanding) || READ(settle_posted) >= SETTLE_REDRAWS) return;
    WRITE(settle_posted, READ(settle_posted) + 1);
    WRITE(settle_outstanding, 1);
    WRITE(x70_menu_settle_counters[1], READ(x70_menu_settle_counters[1]) + 1);
    playback_post_event_41e9(2);
}
/* A render starts (UILIB task). */
static void settle_render(int changed)
{
    if (changed) settle_arm();
    if (!READ(settle_armed)) return;
    WRITE(settle_outstanding, 0);
    WRITE(settle_clean, READ(completion_dispatches) != READ(settle_since) && !menu_animation_playing() &&
                        !READ(ov48b_updates.busy));
    if (READ(settle_clean)) return;
    WRITE(x70_menu_settle_counters[0], READ(x70_menu_settle_counters[0]) + 1);
    /* No frame in flight: no completion can arrive before this render's
     * own, so this render's (unsettled) frame would stay on screen until
     * then. Ask for the settling redraw now; it follows this frame. */
    if (!READ(ov48b_updates.busy) && !menu_animation_playing()) settle_post();
}
/* A frame reached the display. */
static void settle_completion(void)
{
    if (!READ(settle_armed)) return;
    if (!READ(menu_cursor.active_1368) || READ(settle_clean)) {
        WRITE(settle_armed, 0);
        return;
    }
    if (READ(settle_outstanding)) return;
    if (READ(settle_posted) >= SETTLE_REDRAWS) {
        WRITE(settle_armed, 0);
        return;
    }
    settle_post();
}
static const struct x70_menu_node *last_rendered_node;
/* The list a poll tick last asked to redraw because no render had drawn it
 * (x70_menu_overlay_tick_forces); every render clears it. */
static const struct x70_menu_node *forced_node;
int x70_menu_overlay_render(unsigned int event, int source)
{
    const struct x70_menu_node *node = READ(menu_cursor.active_1368) ? READ(menu_cursor.node_0) : 0;
    int changed = node != READ(last_rendered_node) && node;
    WRITE(last_rendered_node, node);
    settle_render(changed);
    WRITE(forced_node, 0);
    int previous = overlay_rendering_clean, result;
    overlay_rendering_clean = (FUJIMOD_SCENE_REC_SHOOTING(event) || event == RECORD_MENU_SCENE) &&
        hide_shooting_info();
    if (overlay_rendering_clean)
        event = RECORD_MENU_SCENE;
    result = overlay_render_event(event, source);
    overlay_rendering_clean = previous;
    return result;
}

/* Replace the whole picker canvas, whose content is supplied by the late
 * overlay pass. Stock owns scene clearing, visibility and completion; no
 * shooting-information draw calls are individually filtered. */
void x70_menu_overlay_scene(void)
{
    int claimed = scene_claimed(RECORD_MENU_SCENE);
    if (overlay_rendering_clean) {
        if (x70_picker_scene) x70_picker_scene();
    } else if (!claimed) overlay_draw_selected_setting_preview();
}

FM_HOOK_CALL(overlay_prepare_event_view, overlay_resolve_event_alias, 1, x70_menu_overlay_resolve_scene);
FM_HOOK_CALL(overlay_prepare_event_view, overlay_current_event_reset_alias, 1, x70_menu_overlay_redraw_scene);
FM_HOOK_CALL(overlay_prepare_event_view, overlay_current_event_reset_alias, 2, x70_menu_overlay_redraw_scene);
FM_HOOK_CALL(overlay_prepare_event_view, overlay_render_event, 1, x70_menu_overlay_render);
FM_HOOK_CALL(overlay_render_event, ui_menu_collect_current_report, 1, x70_menu_overlay_render_report);
#if X70_MENU_NODE_BYTES == 0x24
FM_HOOK_WORD(FM_EVENT_DRAW_SLOT(RECORD_MENU_SCENE),
              (unsigned int)&x70_menu_overlay_scene,
              (unsigned int)&overlay_draw_selected_setting_preview, FM_PHASE_OVERLAYS);
#else
FM_HOOK_WORD_AT(FM_EVENT_DRAW_SLOT_SOURCE(FUJIMOD_SCENE_RECMENU_SOURCE), FM_EVENT_DRAW_SLOT(RECORD_MENU_SCENE),
                 (unsigned int)&x70_menu_overlay_scene,
                 (unsigned int)&overlay_draw_selected_setting_preview, FM_PHASE_OVERLAYS);
#endif
/* The named setup role keeps the source guard while selecting the target row
 * and the scene ID passed to menu_scene_claims. */
FM_HOOK_WORD_AT(FM_EVENT_DRAW_SLOT_SOURCE(FUJIMOD_SCENE_SETUP_SOURCE), FM_EVENT_DRAW_SLOT(FUJIMOD_SCENE_SETUP),
                 (unsigned int)&menu_setup_draw_dispatch,
                 (unsigned int)&overlay_dispatch_date_category_notice, FM_PHASE_OVERLAYS);

/* The LCD columns the footer hints cover, after x70_menu_footer_layout.
 * Stock keeps a drawn hint on screen through renders that do not draw it
 * again (a cursor move), so the hints of the latest render that drew any
 * stay current: drawing collects them in footer_hints_drawing, and the end
 * of the render's screen overlays publishes a nonempty set. */
struct footer_hints { unsigned int count; int left, right; };
static struct footer_hints footer_hints, footer_hints_drawing;
/* A new scene or menu node (the WHITE BALANCE picker after the SHOOTING
 * MENU) starts without the previous one's hints; it records its own if it
 * draws any. */
static unsigned int footer_scene;
static const struct x70_menu_node *footer_node;
static void footer_hints_scene(unsigned int scene, const struct x70_menu_node *node)
{
    if (scene == footer_scene && node == footer_node) return;
    footer_scene = scene;
    footer_node = node;
    footer_hints.count = 0;
}

/* Passive overlays are independent of the active menu or mounted editor. */
typedef void (*screen_draw_fn)(void);
X70_SHARED static screen_draw_fn screen_overlays[X70_SCREEN_OVERLAYS];
X70_SHARED static screen_draw_fn foreground_overlays[X70_FOREGROUND_OVERLAYS];
X70_SHARED static int (*foreground_visible[X70_FOREGROUND_OVERLAYS])(void);
X70_SHARED static unsigned int screen_features[X70_SCREEN_OVERLAYS], foreground_features[X70_FOREGROUND_OVERLAYS];
static int foreground_is_visible(void)
{
    unsigned int i;
    int (*is_visible)(void);
    for (i = 0; i < X70_FOREGROUND_OVERLAYS; i++) {
        is_visible = READ(foreground_visible[i]);
        if (READ(foreground_overlays[i]) && is_visible && !x70_screen_overlay_hidden(READ(foreground_features[i])) && is_visible()) return 1;
    }
    return 0;
}
static unsigned int foreground_drawing;
int x70_menu_foreground_is_drawing(void){return foreground_drawing!=0;}
int FM_ScreenOverlay_foregroundVisible(void){return foreground_is_visible();}
/* Host scene qualification observes visibility even when no image code calls it. */
X70_TOOL_ENTRY(FM_ScreenOverlay_foregroundVisible);
/* A refused registration is never silent: the count, and the callback and
 * error of the latest refusal, stay readable for bug reports and tests. */
X70_SHARED unsigned int x70_screen_overlay_refusals;
X70_SHARED void (*x70_screen_overlay_refused_draw)(void);
X70_SHARED int x70_screen_overlay_refused_error;
static int refuse_overlay(void (*draw)(void), int error)
{
    WRITE(x70_screen_overlay_refusals, READ(x70_screen_overlay_refusals) + 1);
    WRITE(x70_screen_overlay_refused_draw, draw);
    WRITE(x70_screen_overlay_refused_error, error);
    return error;
}

int x70_screen_overlay_register_foreground_feature(void (*draw)(void), int (*visible)(void), unsigned int feature)
{
    unsigned int i;
    if (!draw || !visible) return refuse_overlay(draw, -22);
    for (i = 0; i < X70_FOREGROUND_OVERLAYS; i++) {
        if (READ(foreground_overlays[i]) == draw) {
            /* Registering the same painter again refreshes its visibility. */
            WRITE(foreground_visible[i], visible);
            return 0;
        }
        if (!READ(foreground_overlays[i])) {
            WRITE(foreground_visible[i], visible);
            WRITE(foreground_features[i], feature);
            WRITE(foreground_overlays[i], draw);
            return 0;
        }
    }
    return refuse_overlay(draw, -28);
}

int x70_screen_overlay_register_feature(void (*draw)(void), unsigned int feature)
{
    unsigned int i;
    if (!draw) return refuse_overlay(draw, -22);
    for (i = 0; i < X70_SCREEN_OVERLAYS; i++) {
        if (READ(screen_overlays[i]) == draw) return 0;
        if (!READ(screen_overlays[i])) {
            WRITE(screen_features[i], feature);
            WRITE(screen_overlays[i], draw);
            return 0;
        }
    }
    return refuse_overlay(draw, -28);
}

static void draw_screen_overlays(void)
{
    unsigned int i, visible = 0;
    screen_draw_fn draw;
    int (*is_visible)(void);
    if(x70_screen_cache_begin)x70_screen_cache_begin();
    for (i = 0; i < X70_FOREGROUND_OVERLAYS; i++) {
        is_visible = READ(foreground_visible[i]);
        if (READ(foreground_overlays[i]) && is_visible && !x70_screen_overlay_hidden(READ(foreground_features[i])) && is_visible())
            visible |= 1u << i;
    }
    if(!visible)
        for (i = 0; i < X70_SCREEN_OVERLAYS && (draw = READ(screen_overlays[i])); i++)
            if (!x70_screen_overlay_hidden(READ(screen_features[i]))) draw();
    if(visible){
        struct menu_palette_cache *cache=(void *)ov48b_palette;
        int reuse=cache->reuse_disabled,ordered=0;
        if(x70_canvas_overlay_order_begin&&x70_canvas_overlay_order_end)ordered=x70_canvas_overlay_order_begin();
        /* Hardware focus outlines compose above OSD images. Retire stock's
         * collected commands through its normal cache/disable pass before
         * the foreground painters add any commands of their own. */
        x70_menu_foreground_clear_outlines();
        cache->reuse_disabled=1;foreground_drawing=1;
        for (i = 0; i < X70_FOREGROUND_OVERLAYS && (draw = READ(foreground_overlays[i])); i++)
            if (visible & (1u << i)) draw();
        foreground_drawing=0;
        if(ordered)x70_canvas_overlay_order_end();
        cache->reuse_disabled=reuse;
    }
    if(x70_screen_cache_end)x70_screen_cache_end();
}

/* Permanent live-host presentation follows stock auxiliary text at the
 * existing overlay-render hook. */
void x70_menu_overlay_aux(void)
{
    overlay_draw_active_aux_text();
    x70_menu_internal_overlay_draw();
    draw_screen_overlays();
    if (footer_hints_drawing.count) footer_hints = footer_hints_drawing;
    footer_hints_drawing.count = 0;
}
FM_HOOK_CALL(overlay_render_event, overlay_draw_active_aux_text, 1, x70_menu_overlay_aux);
#if X70_MENU_NODE_BYTES == 0x24
X70MOD_RECORD(X70MOD_KIND_BL, (unsigned int)&overlay_render_event_view + 0x370, &x70_menu_overlay_aux, 0xeb00097a, "x70_menu_overlay_aux");
#else
FM_HOOK_CALL(overlay_render_event_view, overlay_draw_active_aux_text, 1, x70_menu_overlay_aux);
#endif

/* overlay_poll_tick redraws the current scene when a blink phase or timer
 * changes. While a menu plays a finite stock animation (the choice-confirm
 * blink, then the popup slide), UILIB renders its frames one completion at
 * a time. A redraw queued then renders the scene again and waits in
 * ov48b_queue_completion behind every remaining frame, and the popup's close
 * event waits behind it: about 850 ms of frozen screen after OK.
 * Skip that tick's redraw until the
 * animation has rendered its last frame; a later blink or timer change
 * redraws. Stock keeps the animation enabled after that frame, until the
 * notice it belongs to is cleared, so the gate is the frame count, not
 * ov48b_callback_state.enabled. Repeating animations keep stock's ticks. */
/* Leading fields of ov48b_callback_state (app/ui/render/ov48b_state.h, whose
 * other declarations conflict with this file's narrow stock views). */
struct overlay_animation_view {
    int enabled;
    unsigned int flags;
    unsigned short reserved_08, duration;
    short curve;
    unsigned char reserved_0e[2];
    int mode;
    int repeat;
    unsigned short frame;
};
extern struct overlay_animation_view ov48b_callback_state;
/* ov48b_advance_animation renders frames 0 through duration, then returns 0
 * and queues nothing more. */
static int menu_animation_playing(void)
{
    return READ(menu_cursor.active_1368) && READ(ov48b_callback_state.enabled) &&
        !READ(ov48b_callback_state.repeat) &&
        READ(ov48b_callback_state.frame) <= READ(ov48b_callback_state.duration);
}
void x70_menu_overlay_tick_redraw(int operation)
{
    if (x70_picker_tick_suppressed && x70_picker_tick_suppressed()) return;
    if (menu_animation_playing()) return;
    playback_post_event_41e9(operation);
}
FM_HOOK_CALL(overlay_poll_tick, playback_post_event_41e9, 1, x70_menu_overlay_tick_redraw);

/* Some exits change the menu's list without rendering at all: BACK from a
 * nested stock popup (AF MODE on AF/MF SETTING, menu_return 0x8d_0x5) moves
 * the cursor to the parent and removes the popup's objects, but posts no
 * scene and runs no animation, so neither the render nor the completion
 * check above sees the change. The screen keeps the popup, or the parent
 * dimmed behind it, until a blink phase happens to change. The poll tick
 * (overlay_poll_tick, every 125 ms) runs regardless: when the cursor has
 * ascended to the parent of the last drawn list, it reports one change, so
 * stock's own tick path redraws the scene once (through
 * x70_menu_overlay_tick_redraw's gates). Only ascents within MENU's tabbed
 * lists: forcing other changes repainted under Q's RECIPES dial
 * (recipes/q_tile_dial/base) and TONE CURVE's screen. */
/* Whether node lies under one of MENU's tabbed stock lists (SHOOTING 1,
 * 0x37, 0x38, SET-UP 0x49, 0x82: overlay_draw_selection_panel's background
 * lists), not Q or another screen that uses the menu cursor. */
static int in_tabbed_menu(const struct x70_menu_node *node)
{
    unsigned int depth, root;
    for (depth = 0; node && depth < 10; ++depth, node = node->parent_14) {
        root = (unsigned int)node->index_0;
        if (root == 1 || root == 0x37 || root == 0x38 || root == 0x49 || root == 0x82) return 1;
    }
    return 0;
}

/* 1 when this poll tick must redraw an ascent no render has drawn; the body
 * adapter (lib/menu/stock-calls, x70_menu_body.h) reports it as a timer change
 * of stock's poll tick. */
int x70_menu_overlay_tick_forces(void)
{
    const struct x70_menu_node *node = READ(menu_cursor.active_1368) ? READ(menu_cursor.node_0) : 0;
    const struct x70_menu_node *drawn = READ(last_rendered_node);
    if (node && drawn && drawn->parent_14 == node && node != READ(forced_node) && in_tabbed_menu(node) &&
        !menu_animation_playing() && !(x70_picker_tick_suppressed && x70_picker_tick_suppressed())) {
        WRITE(forced_node, node);
        return 1;
    }
    return 0;
}

/* Each display completion calls the configured animation's callback, which
 * posts the next frame's update event (overlay_notify_resource_draw_completion).
 * A completion still in flight from an earlier render when the animation is
 * configured posts that event too early: the event arrives while the first
 * frame's completion is pending, every later frame then waits in
 * ov48b_queue_completion for the previous one, and UILIB never returns to its
 * queue until the animation ends. A key pressed meanwhile, which in stock
 * cuts the confirm blink short, waits about 900 ms (COLOR NR LOW with OK
 * pressed right after the move). In menus,
 * that earlier completion skips the callback; the first frame's own
 * completion posts the next update, as when nothing was in flight. */
/* Stock 01b35a34 (app/ui/render/animation_configuration.c); the generated
 * API omits it because its decomp is NONMATCHING. */
extern void ov48b_configure_animation(int enabled, unsigned int flags, int axis, unsigned int start,
    short end, unsigned short milliseconds, unsigned short curve, int mode, int repeat,
    unsigned short clip_x, unsigned short clip_y, unsigned short clip_width, unsigned short clip_height,
    void (*completion)(int), void (*callback)(void));
/* The completion is dispatched outside the UI task, so the configuring task
 * cannot read busy and mark "the next dispatch" as one step. Dispatches are
 * numbered instead (never 0). The configuring task reads the count before
 * busy: if busy is still 1, the completion it saw queued is dispatch
 * count + 1, whether or not that dispatch runs before the number is
 * published. A dispatch that misses the published number runs its callback,
 * as stock does; no later dispatch matches it, so the first frame's own
 * completion is never skipped. Each variable has one writer. */
X70_SHARED static unsigned int stale_completion;      /* the configuring task; 0: none */
static unsigned int next_dispatch(unsigned int count)
{
    return count + 1 ? count + 1 : 1;
}
static inline void memory_barrier(void)
{
    __asm__ volatile("dmb" ::: "memory");
}
void x70_menu_overlay_configure_animation(int enabled, unsigned int flags, int axis, unsigned int start,
    short end, unsigned short milliseconds, unsigned short curve, int mode, int repeat,
    unsigned short clip_x, unsigned short clip_y, unsigned short clip_width, unsigned short clip_height,
    void (*completion)(int), void (*callback)(void))
{
    unsigned int seen = READ(completion_dispatches);
    unsigned int stale = 0;
    int finished = !enabled && READ(menu_cursor.active_1368) &&
        READ(ov48b_callback_state.enabled) && !READ(ov48b_callback_state.repeat);
    memory_barrier();
    if (enabled && !repeat && READ(menu_cursor.active_1368) && READ(ov48b_updates.busy) == 1)
        stale = next_dispatch(seen);
    WRITE(stale_completion, stale);
    memory_barrier();
    ov48b_configure_animation(enabled, flags, axis, start, end, milliseconds, curve, mode, repeat,
        clip_x, clip_y, clip_width, clip_height, completion, callback);
    if (finished) settle_arm();
}
FM_HOOK_CALL(overlay_draw_resource_with_callback, ov48b_configure_animation, 1,
    x70_menu_overlay_configure_animation);
void x70_menu_overlay_completion_callback(void)
{
    unsigned int dispatch;
    /* Orders stock's busy = 0 before this dispatch's number. */
    memory_barrier();
    dispatch = next_dispatch(READ(completion_dispatches));
    WRITE(completion_dispatches, dispatch);
    memory_barrier();
    if (READ(stale_completion) == dispatch) return;
    settle_completion();
    ov48b_dispatch_enabled_callback();
}
FM_HOOK_CALL(ov48b_dispatch_completion, ov48b_dispatch_enabled_callback, 1,
    x70_menu_overlay_completion_callback);

/* ---- overlay_draw_grid_resource entry (menu_hooks.S) ---- */

void overlay_get_resource_grid_size(int handle, unsigned char *cells);
void overlay_get_resource_grid_extent(int resource, unsigned char *column, unsigned char *row);
/* Footer hints (BACK EXIT, OK SET, ...) are catalog text resources (ids up
 * to LAST_TEXT_RESOURCE; bitmaps there are the hint plates' corners) that
 * reach into the help bar below HELP_BAR_TOP (y 432; full-screen editors
 * raise theirs to y 408), in grid cells of 20 OSD units (22.5 LCD pixels)
 * by 24 rows. overlay_draw_resource_at_grid passes its grid cell;
 * overlay_draw_resource_border passes GRID_OWN_EXTENT for the resource's. */
enum { HELP_BAR_TOP = 432, ROW_PX = 24, GRID_OWN_EXTENT = -20, LAST_TEXT_RESOURCE = 0xde6 };
static void record_footer_hint(int column, int row, unsigned int resource)
{
    unsigned char cells[2], own_column, own_row;
    int left, right, top;
    if (resource == 0 || resource > LAST_TEXT_RESOURCE) return;
    if (column == GRID_OWN_EXTENT && row == GRID_OWN_EXTENT) {
        overlay_get_resource_grid_extent((int)resource, &own_column, &own_row);
        column = own_column; row = own_row;
    }
    overlay_get_resource_grid_size((int)resource, cells);
    if (!cells[0] || (row - 1 + (cells[1] ? cells[1] : 1)) * ROW_PX <= HELP_BAR_TOP) return;
    left = (column - 1) * 20 * 9 / 8; right = (column - 1 + cells[0]) * 20 * 9 / 8;
    top = (row - 1) * ROW_PX;
    if (x70_menu_footer_layout) x70_menu_footer_layout(resource, &left, &right, &top);
    if (!footer_hints_drawing.count || left < footer_hints_drawing.left) footer_hints_drawing.left = left;
    if (!footer_hints_drawing.count || right > footer_hints_drawing.right) footer_hints_drawing.right = right;
    footer_hints_drawing.count++;
}

void x70_menu_footer_cover(int left, int right)
{
    if (right <= left) return;
    if (!footer_hints_drawing.count || left < footer_hints_drawing.left) footer_hints_drawing.left = left;
    if (!footer_hints_drawing.count || right > footer_hints_drawing.right) footer_hints_drawing.right = right;
    footer_hints_drawing.count++;
}

int x70_menu_footer_hints(int *left, int *right)
{
    const struct footer_hints *hints = footer_hints_drawing.count ? &footer_hints_drawing : &footer_hints;
    /* PC Auto Save puts instructions across the lower area, and the Format
     * confirmation owns its whole foreground, including the help bar. */
#ifdef FUJIMOD_SCENE_PC_SAVE_SETUP
    if (footer_scene == FUJIMOD_SCENE_PC_SAVE_SETUP) return 0;
#endif
#ifdef FUJIMOD_SCENE_FORMAT_CONFIRM
    if (footer_scene == FUJIMOD_SCENE_FORMAT_CONFIRM) return 0;
#endif
    if (!hints->count) return 0;
    *left = hints->left;
    *right = hints->right;
    return 1;
}

/* -1 draws through stock; any other value is the substituted draw's result. */
int x70_menu_grid_resource(int column, int row, unsigned int resource)
{
    record_footer_hint(column, row, resource);
    if (x70_menu_tap_grid_resource) x70_menu_tap_grid_resource(column, row, resource);
    return x70_dialog_resource ? x70_dialog_resource(column, row, resource) : -1;
}

int x70_screen_overlay_register_foreground(void (*draw)(void), int (*visible)(void))
{ return x70_screen_overlay_register_foreground_feature(draw, visible, 0); }
int x70_screen_overlay_register(void (*draw)(void))
{ return x70_screen_overlay_register_feature(draw, 0); }
