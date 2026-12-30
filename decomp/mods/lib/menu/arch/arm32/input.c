/* lib/menu: UI packet reads, key routing, cursor dispatch and stock close requests. */
#include "internal.h"
#include "x70_menu_body.h"
#include "native_state_target.h"
#include "x70mod.h"
#include "fm_event.h"
#include "fm_input.h"
#include "fm_input_keys.h"
/* The input provider owns the dispatch-loop read sites and calls this reader.
 * lib/menu reaches the provider through the image's input selection. */
typedef int (*FM_InputKeyPacketFn)(void *packet);
int FM_Input_providerKeyPacket(FM_InputKeyPacketFn fn);

X70_SHARED void (*x70_menu_input_observer)(unsigned int, unsigned int, unsigned int);

X70_SHARED unsigned int x70_menu_swallowed_keys;
/* Keys an item input passed to stock rewritten (X70_MENU_KEY_TO_STOCK): their
 * repeats and release are rewritten the same way. */
X70_SHARED unsigned int x70_menu_rewrite_keys;
X70_SHARED unsigned char x70_menu_rewrite_code[10];
X70_SHARED unsigned int x70_menu_popup_return;
X70_SHARED unsigned int x70_menu_close_pending;
static struct x70_menu_node *close_previous_node;
static unsigned int close_code, close_steps;
/* Last cursor-dispatch calls seen by the entry hook, for tests: event,
 * cursor node, raw row; x70_menu_trace_count counts every call. */
X70_SHARED unsigned int x70_menu_trace[TRACE][3];
X70_SHARED unsigned int x70_menu_trace_count;

int x70_menu_internal_dispatch_nested;

static int item_event(const struct x70_menu_item *item, int event)
{
    if (item->page) return event == X70_MENU_CODE(0x11) ? x70_menu_internal_values_page_return(item) :
                                         x70_menu_internal_page_event(item, event);
    return item->event ? FM_LOG_INT(item, item->event, Callback_Event, event, 1, item->event(item, x70_menu_internal_api_event(event))) : -1;
}

static const struct x70_menu_item *parent_row_item(void)
{
    unsigned int b, row;
    if (!READ(menu_cursor.active_1368)) return 0;
    for (b = 0; b < READ(x70_menu_binding_count); ++b) {
        struct x70_menu_binding *binding = x70_menu_bindings[b];
        if (READ(menu_cursor.node_0) != binding->node || !x70_menu_internal_mode_allowed(binding)) continue;
        row = READ(menu_cursor.start_8);
        return x70_menu_row_item(binding->node,row);
    }
    return 0;
}

static struct x70_menu_binding *row_binding(const struct x70_menu_item *row)
{
    int index = x70_menu_internal_item_index(row);
    return index >= 0 ? x70_menu_item_binding[index] : 0;
}

