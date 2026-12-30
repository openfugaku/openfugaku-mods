/* XPP drive-dial modes supplied by a mod such as ASTRO. */
#ifndef FUJIMOD_DRIVE_MODES_H
#define FUJIMOD_DRIVE_MODES_H

/* Register a selectable drive-dial value. Names are lowercase identifiers and
 * captions are shown in BUTTON/DIAL SETTING. Both callbacks run on the UI
 * task. Enter follows the stock S baseline; leave runs before the next stock
 * drive position is posted. Returns zero, -22 for invalid input, -17 for a
 * duplicate name, or -28 when all mode slots are used. */
int bindings_drive_mode_register(const char *name, const char *caption,
                                 void (*enter)(void), void (*leave)(void));

/* The same on another stock baseline: "s" (one frame a press) or "ch" (a burst
 * while the shutter is held). Stock runs that drive while the mode is entered.
 * Returns -22 for a baseline that is no selectable stock drive value. */
int bindings_drive_mode_register_on(const char *name, const char *caption, const char *baseline,
                                    void (*enter)(void), void (*leave)(void));

/* A stock drive value carries a registered mode: wherever the dial selects
 * `value` ("BKT1", "BKT2"), as its own position or a remapped one, the mode is
 * entered on its baseline instead. A null mode gives the value back to stock.
 * A change applies on the UI task once REC is without a menu. Returns 0, or -22
 * for a value that is no stock drive value or a mode that is not registered. */
int bindings_drive_value_carry(const char *value, const char *mode);

/* True only while this registered mode is selected by the physical dial and
 * its enter callback has run. */
int bindings_drive_mode_active(const char *name);

/* Current physical drive-dial position index, or -1 when it is unknown. */
int bindings_drive_dial_position(void);

#endif
