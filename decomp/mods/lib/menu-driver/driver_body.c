/* Body facts for lib/menu-driver: key codes, stock's menu cursor and key
 * queue, and the category-rail routes between the shooting, SET-UP and
 * playback menus. The stock symbols and generated native-state header come
 * from the selected firmware. */
#include "api.h"
#include "x70_menu.h"
#include "driver_body.h"
#include "native_state_target.h"
#include "ui/core/ui_core_state_views.h"
#include "ui/dispatch/record_ui_dispatch_state.h"
#include "ui/record/frame_policy.h"
#include "menu_driver_facts.generated.h"

#define BODY_READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))

/* Raw UI key codes (x70_menu.h). */
enum {
    KEY_OK = 1, KEY_UP = 2, KEY_DOWN = 3, KEY_LEFT = 4, KEY_RIGHT = 5, KEY_DISP_BACK = 9,
    /* KEY_PLAY and KEY_Q from both supported bodies' generated native facts. */
    KEY_PLAYBACK = 11, KEY_QUICK = 49,
};
/* ui_dispatch_menu_cursor_and_save_event's event for the next row. */
#define CURSOR_NEXT_EVENT 4
/* Stock's menu context word (ui_menu_context): 3 shooting, 4 playback, 5 SET-UP
 * from shooting, 6 SET-UP from playback. */
enum { CONTEXT_SHOOTING = 3, CONTEXT_PLAYBACK = 4, CONTEXT_SETUP = 5,
       CONTEXT_PLAYBACK_SETUP = 6 };
/* The recording controller's menu state (dispatch word 0x8c). */
#define RECORD_MENU_STATE 0x17
#define PLAYBACK_EVENT 0x37

extern int ui_menu_context;
extern struct shared_frame_policy frame_policy;
extern struct dispatch_state_view record_dispatch_state;
extern struct big_state *ui_big_state;
extern struct x70_menu_node ui_setup_menu_node, ui_shooting_menu_node;

/* PLAYBACK MENU's root, PLAYMENU (stock 0x00a7c2c8). */
#define PLAYBACK_ROOT ((const struct x70_menu_node *)menu_tree_roots[PLAYBACK_EVENT])

unsigned int x70_menu_driver_body_key(enum x70_menu_driver_key key)
{
    static const unsigned char codes[] = {KEY_OK, KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN,
                                          KEY_DISP_BACK, KEY_PLAYBACK, KEY_QUICK};
    return (unsigned int)key < sizeof codes ? codes[key] : 0u;
}

int x70_menu_driver_body_send(unsigned int code, int release)
{
    return ui_send_event(release ? code | X70_MENU_KEY_RELEASE : code, 0);
}

/* The argument stock's menu and REC key handlers pass to their pending-change
 * gate (ui_record_parameter_has_pending_change, 0x009050d0). */
#define KEY_HANDLER_GATE 0x56

/* Stock drops a key while a UI mode change is pending (the pending mode
 * word) or a recording-parameter request is (the gate its REC and menu key
 * handlers check first); a film preview starts such a request. In playback,
 * the playback controller's handlers (machine 55, e.g. 0x00f9ffdc) also drop
 * keys while a playback operation is pending (cat_bits[2]): it is still
 * loading after a switch from SET-UP, with stock's rail cursor already
 * active. The playback
 * menu's keys also run the playback executor (machine 76, dispatch word
 * 0x98), which declines them while it runs an operation: ERASE ALL FRAMES
 * holds it in state 0x10 from its request, frames before stock raises
 * cat_bits[2], until the last file is deleted, and a BACK sent meanwhile
 * leaves the menu open. */
int x70_menu_driver_body_ready(void)
{
    if (*(const volatile unsigned int *)FUJIMOD_NATIVE_PENDING_MODE_ADDRESS ||
        ui_record_parameter_has_pending_change(KEY_HANDLER_GATE))
        return 0;
    return BODY_READ(ui_menu_context) != CONTEXT_PLAYBACK ||
        (!*(const volatile unsigned long long *)((const char *)&frame_policy + MENU_DRIVER_PLAYBACK_BUSY_OFFSET) && !BODY_READ(record_dispatch_state.unknown_0098));
}

