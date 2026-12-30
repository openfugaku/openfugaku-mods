/* Opt-in Q/Fn settings and actions. Current API: ../FN-ACTIONS.md. */
#ifndef X70_QFN_H
#define X70_QFN_H
#include "x70_mod_setting_choices.h"
#include <stdint.h>
#include "x70_qfn_binding.h"
extern const struct fujimod_action_ops x70_qfn_action_ops;
/* Register once at early init, before stock enters either tree. */
int x70_qfn_register(struct x70_qfn_binding *binding);
/* As x70_qfn_register, for an enrollment the build wrote a record for: the
 * record's tree_node is set, so the enrollment is that declared action. The
 * catalog's action provider serves no second action for it, and its find
 * skips it so the declared action's own name answers. */
int x70_qfn_register_declared(struct x70_qfn_binding *binding);
/* The enrollments, in enrollment order: an enrollment made later in the
 * boot joins at the end and is served from then on. */
unsigned int x70_qfn_binding_count(void);
const struct x70_qfn_binding *x70_qfn_binding_at(unsigned int index);
int x70_qfn_binding_is_declared(unsigned int index);
/* Register the catalog action provider once the camera starts (qfn_catalog.c). */
void x70_qfn_catalog_boot(void);
/* The enrollment behind an action, or null when the action is not enrolled:
 * the catalog's own action by its id, a declared action by its saved name.
 * What still reads the enrollment (stock's picker, a trigger's phases, the
 * value stock draws for a setting) starts from the action's id here. */
const struct x70_qfn_binding *x70_qfn_binding_for_action(uint32_t id);
/* Replace an existing stock Q/Fn operation before native_bind. Existing stock
 * assignments resolve this owner; assignment catalogs offer its current row. */
int x70_qfn_replace_stock(unsigned int q_setting, unsigned int fn_operation, const void *owner);
/* The enrolled action with this saved name (actions.def), or null. */
const struct x70_qfn_binding *x70_qfn_binding_named(const char *name);
const struct fujimod_action *x70_qfn_action_for_setting(unsigned int setting);
/* Stock Q rebuild reads layout 14d..15c and converts through code table 5.
 * Build append-only code/catalog data before attaching verified table words;
 * registered settings use q_key(code_count,owner) as their parent-setting-5 key.
 * No post-rebuild replacement. Original code rows/catalog entries stay exact. */
unsigned int x70_qfn_q_key(unsigned int code_count, const void *owner);
unsigned int x70_qfn_fn_key(unsigned int code_count, const void *owner);
int x70_qfn_catalog_availability(unsigned int parent, unsigned int key, int *status);
int x70_qfn_q_codes(const struct s4_setting_code_row *stock, unsigned int count,
                    struct s4_setting_code_row *out, unsigned int capacity);
int x70_qfn_q_catalog(const x70_qfn_node *stock, unsigned int code_count,
                      x70_qfn_child *children, x70_qfn_record *records,
                      unsigned int capacity);
int x70_qfn_q_assign(unsigned int tile, const void *owner);
/* Scope assignment editing inside an active native Q view. Existing value
 * previews remain staged; newly assigned functions join the same transaction.
 * End before returning to value editing. Fn sessions and nested scopes refuse. */
int x70_qfn_q_edit_begin(void);
void x70_qfn_q_edit_end(void);
const void *x70_qfn_q_assigned(unsigned int tile);
int x70_qfn_q_assign_name(unsigned int tile, const char *name);
const char *x70_qfn_q_assigned_name(unsigned int tile);
int x70_qfn_q_layout_read(int setting, int image);
/* Q header: optional text drawn at the title's place, before the selected
 * tile's own title (as the X100VI puts its active custom setting there).
 * title is the resource id the header draws; null or "" draws stock only. */
extern const char *(*x70_qfn_q_title_prefix)(unsigned int title);
/* Receiver hooks for the settings owner: consult before ordinary popup
 * staging / owner apply. 1 means consumed (including an unavailable key).
 * current returns 1 only when it supplies an active staged mod value. */
int x70_qfn_current(unsigned int id, unsigned int *key);
/* Active native Q/Fn selection as the declared action's option key. */
int x70_qfn_action_preview(uint32_t id, unsigned int *key);
int x70_qfn_apply(unsigned int id, unsigned int key);
/* Stock controller signals, not a last-button guess: open after its snapshot,
 * close with the accept result of its close policy. Cancel kinds 1c/1e always
 * win. Returns 1 when a changed key was committed; repeated close is inert. */
int x70_qfn_context(unsigned int stage, unsigned int menu, unsigned int kind,
                     unsigned int setting, int accept);
/* True inside callbacks for an accepted close, including an unchanged key.
 * A preview owner can retain later edits instead of restoring its snapshot. */
int x70_qfn_accepting(void);
/* Stock snapshot action 51 restores staged keys during Q BASE/cancel. The
 * caller still executes the original stock routine; no backup storage here. */
