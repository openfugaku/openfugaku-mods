#ifndef RECIPES_RECEIVE_H
#define RECIPES_RECEIVE_H

/* RECEIVE BY SOUND: the acoustic receiver's payload as a recipe. The frame
 * decoder is the acoustic mod's; this decodes its TLV field list (acoustic
 * SPEC section 4) into the recipe file model, offers the review rows a Focal
 * page shows, and writes the recipe into RECIPES through the card API. */

#include <stdint.h>

/* Decodes `payload` (version 1 TLV, version 2 compact, or version 3 share)
 * into the reviewed recipe document and its rows. 0 on success; -22 when
 * it is not a payload of these versions or no field could be used. */
int recipes_receive_review(const uint8_t *payload, unsigned int length);
/* The same review for a recipe share URL (a scanned QR code's text). 0 on
 * success; -95 for a settings share URL (not imported here); -16 while the last
 * import's film is on its way to the card; -12 without memory; -22 when it is
 * not a share URL or its recipe has no usable field. */
int recipes_receive_review_url(const char *url, unsigned int length);

/* The reviewed recipe: its rows (a label and a value each) and its name. */
unsigned int recipes_receive_rows(void);
int recipes_receive_row(unsigned int index, char *label, unsigned int label_capacity,
                        char *value, unsigned int value_capacity);
const char *recipes_receive_name(void);

/* Writes the reviewed recipe to the card, named so it does not clash with a
 * recipe already there. 0 started; <0 the card op could not start (the same
 * codes recipes_create answers). */
int recipes_receive_import(void);
/* A bundle's film goes to the card first, and the recipe is queued once it is there. 1 while the film is on its way;
 * with 0, *result is 0 when the recipe is queued, or why it is not: -5 the card, -28 no free film number, or
 * FM_Recipes_importDocument's code. The page waits for this; the queued recipe is saved once the menu has closed. */
int recipes_receive_film_poll(int *result);
/* 1 while the write runs. With 0, *result is the card op's result (0 or a
 * recipes error code). */
int recipes_receive_poll(int *result);

/* 1 when this build can receive: the Focal page is linked and the card API
 * is ready to write a recipe. */
int recipes_receive_available(void);

/* The RECIPES page's rows were rebuilt (lib/menu dynamic pages). */
void xpp_menu_dynamic_refresh(void) __attribute__((weak));
/* Focal's screen for the row (focalized-ui's xt20_receive_by_sound.c). */
int FM_ReceiveBySound_available(void) __attribute__((weak));
int FM_ReceiveBySound_open(void) __attribute__((weak));
/* IMPORT RECIPE (the same screen with SOUND | QR CODE): 1 when QR is linked;
 * open in FM_RECIPE_IMPORT_QR (1) or FM_RECIPE_IMPORT_SOUND (0). */
int FM_RecipeImport_qrAvailable(void) __attribute__((weak));
int FM_RecipeImport_open(int mode) __attribute__((weak));
int FM_RecipeImport_openWhenShown(int mode) __attribute__((weak));

#endif