void x70_menu_driver_body_yield(void) { (void)dispatch_delay_ticks(1); }

int x70_menu_driver_body_active(void) { return BODY_READ(menu_cursor.active_1368) != 0; }

const struct x70_menu_node *x70_menu_driver_body_node(void)
{
    return BODY_READ(menu_cursor.node_0);
}

unsigned int x70_menu_driver_body_row(void) { return BODY_READ(menu_cursor.start_8); }

unsigned int x70_menu_driver_body_depth(void)
{
    return (unsigned int)BODY_READ(menu_cursor.depth_1360);
}

int x70_menu_driver_body_row_status(unsigned int row)
{
    return row < X70_MENU_CURSOR_STATUS_WORDS ? BODY_READ(menu_cursor.status_20[row]) : 3;
}

int x70_menu_driver_body_step(const struct x70_menu_node *node)
{
    return ui_dispatch_menu_cursor_and_save_event(CURSOR_NEXT_EVENT, node->index_0, 1, 0) != 0;
}

/* After a cursor key, stock's menu executor (X70 0x01009be0) asks this lookup
 * for its three apply stages and writes the row's value when one accepts it. */
int x70_menu_driver_body_key_writes(const struct x70_menu_node *node, unsigned int row)
{
    const int key = node->children_18[row].key;
    int stage;
    for (stage = 3; stage; --stage)
        if (ui_setting_lookup_available(stage, (unsigned int)node->id_8, key)) return 1;
    return 0;
}

/* Stock keeps the source display mode while SET-UP owns its menu controller
 * (accessor 0x00f5ac2c); modes 4 and 6 are playback. */
static int playback_context(void)
{
    struct big_state *state = BODY_READ(ui_big_state);
    int mode = state ? BODY_READ(state->value_ce08) : 0;
    return mode == 4 || mode == 6;
}

const struct x70_menu_driver_root_route *x70_menu_driver_body_route(
    const struct x70_menu_node *root)
{
    static const struct x70_menu_driver_root_route routes[] = {
        {&ui_setup_menu_node, CONTEXT_SETUP, 8u, X70_MENU_DRIVER_DOWN},
        {&ui_shooting_menu_node, CONTEXT_SHOOTING, 0u, X70_MENU_DRIVER_UP},
    };
    static struct x70_menu_driver_root_route playback[2];
    unsigned int i;
    if (playback_context()) {
        playback[0] = (struct x70_menu_driver_root_route){
            &ui_setup_menu_node, CONTEXT_PLAYBACK_SETUP, 8u, X70_MENU_DRIVER_DOWN};
        playback[1] = (struct x70_menu_driver_root_route){
            PLAYBACK_ROOT, CONTEXT_PLAYBACK, 5u, X70_MENU_DRIVER_UP};
        for (i = 0; i < 2; ++i) if (playback[i].root == root) return &playback[i];
        return 0;
    }
    for (i = 0; i < sizeof routes / sizeof routes[0]; ++i)
        if (routes[i].root == root) return &routes[i];
    return 0;
}

unsigned int x70_menu_driver_body_context(void) { return (unsigned int)BODY_READ(ui_menu_context); }

/* Returning from SET-UP restores the recording controller before its menu
 * controller: its old cursor is already active meanwhile. Once the
 * recording transition has completed without the menu, MENU reopens it. */
int x70_menu_driver_body_rail_settling(const struct x70_menu_driver_root_route *route)
{
    unsigned int state;
    if (route->context != CONTEXT_SHOOTING || BODY_READ(ui_menu_context) != CONTEXT_SHOOTING)
        return 0;
    state = (unsigned int)BODY_READ(record_dispatch_state.unknown_008c);
    if (state == RECORD_MENU_STATE) return 0;
    return state ? 1 : 2;
}
