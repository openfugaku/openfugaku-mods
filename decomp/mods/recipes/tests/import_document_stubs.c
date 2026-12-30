/* Host stubs for the catalog check: the stock settings tables and card
 * services the import path here never reaches (its decode is pure). */
#include <stddef.h>
extern void *malloc(size_t);
extern void free(void *);
#include <actions.generated.h>
#include <bindings.generated.h>

const char *x70_action_name(x70_action_t action) { (void)action; return 0; }
x70_action_t x70_action_from_name(const char *name) { (void)name; return (x70_action_t)0; }
fujimod_binding_t fujimod_binding_from_name(const char *name) { (void)name; return (fujimod_binding_t)0; }

void *x70_malloc(size_t n) { return malloc(n); }
void x70_free(void *p) { free(p); }

/* Not reached on the import path this check exercises. */
int FM_Cardio_endBatch(void) { return 0; }
int FM_CustomSetting_controlled(unsigned int s) { (void)s; return 0; }
int FM_CustomSetting_owner(unsigned int s) { (void)s; return 0; }
int FM_CustomSetting_isGlobal(unsigned int s) { (void)s; return 0; }
int FM_CustomSetting_current(unsigned int s, int *v) { (void)s; (void)v; return 0; }
int FM_CustomSetting_apply(unsigned int s, const int *v, int p) { (void)s; (void)v; (void)p; return 0; }
int FM_CustomSettings_apply(void) { return 0; }
int FM_CustomSettings_capture(void) { return 0; }
int FM_CustomSettings_differences(void) { return 0; }
int FM_CustomSettings_release(void) { return 0; }
int FM_CustomSettings_restore(void) { return 0; }
int FM_CustomSettings_snapshot(void) { return 0; }
int FM_NativeSettingsRequestSave(void) { return 0; }
void rx_catalog_ready(void) {}
int rx_isor_apply(void) { return 0; }
int rx_isor_get(void) { return 0; }
int rx_isor_pack(void) { return 0; }
int rx_isor_put(void) { return 0; }
int rx_save_slot(void) { return 0; }
int setp_apply_row_hook_stock(void) { return 0; }
int setp_effective_get_hook_stock(void) { return 0; }
__attribute__((weak)) long FM_Cardio_mediaEpoch(void) { return 0; }
int x70_menu_post(void) { return -1; }
int x70_settings_load_status(void) { return 0; }

volatile int rx_loaded = -1;
volatile int rx_active = -1;
volatile unsigned int rx_changed_mask;
volatile int FM_CustomSetting_global[64];
char recmenu_fsim_table[64], recmenu_drange_table[64], recmenu_wb_table[64];
char recmenu_highlight_table[64], recmenu_shadow_table[64], recmenu_stillcolor_table[64];
char recmenu_sharpness_table[64], recmenu_nr_table[64], recmenu_grain_table[64];
const unsigned int *const setp_conv_tables[] = {0};