static int menu_dispatch(int event, int menu, int count, int extra)
{
    const struct x70_menu_item *item;
    x70_menu_page_roots_sync();
    item = x70_menu_internal_active_item();
    unsigned int i;
    unsigned int *trace = x70_menu_trace[READ(x70_menu_trace_count) % TRACE];
    trace[0] = (unsigned int)event;
    trace[1] = (unsigned int)READ(menu_cursor.node_0);
    trace[2] = READ(menu_cursor.start_8);
    WRITE(x70_menu_trace_count, READ(x70_menu_trace_count) + 1);
    if (READ(x70_menu_close_pending)) {
        if (event == 2)
            for (i = 0; i < READ(x70_menu_item_count); ++i)
                if (x70_menu_items[i]->event)
                    FM_LOG_VOID(x70_menu_items[i], x70_menu_items[i]->event, Callback_Event, X70_MENU_INACTIVE, 0, x70_menu_items[i]->event(x70_menu_items[i], X70_MENU_INACTIVE));
        return -1;
    }
    if (!item && (event == X70_MENU_CODE(0x10) || event == 10 || event == 11)) {
        const struct x70_menu_item *row = parent_row_item();
        if (row && row->activate) {
            int result = FM_LOG_INT(row, row->activate, Callback_Activate, event, 1, row->activate(row, x70_menu_internal_api_event(event)));
            if (result != -1) return result;
        }
        if (row && (row->page || row->open_page || (!row->event && x70_menu_internal_has_choices(row))) && event == X70_MENU_CODE(0x10)) {
            /* Refresh the native view, then let stock descend and select its
             * current value (re-entering this hook, which delegates). */
            int result;
            unsigned int previous = READ(x70_menu_last_screen);
            if (!x70_menu_internal_prepare_open(row)) return 1;
            x70_menu_internal_dispatch_nested = 1;
            result = x70_menu_internal_descend(row,menu_cursor_dispatch_event,event,menu,count,extra);
            if (x70_menu_internal_active_item() == row && row_binding(row) && row_binding(row)->picker_opened)
                row_binding(row)->picker_opened(row);
            x70_menu_internal_dispatch_nested = 0;
            if (x70_menu_internal_active_item() == (row->open_page ? row->open_page : row)) {
                if (row->page || row->open_page) WRITE(x70_menu_page_return[x70_menu_internal_item_index(row->open_page ? row->open_page : row)], previous);
            }
            return result;
        }
    }
    if (!item) {
        for (i = 0; i < READ(x70_menu_item_count); ++i)
            if (x70_menu_items[i]->event) FM_LOG_VOID(x70_menu_items[i], x70_menu_items[i]->event, Callback_Event, X70_MENU_INACTIVE, 0, x70_menu_items[i]->event(x70_menu_items[i], X70_MENU_INACTIVE));
        return -1;
    }
    return item_event(item, event);
}

/* The card root a close just left (x70_menu_close_option), else -1. */
static int closed_root = -1;

int x70_menu_dispatch(int event, int menu, int count, int extra)
{
    int result;
    if (x70_menu_internal_dispatch_nested) return -1;
    closed_root = -1;
    /* Stock's close (2) on a card: run it here, then leave the closed cursor
     * on the stock list before menu_cursor_dispatch_and_refresh snapshots
     * the report (x70_menu_page_roots_leave_closed). */
    if (event != 2 || !x70_menu_page_roots_cursor_leased())
        return menu_dispatch(event, menu, count, extra);
    result = menu_dispatch(event, menu, count, extra);
    if (result == -1) {
        x70_menu_internal_dispatch_nested = 1;
        result = menu_cursor_dispatch_event(event, menu, count, extra);
        x70_menu_internal_dispatch_nested = 0;
    }
    closed_root = x70_menu_page_roots_leave_closed();
    return result;
}

/* Stock completes a menu close (action 2: execution 0x23, back to shooting)
 * in its option action only for the menu ids it knows. The executing request
 * still names the card's leased root (0xa1, 0xa2 or 0x8e), which falls to the
 * switch default: the close is never completed and the UI stays in the
 * SHOOTING MENU's dispatch state behind live view, where the next MENU press
 * is the menu's OK. When that close just moved the cursor back to the stock
 * list (x70_menu_page_roots_leave_closed), complete it as that list's. Other
 * requests, such as Fn transport through an inactive card root, keep their
 * option. The body adapter (lib/menu/stock-calls, x70_menu_body.h) passes stock's
 * option action calls through this. */
int x70_menu_close_option(int action, int option)
{
    const struct x70_menu_node *node = READ(menu_cursor.node_0);
    if (action == 2 && !READ(menu_cursor.active_1368)) {
        if (option == closed_root && node)
            option = node->index_0;
        else if (option > 0 && x70_menu_page_slot_root((unsigned int)option))
            /* A close stock requested itself over a card (POWER OFF, PLAYBACK,
             * a half-press that x70_menu_dispatch did not see): still a close
             * no stock id would complete. Finish it as the stock list's
             * (README.md, "POWER OFF with a card page open"). */
            option = x70_menu_page_roots_stock_list();
    }
    closed_root = -1;
    return option;
}

/* Deliver real stock key packets through the normal UI queue. LEFT safely
 * ascends mod setting ids; BACK at the list root runs stock's full teardown.
 * Each synthetic press has a release, preserving direction-held flags. */
static int close_key_pair(void)
{
    if (ui_send_event(9, 0) != 0) return -1;
    return ui_send_event(9 | X70_MENU_KEY_RELEASE, 0) == 0 ? 0 : -1;
}

