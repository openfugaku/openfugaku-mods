#ifndef X70_STOCK_ACTIONS_H
#define X70_STOCK_ACTIONS_H
/* Feature-owned semantics for a stock action whose native menu is replaced.
 * Bindings and Q/Fn retain the original action's complete value vocabulary. */
#define X70_STOCK_DRIVE_EXTRA_CHOICES 5u
struct x70_stock_action_provider {
    unsigned int setting;
    unsigned int (*current)(void);
    void (*apply)(unsigned int key);
};
int x70_stock_action_register(const struct x70_stock_action_provider *provider);
const struct x70_stock_action_provider *x70_stock_action_provider_for(unsigned int setting);
/* Complete action vocabulary overrides, for composite controls. Unlike a
 * native setting provider, these own count/keys/names/artwork as well as
 * current/apply. Storage is permanent and registration is initialization-only. */
struct fujimod_action_ops;
struct x70_menu_qtile_value;
struct x70_stock_action_override {
    unsigned int setting;
    const struct fujimod_action_ops *ops;
    struct x70_stock_action_override *next;
    unsigned int (*column_resource)(unsigned int key);
    void (*tile_value)(unsigned int key,struct x70_menu_qtile_value *value);
};
int x70_stock_action_override_register(struct x70_stock_action_override *override);
unsigned int x70_stock_action_column_resource(unsigned int setting,unsigned int key);
/* Leaves value untouched when the setting has no tile override. */
void x70_stock_action_tile_value(unsigned int setting,unsigned int key,struct x70_menu_qtile_value *value);
/* Original action semantics, for explicitly delegating native choices. */
extern const struct fujimod_action_ops x70_stock_action_native_ops;
#endif
