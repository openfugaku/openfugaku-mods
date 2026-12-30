/* TONE STEPS on the X-Processor Pro (x100f-212): HIGHLIGHT and SHADOW TONE in half steps.
 * values.c has no firmware calls (tests/test_values.py compiles it on the host).
 */
#ifndef TONE_STEPS_XPP_H
#define TONE_STEPS_XPP_H

#define TONE_STEPS_AXES 2              /* 0 HIGHLIGHT, 1 SHADOW (the TONE CURVE item order) */
/* Values are in half units (+1 = +0.5). The stock range is whole steps -2..+4 (keys 0..6 = +4..-2,
 * setp_conv_tables[0x1ef]/[0x1f0] column 3 in tenths), so a half step lies in -1.5..+3.5. */
#define TONE_STEPS_MIN (-4)
#define TONE_STEPS_MAX 8
#define TONE_STEPS_KEY_ZERO 4

/* A half step rides on the stock value next to it toward zero (+1.5 on +1, -0.5 on 0): that whole value
 * is what stock stores (bank, NAND journal, C1-C7), and the imaging blend adds the other neighbor.
 * The state word of an axis (one aligned word, so the imaging workers read it whole):
 * 0 = none, else (under key + 1) << 8 | (half & 0xff). */
int tone_steps_valid(int half);                 /* inside -2..+4 */
int tone_steps_under_value(int half);           /* toward zero, whole steps */
int tone_steps_key_of_value(int value);         /* 4 - value */
int tone_steps_value_of_key(unsigned int key);  /* a key outside 0..6 reads as 0 */
int tone_steps_word(int half);                  /* 0 for a whole value */
int tone_steps_word_half(int word);
int tone_steps_word_under(int word);            /* the stock key it rides on */
int tone_steps_word_other(int word);            /* the key of the other neighbor */
/* Effective value (half units) of an axis whose stock key is `key` and state word `word`. */
int tone_steps_current_of(int word, unsigned int key);
/* The two neighbor curves averaged and rounded half up (the X70 engine's rounding). */
void tone_steps_blend(unsigned short *out, const unsigned short *other, unsigned int count);

/* Counters (tests and the emulator): blends: merges blended; stale: merges whose slider was not the
 * half step's stock value (ignored); selects / clears / restores / dropped / saves; polls: timer ticks.
 * last_*: the last blended merge (family, shadow and highlight sliders, class, output). */
struct tone_steps_xpp {
    volatile int word[TONE_STEPS_AXES];
    unsigned int blends, stale, selects, clears, restores, dropped, saves, polls, refused;
    int last_family, last_shadow, last_highlight, last_cls;
    unsigned short last_out[22];
    int loaded_tenths[TONE_STEPS_AXES];
    int restore_state;              /* 0 waiting for the card's section, 1 restore to post, 3 posted, 2 settled */
    unsigned int calls;             /* merge entries (any caller) */
};
extern struct tone_steps_xpp tone_steps;

/* For TONE CURVE and recipes (weak there): the effective value of an axis in half units given its stock key,
 * and a choice in half units, applied on the ui task (stock key first, then the half step). */
int tone_steps_xpp_current(unsigned int axis, unsigned int key);
int tone_steps_xpp_select(unsigned int axis, int half);
#endif