X70_SHARED int (*x70_menu_presenter_close)(void);
X70_SHARED int (*x70_menu_presenter_return)(void);
X70_SHARED int (*x70_menu_presenter_open)(void);
int x70_menu_close(void)
{
    unsigned int state = (unsigned int)(*(const volatile int *)FUJIMOD_NATIVE_PENDING_MODE_ADDRESS);
    if (state - 4 < 2 || state == 8 || state - 0xd < 3) return -1;
    if (READ(x70_menu_close_pending)) return 0;
    if (!READ(menu_cursor.active_1368)) {
        int (*close)(void) = READ(x70_menu_presenter_close);
        return close ? close() : 0;
    }
    close_previous_node = 0;
    close_steps = 0;
    close_code = 9;
    WRITE(x70_menu_close_pending, 1);
    if (close_key_pair() != 0) {
        WRITE(x70_menu_close_pending, 0);
        return -1;
    }
    /* A presenter showing the menu closes with stock's menu, also after it
     * left the page whose handler closes it. */
    if (READ(x70_menu_page_presentation_observer))
        READ(x70_menu_page_presentation_observer)();
    return 0;
}

/* Optional live host retains busy-held scanner streams at menu close. */
extern int x70_canvas_overlay_read(unsigned int key, unsigned int phase) __attribute__((weak));
static int close_read(struct key_event *packet)
{
    unsigned int phase = packet->mods & X70_MENU_KEY_PHASE_MASK;
    struct x70_menu_node *node = READ(menu_cursor.node_0);
    if (!READ(x70_menu_close_pending)) return -2;
    if (packet->code != 9) {
        /* Stock mode/completion notifications never enter held-key state. */
        if (packet->code >= X70_MENU_KEY_NOTIFICATION_MIN) return -2;
        if (x70_canvas_overlay_read && x70_canvas_overlay_read(packet->code, phase) == 1)
            return packet->code <= 9 ? x70_menu_internal_consume_key(packet->code, phase) : 1;
        if (phase == X70_MENU_KEY_RELEASE) {
            unsigned int key = packet->code, bit = 1u << (key & 31);
            if (key <= 9) {
                WRITE(x70_menu_swallowed_keys, READ(x70_menu_swallowed_keys) & ~bit);
            }
            WRITE(x70_menu_overlay_swallowed[key >> 5], READ(x70_menu_overlay_swallowed[key >> 5]) & ~bit);
        }
        if (packet->code >= 64) return -2; /* ordinary extended packets */
        return x70_menu_internal_consume_key(packet->code, phase);
    }
    if (phase == X70_MENU_KEY_RELEASE) {
        packet->code = close_code;
        if (!READ(menu_cursor.active_1368) || close_code == 9 || close_key_pair() != 0)
            WRITE(x70_menu_close_pending, 0);
        return 0;
    }
    if (phase != X70_MENU_KEY_PRESS) return 1;
    if (!READ(menu_cursor.active_1368) || !node || close_steps >= 10 ||
        (close_steps && node == close_previous_node)) {
        WRITE(x70_menu_close_pending, 0);
        return 1;
    }
    close_previous_node = node;
    ++close_steps;
    /* The stock SHOOTING/SETUP lists are depth 2, below their tabs.
     * Descendant cards, popups and custom screens ascend one level first.
     * Parentless Fn pickers share the cursor but have no ancestor to
     * ascend into. LEFT changes their value; BACK closes them. */
    close_code = READ(menu_cursor.depth_1360) > 2 && READ(node->parent_14) ? 4 : 9;
    packet->code = close_code;
    return 0;
}

int x70_menu_internal_consume_key(unsigned int key, unsigned int phase)
{
    /* Stock sets direction-held flags when a press reaches its dispatch
     * loop. A custom screen can appear before that key's release; consuming
     * it must still clear the flag, or stock's BACK gate sees it held. */
    if (phase == X70_MENU_KEY_RELEASE) ui_setting_mode_flag_clear(key);
    return 1;
}

