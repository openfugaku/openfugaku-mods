/* Enrollment state; the selected menu interface supplies the node pointer type. */
#ifndef X70_QFN_BINDING_H
#define X70_QFN_BINDING_H
#include "x70_mod_settings.h"
#include "../../actions/include/fujimod_actions.h"
#include "x70_trigger.h"
#include <actions.generated.h>
#define X70_QFN_MAX 256
#define X70_QFN_MAX_VALUES 999u
#define X70_QFN_TILES 16
#define X70_QFN_BUTTONS 8
#define X70_QFN_NO_TILE 16u
#define X70_QFN_ASSIGN_Q 1u
#define X70_QFN_ASSIGN_FN 2u
#define X70_QFN_ASSIGN_BOTH (X70_QFN_ASSIGN_Q | X70_QFN_ASSIGN_FN)
struct s4_setting_code_row;
struct x70_qfn_stock_choice { unsigned int setting, key; };
struct x70_qfn_binding {
    struct fujimod_action action;
    const void *owner; /* declaration identity passed to mod setting registration */
    const char *name; /* mod-defined stable name for SD assignment files */
    const struct x70_mod_setting *setting;
    unsigned int tile; /* 0..15 supplies a default Q tile; NO_TILE leaves it unassigned. */
    unsigned int label; /* resource id, drawn by stock */
    const x70_qfn_node *choices; /* Q choice node: word 0 value, word 1 optional extra */
    const x70_qfn_node *popup; /* existing ordinary popup; Fn uses the same id/buffers */
    /* Optional transient effect; restore receives the entry key. The owner
     * restores its entry effect when the native transaction is canceled. */
    void (*preview)(void *context, unsigned int key);
    void (*restore)(void *context, unsigned int entry_key);
    /* Fn record word 5 only; key comes from setting->key, including BLANK.
     * Zero falls back to the choice name. Resources remain owner-owned. */
    unsigned int (*fn_column_resource)(void *context, unsigned int key);
    /* Optional complete Q title resource, including any native icon. Fn
     * retains label. Zero uses label for both presentations. */
    unsigned int q_title_resource;
    /* Direct native Fn activation instead of a popup; reads never call it.
     * Context is setting->context. The owner supplies effects/save/redraw.
     * With no choices this is Fn-only: no Q catalog entry or Q assignment. */
    void (*fn_action)(void *context);
    unsigned int menu_icon;
    unsigned int assignment_label; /* optional icon-bearing row label; Fn title stays plain */
    /* Fn presentation only: stock row key + 1 inserts immediately after that
     * row. Zero appends. Keys/assignment identities never depend on position.
     * Set before native_bind; every later rebuild preserves this placement. */
    unsigned int fn_after_key;
    /* Choices stop at their ends when directional; otherwise they wrap.
     * Stable optional value names are shared with binding storage. */
    const char *short_label; /* optional compact control-ring label */
    unsigned int directional;
    const char *(*value_name)(void *context, unsigned int key);
    unsigned int (*q_value_extra)(void *context, unsigned int index);
    /* Assignment surfaces are independent of action registration. A choice
     * can remain bindable while native assignment catalogs already offer it. */
    unsigned int assignments;
    /* Optional projection for a native per-setting value renderer. Choices
     * without a native equivalent keep their declaration-owned artwork. */
    int (*stock_choice)(void *context, unsigned int key, struct x70_qfn_stock_choice *out);
    /* Optional complete button lifetime for a trigger. fn_action remains
     * its immediate invocation for a turning/position control.
     * The bindings library supplies release/hold on physical buttons.
     * Keep this callback and hold flag as the final two ABI words. */
    void (*trigger_phase)(void *context, enum x70_trigger_phase phase, unsigned int key);
    unsigned int trigger_hold;
};
#endif
