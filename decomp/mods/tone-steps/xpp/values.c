/* TONE STEPS (x100f-212): half-step arithmetic. No firmware calls. */
#include "tone_steps_xpp.h"

int tone_steps_valid(int half) { return half >= TONE_STEPS_MIN && half <= TONE_STEPS_MAX; }
int tone_steps_under_value(int half) { return half / 2; }      /* C division truncates toward zero */
int tone_steps_key_of_value(int value) { return TONE_STEPS_KEY_ZERO - value; }
int tone_steps_value_of_key(unsigned int key)
{
    return key <= (unsigned int)(TONE_STEPS_MAX - TONE_STEPS_MIN) / 2u ? TONE_STEPS_KEY_ZERO - (int)key : 0;
}
int tone_steps_word(int half)
{
    if (!tone_steps_valid(half) || !(half & 1)) return 0;
    return (tone_steps_key_of_value(tone_steps_under_value(half)) + 1) << 8 | (half & 0xff);
}
int tone_steps_word_half(int word) { return (int)(signed char)(word & 0xff); }
int tone_steps_word_under(int word) { return (word >> 8) - 1; }
int tone_steps_word_other(int word)
{
    int half = tone_steps_word_half(word);
    return tone_steps_key_of_value(tone_steps_under_value(half) + (half > 0 ? 1 : -1));
}
int tone_steps_current_of(int word, unsigned int key)
{
    if (word && (unsigned int)tone_steps_word_under(word) == key) return tone_steps_word_half(word);
    return 2 * tone_steps_value_of_key(key);
}
void tone_steps_blend(unsigned short *out, const unsigned short *other, unsigned int count)
{
    unsigned int i;
    for (i = 0; i < count; ++i) out[i] = (unsigned short)(((unsigned int)out[i] + other[i] + 1u) >> 1);
}
