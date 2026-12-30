#ifndef FOCAL_NUMBER_PAD_H
#define FOCAL_NUMBER_PAD_H

#include <stdint.h>

/* A number pad down the right edge of the screen for typing a value
 * instead of stepping to it: its name, the typed text and the range over
 * 7 8 9 / 4 5 6 / 1 2 3 / ± 0 . / delete, OK. The D-pad and dial move
 * between keys, OK presses one, BACK puts the value back. The first digit
 * replaces the value shown. */
struct Focal_NumberPadDelegate {
    /* OK with a number typed: it, within the range, to the nearest step. */
    void (*done)(void *context, float value);
    /* BACK, or OK with nothing typed. */
    void (*dismiss)(void *context);
    void (*dismissed)(void *context);
};

struct Focal_NumberPadProps {
    uint32_t id;
    const char *name;
    /* The value as the pad opens; typing starts again on each opening. */
    float value, minimum, maximum, step;
    unsigned char decimals, presented;
    const struct Focal_NumberPadDelegate *delegate;
    void *context;
};

/* Key `at` (0..13) after pressing up (0), down (1), left (2) or right (3). */
unsigned int Focal_NumberPad_step(unsigned int at, unsigned int direction);
/* `text` after pressing key `at` (0..12): digits, ± (9), . (11) and delete
 * (12); `fresh` text is replaced by the first digit. At most `capacity`
 * bytes including the terminator. */
void Focal_NumberPad_type(char *text, unsigned int capacity, int fresh, unsigned int at,
                          int decimals);
/* The typed text as a number; 0 while it is not one yet. */
int Focal_NumberPad_value(const char *text, float *value);

void Focal_NumberPad(struct Focal_NumberPadProps props);
#define FOCAL_NUMBER_PAD(...) Focal_NumberPad((struct Focal_NumberPadProps){__VA_ARGS__})

#endif
