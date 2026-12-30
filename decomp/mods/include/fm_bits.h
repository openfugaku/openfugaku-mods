#ifndef FM_BITS_H
#define FM_BITS_H
/* Bit sets sized by their element count, so a set grows with the things it
 * names (recipe keys, custom settings, ...) instead of stopping at 32.
 *
 *   FM_BITS_DECLARE(recipe_keys, RECIPE_KEYS);   // struct recipe_keys
 *   struct recipe_keys present = {0};
 *   FM_BITS_SET(present, RECIPE_FILM);
 *   if (FM_BITS_TEST(present, RECIPE_FILM)) ...
 *
 * A set is a plain struct of 32-bit words, element i in bit i % 32 of word
 * i / 32, so its bytes read as one little-endian integer of any width (the
 * host tests read them that way). Element counts are compile-time constants;
 * every word is used, with at least one word for an empty set. */
#include <stdint.h>

#define FM_BITS_WORDS(count) ((count) > 0 ? ((count) + 31u) / 32u : 1u)
#define FM_BITS_DECLARE(tag, count) struct tag { uint32_t word[FM_BITS_WORDS(count)]; }
#define FM_BITS_COUNT_WORDS(set) ((unsigned int)(sizeof((set).word) / sizeof((set).word[0])))

static inline int fm_bits_test(const uint32_t *word, unsigned int index)
{
    return (int)((word[index >> 5] >> (index & 31u)) & 1u);
}

static inline void fm_bits_set(uint32_t *word, unsigned int index)
{
    word[index >> 5] |= 1u << (index & 31u);
}

static inline void fm_bits_clear(uint32_t *word, unsigned int index)
{
    word[index >> 5] &= ~(1u << (index & 31u));
}

static inline int fm_bits_any(const uint32_t *word, unsigned int words)
{
    unsigned int i;
    for (i = 0; i < words; ++i)
        if (word[i]) return 1;
    return 0;
}

static inline int fm_bits_intersect(const uint32_t *a, const uint32_t *b, unsigned int words)
{
    unsigned int i;
    for (i = 0; i < words; ++i)
        if (a[i] & b[i]) return 1;
    return 0;
}

static inline void fm_bits_zero(uint32_t *word, unsigned int words)
{
    unsigned int i;
    for (i = 0; i < words; ++i) word[i] = 0;
}

/* to |= from, to &= from, over `words` words. */
static inline void fm_bits_or(uint32_t *to, const uint32_t *from, unsigned int words)
{
    unsigned int i;
    for (i = 0; i < words; ++i) to[i] |= from[i];
}

static inline void fm_bits_and(uint32_t *to, const uint32_t *from, unsigned int words)
{
    unsigned int i;
    for (i = 0; i < words; ++i) to[i] &= from[i];
}

#define FM_BITS_TEST(set, index) fm_bits_test((set).word, (unsigned int)(index))
#define FM_BITS_SET(set, index) fm_bits_set((set).word, (unsigned int)(index))
#define FM_BITS_CLEAR(set, index) fm_bits_clear((set).word, (unsigned int)(index))
#define FM_BITS_ANY(set) fm_bits_any((set).word, FM_BITS_COUNT_WORDS(set))
#define FM_BITS_ZERO(set) fm_bits_zero((set).word, FM_BITS_COUNT_WORDS(set))
/* Both sets must be the same struct type. */
#define FM_BITS_INTERSECT(a, b) fm_bits_intersect((a).word, (b).word, FM_BITS_COUNT_WORDS(a))
#define FM_BITS_OR(to, from) fm_bits_or((to).word, (from).word, FM_BITS_COUNT_WORDS(to))
#define FM_BITS_AND(to, from) fm_bits_and((to).word, (from).word, FM_BITS_COUNT_WORDS(to))

#endif
