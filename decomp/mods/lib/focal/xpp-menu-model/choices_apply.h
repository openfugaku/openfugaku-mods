/* focal/xpp-menu-model's choices, shared by choices.c and the body's apply
 * (choices_apply_rows.c or choices_apply_setparam.c, chosen per body by lib.json). */
#ifndef FOCAL_XPP_CHOICES_APPLY_H
#define FOCAL_XPP_CHOICES_APPLY_H

#define MENUCOM_DISABLED 2 /* menucom_request's answer for an item that is not offered */

/* Stock record mode (INPUT eRecordMode): the availability tables are indexed by it, not by the
 * UI mode. */
extern volatile unsigned char input_record_mode;
extern int menucom_request(unsigned int property, unsigned int item);
extern int avail_is_allowed(unsigned int mode, unsigned int property, unsigned int value);
/* A mod's extra key of a stock row stands on its like key in the stock availability and
 * dependency checks, as in the stock menu (lib/menu-stock-choices). */
extern void xpp_menu_stock_like(unsigned int property, unsigned int *key) __attribute__((weak));

static inline unsigned int like_key(unsigned int property, unsigned int key)
{
    if (xpp_menu_stock_like) xpp_menu_stock_like(property, &key);
    return key;
}

#endif
