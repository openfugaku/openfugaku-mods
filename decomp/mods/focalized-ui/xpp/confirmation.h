#ifndef FM_XPP_FOCAL_CONFIRMATION_H
#define FM_XPP_FOCAL_CONFIRMATION_H

struct Focal_Row;

void xpp_focal_confirm_load(void);
void xpp_focal_confirm_named(const struct Focal_Row *row);
void xpp_focal_confirm_prepare(const void *table, unsigned int raw, void (*clear_owner)(void));
void xpp_focal_confirm_window(void);
int xpp_focal_confirm_accepted(void);
int xpp_focal_confirm_cancelling(void);
int xpp_focal_confirm_cancel_sent(void);
void xpp_focal_confirm_reset(void);
void xpp_focal_confirm_answer(int accepted);
int xpp_focal_native_dialog(void);

#endif
