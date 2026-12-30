#include "x70mod.h"
#include "x70_menu.h"
#include "x70_drive_modes.h"
#include "ui/render/ov48b_state.h"
#include "drive_modes_exr2_target.generated.h"
/* Each body's DRIVE settings, as its stock DRIVE renderer reads them. */
#define X70_DRIVE_SETTING DRIVE_MODES_EXR2_DRIVE_SETTING
#define X70_DRIVE_AE_BKT_SETTING DRIVE_MODES_EXR2_DRIVE_AE_BKT_SETTING
#define X70_DRIVE_ISO_BKT_SETTING DRIVE_MODES_EXR2_DRIVE_ISO_BKT_SETTING
#define X70_DRIVE_WB_BKT_SETTING DRIVE_MODES_EXR2_DRIVE_WB_BKT_SETTING
#define X70_DRIVE_ADV_SETTING DRIVE_MODES_EXR2_DRIVE_ADV_SETTING
/* The stock DRIVE tree's menu_tree_roots index and menu id: X70 0x80, X100T 0x77. */
#define X70_DRIVE_MENU DRIVE_MODES_EXR2_DRIVE_MENU_ROOT
#define X70_DRIVE_MODE_LIMIT 3u
#define X70_DRIVE_STOCK_ROWS 9u
#define X70_DRIVE_ROWS (X70_DRIVE_STOCK_ROWS + X70_DRIVE_MODE_LIMIT)
extern const struct x70_drive_mode *x70_drive_modes[X70_DRIVE_MODE_LIMIT];
extern unsigned int x70_drive_mode_count;
extern struct x70_menu_node x70_drive_root;
extern struct x70_menu_child x70_drive_children[X70_DRIVE_ROWS + 1];
extern const struct ov48b_layout x70_drive_packets[];
const struct x70_drive_mode *x70_drive_mode_for_key(unsigned int key);
const struct x70_drive_mode *x70_drive_selected_mode(void);
unsigned int x70_drive_selected_category(void);
void x70_drive_draw(void);
struct x70_menu_node *x70_drive_navigate_node(struct x70_menu_node *node);

int x70_drive_actions_register(void);
