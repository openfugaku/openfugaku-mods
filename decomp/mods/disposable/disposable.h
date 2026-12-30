#ifndef DISPOSABLE_H
#define DISPOSABLE_H

#include "roll.h"
#include "x70_settings.h"

/* DISPOSABLE's parts: the roll and what keys do in it (roll.c, keys.c: no
 * camera in them), the saved roll (settings.c), the roll on the camera
 * (session.c) and the menu (menu.c). */
extern struct roll disposable;
extern struct x70_settings_file disposable_settings;

/* settings.c: an SD card's roll replaced this one. The settings' task. */
void disposable_loaded(void);

/* The rest is for the UI task. */

/* The menu changed the roll: it is saved, and what shows follows. */
void disposable_changed(void);
/* The roll's recipe was chosen: it is applied once shooting is idle. */
void disposable_recipe_chosen(void);
/* START NEW ROLL: selects the roll's recipe, then the roll runs; a recipe
 * that is refused leaves the roll there was. */
void disposable_start_roll(void);
void disposable_resume_roll(void);
/* END ROLL & RESET. */
void disposable_reset_roll(void);

#endif