/* POWER, the eye sensor and the body's states: no screen of ours takes them, not even while it is busy with a save. */
static int stocks_own(unsigned int code)
{
    return FM_Input_codeKind(code) == FM_INPUT_CODE_STATE || code == FM_Input_buttonCode(FM_InputButton_POWER) ||
        (code && code == FM_Input_buttonCode(FM_InputButton_EYE_SENSOR));
}

X70_SHARED static unsigned int read_hooked;
/* Keep the original contact's lifetime when the presenter takes a MENU
 * return, including a BACK press the overlay rewrote as MENU. */
X70_SHARED static unsigned int presenter_return_keys;
static int process_read_event(struct key_event *packet,int result)
{
    unsigned int key, mask, phase;
    unsigned int original_key, original_mask;
    int taken;
    int (*return_to_menu)(void);
    const struct x70_menu_item *item;
    if (result != 0) return result;
    x70_menu_page_roots_sync();
    if (x70_menu_internal_posted(packet->code, packet->unknown_4)) return 1;
    if (READ(x70_menu_input_observer))
        READ(x70_menu_input_observer)(packet->code, packet->unknown_4,
                                     packet->mods & X70_MENU_KEY_PHASE_MASK);
    original_key = packet->code;
    original_mask = original_key <= 9 ? 1u << original_key : 0;
    phase = packet->mods & X70_MENU_KEY_PHASE_MASK;
    if (READ(presenter_return_keys) & original_mask) {
        if (phase != X70_MENU_KEY_PRESS && phase != X70_MENU_KEY_RELEASE) return 1;
        WRITE(presenter_return_keys, READ(presenter_return_keys) & ~original_mask);
        if (phase == X70_MENU_KEY_RELEASE) {
            (void)FM_Input_keyFilterDispatch(original_key, packet->unknown_4, phase);
            return x70_menu_internal_consume_key(original_key, phase);
        }
    }
    taken = FM_Input_keyFilterDispatch(original_key, packet->unknown_4, phase);
    /* A filter sent the key on as another key: the rest of the path and
     * stock see that key, its repeats and release too. */
    if (FM_INPUT_KEY_IS_TO_STOCK(taken)) packet->code = FM_INPUT_KEY_TO_STOCK_CODE(taken);
    else if (taken) return 1;
    /* Repeats and release of a key passed to stock rewritten, before the
     * overlay: a row action may have opened it while the key was down. */
    if (packet->code <= 9 && (READ(x70_menu_rewrite_keys) & (1u << packet->code)) &&
        (packet->mods & X70_MENU_KEY_PHASE_MASK) != X70_MENU_KEY_PRESS) {
        unsigned int key = packet->code;
        if ((packet->mods & X70_MENU_KEY_PHASE_MASK) == X70_MENU_KEY_RELEASE)
            WRITE(x70_menu_rewrite_keys, READ(x70_menu_rewrite_keys) & ~(1u << key));
        packet->code = READ(x70_menu_rewrite_code[key]);
        return 0;
    }
    if (stocks_own(packet->code)) return 0;
    result = close_read(packet);
    if (result != -2) return result;
    /* The release of a key a card row took, after its action opened a live
     * overlay (FILM EDITOR on the FUJIMOD page), ends that key here: the
     * overlay never saw its press, and a set bit would swallow the next one. */
    if (packet->code <= 9 && (READ(x70_menu_swallowed_keys) & (1u << packet->code)) &&
        (packet->mods & X70_MENU_KEY_PHASE_MASK) == X70_MENU_KEY_RELEASE) {
        WRITE(x70_menu_swallowed_keys, READ(x70_menu_swallowed_keys) & ~(1u << packet->code));
        return x70_menu_internal_consume_key(packet->code, X70_MENU_KEY_RELEASE);
    }
    extern int FM_TextEntry_nativeInput(unsigned int, unsigned int) __attribute__((weak));
    if (FM_TextEntry_nativeInput && FM_TextEntry_nativeInput(packet->code,
            packet->mods & X70_MENU_KEY_PHASE_MASK) == 0) {
        if (packet->code <= 9) {
            unsigned int bit = 1u << packet->code;
            if ((packet->mods & X70_MENU_KEY_PHASE_MASK) == X70_MENU_KEY_RELEASE)
                WRITE(x70_menu_swallowed_keys, READ(x70_menu_swallowed_keys) & ~bit);
            else WRITE(x70_menu_swallowed_keys, READ(x70_menu_swallowed_keys) | bit);
            return x70_menu_internal_consume_key(packet->code, packet->mods & X70_MENU_KEY_PHASE_MASK);
        }
        return 1;
    }
    return_to_menu = READ(x70_menu_presenter_return);
    if (!original_mask || phase != X70_MENU_KEY_PRESS || !x70_menu_overlay_active())
        return_to_menu = 0;
    result = x70_menu_internal_overlay_read(packet);
    /* 1 is the stock MENU key. Offer it to the presenter after the overlay
     * has committed or canceled its own input and released the display. */
    if (return_to_menu && result <= 0 && packet->code == 1 &&
        !x70_menu_overlay_active() && return_to_menu()) {
        if (result == 0)
            WRITE(x70_menu_rewrite_keys, READ(x70_menu_rewrite_keys) & ~original_mask);
        WRITE(presenter_return_keys, READ(presenter_return_keys) | original_mask);
        return 1;
    }
    if (result != -2) return result;
    key = packet->code;
    if (key > 9 || key == 0 || key == 6 || key == 7 || key == 8)
        return 0;
    mask = 1u << key;
    phase = packet->mods & X70_MENU_KEY_PHASE_MASK;
    item = x70_menu_internal_active_item();
    if (READ(x70_menu_swallowed_keys) & mask) {
        if (phase == X70_MENU_KEY_RELEASE) {
            WRITE(x70_menu_swallowed_keys, READ(x70_menu_swallowed_keys) & ~mask);
            return x70_menu_internal_consume_key(key, phase);
        }
        if (!item) return 1;
    } else if (!item) {
        /* Parent-row action. On rows of a setting-valued node (SELECT
         * CUSTOM SETTING, setting 0x26) stock applies the row's value and
         * only dispatches 0x11, the same event as BACK, so the key is taken
         * here, before stock policy (tests/leaf_ok_probe.py). */
        const struct x70_menu_item *row = parent_row_item();
        int acted = (key == 1 || key == 5) && phase == X70_MENU_KEY_PRESS && row && row->activate ?
                    FM_LOG_INT(row, row->activate, Callback_Activate, 0x10, 1, row->activate(row, 0x10)) : -1;
        if (acted <= X70_MENU_KEY_TO_STOCK(0) && acted >= X70_MENU_KEY_TO_STOCK(63)) {
            /* The row action hands the key to stock as another code. */
            unsigned int code = (unsigned int)(X70_MENU_KEY_TO_STOCK(0) - acted);
            WRITE(x70_menu_rewrite_code[key], (unsigned char)code);
            WRITE(x70_menu_rewrite_keys, READ(x70_menu_rewrite_keys) | mask);
            packet->code = code;
            return 0;
        }
        if (acted != -1) {
            WRITE(x70_menu_swallowed_keys, READ(x70_menu_swallowed_keys) | mask);
            x70_menu_redraw();
            return 1;
        }
        if ((key == 1 || key == 5) && phase == X70_MENU_KEY_PRESS && row &&
            (row->page || row->open_page || (!row->event && x70_menu_internal_has_choices(row)))) {
            /* Setting-valued parents (BUTTON/DIAL, SAVE DATA SET-UP) can turn
             * OK into a stock slot action. Own page and choice rows use the
             * real descent before that policy. */
            x70_menu_dispatch(X70_MENU_CODE(0x10), READ(menu_cursor.node_0)->index_0, X70_MENU_CODE(0x17), 0);
            WRITE(x70_menu_swallowed_keys, READ(x70_menu_swallowed_keys) | mask);
            x70_menu_redraw();
            return 1;
        }
        return 0;
    }
    /* Stock's menu-code policy can close a popup on an owned card without
     * scheduling Apply. Stage its actual MENU target before delegation;
     * stock's input-close boundary still accepts or discards the transaction.
     * A later stock Apply of the same target only updates the staged key. */
    if (!item->page && !item->event && !item->input) {
        if (key == 1 && phase == X70_MENU_KEY_PRESS) {
            int choice = x70_menu_choice_index(item);
            if (choice >= 0) ui_apply_setting(x70_menu_item_setting(item), choice);
        }
        return 0;
    }
    WRITE(x70_menu_swallowed_keys, READ(x70_menu_swallowed_keys) | mask);
    if (phase == X70_MENU_KEY_RELEASE) {
        WRITE(x70_menu_swallowed_keys, READ(x70_menu_swallowed_keys) & ~mask);
        return x70_menu_internal_consume_key(key, phase);
    }
    if (item->input) {
        int taken = FM_LOG_INT(item, item->input, Callback_Input, (key | (phase << 16)), 1, item->input(item, key, phase));
        if (taken <= X70_MENU_KEY_TO_STOCK(0) && taken >= X70_MENU_KEY_TO_STOCK(63)) {
            /* Hand the key to stock as another code; its release follows. */
            unsigned int code = (unsigned int)(X70_MENU_KEY_TO_STOCK(0) - taken);
            WRITE(x70_menu_swallowed_keys, READ(x70_menu_swallowed_keys) & ~mask);
            WRITE(x70_menu_rewrite_code[key], (unsigned char)code);
            WRITE(x70_menu_rewrite_keys, READ(x70_menu_rewrite_keys) | mask);
            packet->code = code;
            return 0;
        }
        if (taken != -1) {
            x70_menu_redraw();
            return 1;
        }
    }
    if (phase != X70_MENU_KEY_PRESS && key != 2 && key != 3) return 1;
    if (key == 1 || key == 5) item_event(item, X70_MENU_CODE(0x10));
    else if (key == 2 || key == 3) {
        int event = item->page ? (key == 2 ? 5 : 4) : (key == 2 ? 4 : 5);
        if (item_event(item, event) == -1)
            menu_cursor_dispatch_and_refresh(event, x70_menu_item_node(item)->index_0, item->page ? 1 : X70_MENU_CODE(0x17), 0);
    } else { /* LEFT / BACK */
        if (item_event(item, X70_MENU_CODE(0x11)) == -1)
            menu_cursor_dispatch_and_refresh(X70_MENU_CODE(0x11), x70_menu_item_node(item)->index_0, X70_MENU_CODE(0x17), 0);
    }
    x70_menu_redraw();
    return 1;
}

