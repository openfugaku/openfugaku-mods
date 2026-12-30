#ifndef FM_RECIPE_QR_XPP_PAGE_H
#define FM_RECIPE_QR_XPP_PAGE_H

/* page.c: the QR code page Focalized UI's root shows while it is visible. All calls are on the UI task. */
int FM_RecipeQr_visible(void);
void FM_RecipeQr_screen(void);
void FM_RecipeQr_close(void);

/* The page's source: open answers 1 when the page took it, 0 while an earlier page is still up or closing.
 * After a 1, present is called exactly once, also after the page closed: with the recipe's JSON, which it
 * compacts in place, or with 0 when there is none to show. */
int FM_RecipeQr_open(void);
void FM_RecipeQr_present(char *json, int length);
/* The same with the card film the recipe names, when that fits into the code. The page says what is missing. */
enum FM_RecipeQrMissing { FM_RECIPE_QR_WHOLE, FM_RECIPE_QR_NO_LUT, FM_RECIPE_QR_NO_FILM };
void FM_RecipeQr_presentBundle(char *json, int length,
                               const char *film_json, int film_len,
                               enum FM_RecipeQrMissing missing);

/* card_source.c: shows a recipe document of the SD card. */
void FM_RecipeQr_show(const char *folder, const char *file);

#endif
