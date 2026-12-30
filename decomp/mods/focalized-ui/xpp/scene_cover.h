#ifndef FM_XPP_FOCAL_SCENE_COVER_H
#define FM_XPP_FOCAL_SCENE_COVER_H

#include "xpp_menu_lists.h"
#include "tap_navigation.h"

enum { XPP_FOCAL_PENDING_Q_MS = 5000 };

extern unsigned int xpp_focal_open;
extern unsigned int xpp_focal_hidden;
extern unsigned int xpp_focal_stock_seen;
extern unsigned int xpp_focal_fn_closing;
extern unsigned int xpp_focal_pending;
extern unsigned int xpp_focal_pending_ms;
extern unsigned int xpp_focal_q_mode;
int xpp_focal_q_reopen_due(void);
int xpp_focal_input_ready(void);
int xpp_focal_qedit_at(const void *table, unsigned int key);
int xpp_focal_route_entry_due(void);
int xpp_focal_qedit_can_enter(const void *table, unsigned int key);

void xpp_focal_native_handoff_begin(void);
void xpp_focal_arrival_begin(void);
void xpp_focal_arrival_update(void);
int xpp_focal_fn_entry_selector(const void *table, unsigned int key);
void xpp_focal_entry_begin(const void *fn_table, unsigned int fn_key);
void xpp_focal_entry_end(void);
void xpp_focal_entry_arm_q(void);
void xpp_focal_entry_cancel(void);
void xpp_focal_entry_update(void);
int xpp_focal_entry_waits_fn(void);

#endif