void x70_qfn_snapshot(unsigned int action, unsigned int setting);
/* RAM stores declaration identity; SD stores name strings, never pointers or
 * runtime tokens. NULL clears. Each native read resolves the current token
 * using x70_mod_setting_id_for_owner(owner). The selected native Fn settings
 * map to the physical selector order. */
int x70_qfn_assign(unsigned int button, const void *owner);
/* Temporary runtime assignment; the caller restores the previous owner before
 * detaching. Does not change the saved action or request card persistence. */
int x70_qfn_assign_volatile(unsigned int button, const void *owner);
const void *x70_qfn_assigned(unsigned int button);
int x70_qfn_assign_name(unsigned int button, const char *name);
const char *x70_qfn_assigned_name(unsigned int button);
/* Native activation read sites; returns a mod token for an owned button.
 * It prepares the existing native popup, or defers the action to request dispatch.
 * Unavailable/missing targets pass through to the stored stock assignment.
 * This read never invents or persists a stock operation. */
int x70_qfn_fn_assignment_read(int setting, int image);
/* One Fn view aliases the registered popup at the assignment read. Activation
 * borrows its verified native root; opening a card reinstalls that page.
 * Stock requests/draws the active view. */
void x70_qfn_fn_request(int stock_menu);
/* Consumed binding press: open a choice through the native Fn picker without
 * changing any button assignment. Refuses while another picker is active.
 * Notify the opener once after a changed value commits. Cancel, unchanged
 * acceptance and ordinary Q/Fn sessions do not notify this callback. */
int x70_qfn_open_picker(const struct x70_qfn_binding *binding,
    void (*committed)(const struct x70_qfn_binding *, unsigned int key));
/* Borrow the same single-binding transaction for a live picker. No native
 * picker tables, cursor, or display are opened by this interface. */
int FM_QFn_beginDirectPicker(const struct x70_qfn_binding *binding,
    void (*committed)(const struct x70_qfn_binding *, unsigned int key));
void FM_QFn_endDirectPicker(int accept);
struct x70_qfn_fn_assignment_view {
    struct x70_mod_setting setting;
    struct x70_mod_setting_state state;
    const x70_qfn_node *stock;
    x70_qfn_node *node;
    x70_qfn_child *children;
    x70_qfn_record *records;
    unsigned int count, stock_count, code_count;
};
/* Selected stock operation list: MOD receiver stages through settings.c,
 * acceptance updates the stable owner map; stock choices retain stock Apply.
 * Caller owns declaration-sized view/node/children/records and table binding. */
int x70_qfn_fn_assignment_view(struct x70_qfn_fn_assignment_view *view,
    const x70_qfn_node *stock, x70_qfn_node *node,
    x70_qfn_child *children, x70_qfn_record *records,
    unsigned int capacity, unsigned int code_count);
/* Native EDIT/SAVE QUICK MENU: one declaration-owned transaction per tile.
 * Stock layout keys remain stock; mod-only keys resolve compact Q identities.
 * The native binding supplies each original node and verified root words. */
struct x70_qfn_q_assignment_view {
    struct x70_mod_setting setting;
    struct x70_mod_setting_state state;
    const x70_qfn_node *stock;
    x70_qfn_child *children;
    x70_qfn_record *records;
    unsigned int tile, count, code_count;
};
int x70_qfn_q_assignment_view(struct x70_qfn_q_assignment_view *view,
    const x70_qfn_node *stock, x70_qfn_node *node,
    x70_qfn_child *children, x70_qfn_record *records,
    unsigned int capacity, unsigned int code_count, unsigned int tile);
/* The declaration behind a mod choice or a replaced stock operation. */
const struct x70_qfn_binding *x70_qfn_q_assignment_binding(
    const struct x70_qfn_q_assignment_view *view, unsigned int key);
/* Project the committed value into the editor's single value-resource slot.
 * Missing values use the declaration's icon or label. Unowned keys return 0. */
unsigned int x70_qfn_q_assignment_tile_resource(const struct x70_qfn_q_assignment_view *view,unsigned int key);

/* Produce stock 8-byte children and 32-byte records; validate everything
 * before touching output. The caller owns verified per-target table binding.
 * Fn appends code-table indices, not raw mod ids, to stock operation choices.
 * The assignment view uses q_key(code_count,owner) as its mod-only key;
 * stock Fn code tables and profile writers are never extended for mod keys.
 * Capacity counts children INCLUDING the terminator, and records excludes it.
 * Refresh only at init / before entering stock, never during an active list. */
/* Q reads both record words 0/1; ordinary popup records put the same name
 * in both. Build a separate Q value view to avoid drawing it twice. */
int x70_qfn_choice_records(unsigned int id, x70_qfn_record *records, unsigned int capacity);
int x70_qfn_fn_choices(const x70_qfn_node *stock, unsigned int code_count, x70_qfn_child *children,
                       x70_qfn_record *records, unsigned int capacity);
#endif
