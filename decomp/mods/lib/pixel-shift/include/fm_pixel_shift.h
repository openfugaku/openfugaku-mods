/* Pixel shift in the camera: one press takes a set of single photos and moves the sensor by half a pixel between them, with the image stabilizer. A program on a computer makes one
 * picture out of them. FOCUS STACK takes such a set at each of several positions of the focus.
 *
 * The provider owns the whole run: what starts a set, the photos, the screens during it, the strip over the live view and the end after an error. The feature owns the choices, their
 * rows and where they are kept. With FM_PixelShift_OFF the camera behaves as stock. */
#ifndef FM_PIXEL_SHIFT_H
#define FM_PIXEL_SHIFT_H

#include <stdbool.h>

/* The numbers are stored on the card: never change what one of them means. */
enum FM_PixelShift_Start {
    FM_PixelShift_OFF,                      /* the shutter button is stock's at every position; a function button may still start a set */
    FM_PixelShift_ADV,                      /* the shutter button, with the drive dial on ADV. */
    FM_PixelShift_HDR,                      /* the same on HDR */
    FM_PixelShift_STARTS
};
enum { FM_PixelShift_INTERVALS = 5 };       /* extra time in front of every photo but the first: none, 1, 2, 5 and 15 s */
enum { FM_PixelShift_NEAR_FAR = 8,          /* the positions of the focus come from two points the user marks */
       FM_PixelShift_STACKS };              /* 0 none, 1 to 7: 2, 3, 5, 10, 15, 20 and 30 positions */
enum { FM_PixelShift_STEPS = 8 };           /* between two of these: 0.2, 0.5, 1, 2, 5, 10, 20 and 50 mm */

/* What a function button can do, at any position of the drive dial. */
enum FM_PixelShift_Button {
    FM_PixelShift_BUTTON_STRIP,             /* opens the strip with the intervals; with NEAR-FAR it marks a point */
    FM_PixelShift_BUTTON_SET,               /* takes one set; during a set it ends it */
    FM_PixelShift_BUTTON_STACK,             /* takes a focus stack as chosen; the same */
    FM_PixelShift_BUTTONS
};

struct FM_PixelShift_Options {
    unsigned char start, interval, stack, stack_step;
};

/* Once, at startup, before the camera takes its first photo.
 *
 * changed: called on a timer task, a moment after the user has chosen something and only while no set runs: a good time to save.
 * buttons: asked on the UI task at every pass of its loop: which function buttons do this. Bit n: the button whose function the camera keeps in the n-th of its properties for function
 * buttons, as lib/menu counts them. The provider takes the keys of these buttons in the shooting display itself. */
void FM_PixelShift_start(void (*changed)(void), unsigned int (*buttons)(enum FM_PixelShift_Button));

/* UI task: the camera's own way to a function button's action, for what has no key of its own: the touch gestures T-Fn1 to T-Fn4. */
void FM_PixelShift_press(enum FM_PixelShift_Button);

/* Any task. A choice counts from the next set on. */
struct FM_PixelShift_Options FM_PixelShift_options(void);
void FM_PixelShift_choose(struct FM_PixelShift_Options);       /* by the user: `changed` follows */
void FM_PixelShift_restore(struct FM_PixelShift_Options);      /* from the card */

/* false: as if OFF were chosen and no button had anything to do. The choices stay. */
void FM_PixelShift_allow(bool);

#endif
