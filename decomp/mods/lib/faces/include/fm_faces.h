#ifndef FM_FACES_H
#define FM_FACES_H
#include <stdint.h>

/* The faces the camera detects in live view, and which of them is the main
 * face: the one stock's autofocus, exposure and face frames follow. */

enum {
    FM_FACES_MAX = 10,          /* the most faces a detection result holds */
    FM_FACES_CAMERA_CHOICE = -1 /* a chooser's answer: leave the choice to stock */
};

/* A face's center in the detector's units: 0 to FM_Faces_frameWidth() across
 * the frame, and the same scale down it. */
struct FM_Face {
    uint16_t x, y;
};

/* Picks the main face of one detection result: an index into faces, which
 * are in stock's order of preference, or FM_FACES_CAMERA_CHOICE. Runs on the
 * camera's own task at every result, also when count is 0: a few
 * microseconds, and it never waits. */
typedef int (*FM_FacesChooser)(const struct FM_Face *faces, unsigned int count);

/* One chooser at a time; 0 leaves every result to stock. */
void FM_Faces_setChooser(FM_FacesChooser chooser);

/* 1 while a chooser's answer is the main face of the latest result, with that
 * face's center in *face; 0 while stock chooses. Any task may call it, so
 * other code can follow the same person. */
int FM_Faces_chosen(struct FM_Face *face);

unsigned int FM_Faces_frameWidth(void);

#endif
