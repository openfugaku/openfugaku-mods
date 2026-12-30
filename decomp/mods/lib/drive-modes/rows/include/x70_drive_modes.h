#ifndef X70_DRIVE_MODES_H
#define X70_DRIVE_MODES_H
#define X70_DRIVE_VIRTUAL_KEY 32u
#define X70_DRIVE_MODE_LIMIT 3u
/* A virtual capture owner beside stock DRIVE categories. The X70 sidebar
 * has room for twelve rows: nine stock categories and three virtual ones.
 * A mode chooses the stock category it follows, so registration order does
 * not decide where it appears. Values use stock LEFT/RIGHT and SET/BACK;
 * only an accepted value invokes apply. The declaration remains permanent. */
struct fujimod_action;
struct x70_menu_qtile_value;
struct x70_drive_mode {
    unsigned int icon;
    const char *label;
    /* Stock child key to insert after; zero places the row after STILL IMAGE. */
    unsigned int after;
    unsigned int setting,first_key,count;
    /* A plain mode has no LEFT/RIGHT choices on its detail page. It presents
     * like a stock capture category: the centered white label band only. Only
     * the DRIVE screen can turn it on, so the DRIVE action does not list it. */
    unsigned int plain;
    const char *const *labels;
    const char *const *value_names;
    void (*tile_value)(unsigned int index,struct x70_menu_qtile_value *value);
    int (*selected)(void);
    void (*stock_selected)(void);
    void (*request_stock)(const struct fujimod_action *,unsigned int key);
    /* A plain mode has one fixed choice, so native SET commits it directly
     * instead of staging a LEFT/RIGHT value change. Required when plain. */
    void (*activate)(void);
    /* The mod offers its own choice in the DRIVE action (Q and Fn), so the
     * adapter adds none. Then, and for a plain mode, value_names and tile_value
     * go unused and request_stock may be null. */
    unsigned int own_action;
    /* Insert before AE BKT in the Focal DRIVE picker. */
    unsigned int lead_brackets;
};
/* Stock DRIVE artwork for the action's mode key and its horizontal options. */
unsigned int FM_Drive_modeArtwork(unsigned int mode);
unsigned int FM_Drive_choiceArtwork(unsigned int mode, unsigned int key, unsigned int index);

int x70_drive_mode_register(const struct x70_drive_mode *mode);
/* Takes the mode's row out of the DRIVE screen until it registers again. */
void x70_drive_mode_unregister(const struct x70_drive_mode *mode);
const struct x70_drive_mode *x70_drive_mode_for_key(unsigned int key);
/* The inserted child key for a registered mode, or zero when it is not one. */
unsigned int x70_drive_virtual_key(const struct x70_drive_mode *mode);
/* Nonzero while the native DRIVE category tree owns the menu cursor. */
int x70_drive_active(void);
unsigned int x70_drive_commit_generation(void);
#endif
