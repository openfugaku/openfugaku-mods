#ifndef X70_QFN_BACKEND_H
#define X70_QFN_BACKEND_H
/* Target-selected native controller entry for a consumed binding press. */
int x70_qfn_native_open_picker(unsigned int menu);
/* Native Fn slot for this physical key, or -1 under stock routing policy. */
int x70_qfn_native_button(unsigned int key);
/* Typed physical-selector registration status, checked before binding tables. */
extern int x70_qfn_native_input_status;
struct state_info;
int x70_qfn_fn_panel_query(struct state_info *report);
#endif