/* INSTALL can find UI already blocked inside the original queue reader.
 * Keep the normal read hook, and process that in-flight receive at its return
 * too. The return splice retires this flag so each packet is handled once. */
typedef int (*menu_packet_processor)(struct key_event *, int);
X70_SHARED static menu_packet_processor menu_process_packet;

int x70_menu_read_event(struct key_event *packet);
static int menu_key_packet(void *packet)
{
    return x70_menu_read_event((struct key_event *)packet);
}

static void menu_input_boot(void)
{
    WRITE(menu_process_packet, process_read_event);
    (void)FM_Input_providerKeyPacket(menu_key_packet);
    x70_menu_internal_resend_posts();
}

X70_SHARED static unsigned int dispatching_post;
int x70_menu_dispatch_is_post(void) { return READ(dispatching_post); }
void x70_menu_post_is_input(void) { WRITE(dispatching_post, 0); }

/* Before FM_BootScreenOn packets reach stock unprocessed, except
 * x70_menu_post's: stock would read one as AE/AF-L and the callback would
 * never run. Those wait for menu_input_boot to send them again. */
static int read_packet(struct key_event *packet, int result)
{
    menu_packet_processor process = READ(menu_process_packet);
    WRITE(dispatching_post,
          result == 0 && x70_menu_internal_is_post(packet->code, packet->unknown_4));
    if (process) return process(packet, result);
    if (result == 0 && x70_menu_internal_is_post(packet->code, packet->unknown_4)) return 1;
    return result;
}
FM_ON(FM_BootScreenOn, menu_input_boot);

int x70_menu_read_event(struct key_event *packet)
{
    int result;
    WRITE(read_hooked,1);
    result = ui_caller_00f87a9c_helper_4(packet);
    return read_packet(packet, result);
}
int x70_menu_after_native_read(struct key_event *packet,int result)
{
    if(READ(read_hooked)) {WRITE(read_hooked,0);return result;}
    return read_packet(packet, result);
}
