#ifndef FM_RAW_EFFECTS_H
#define FM_RAW_EFFECTS_H

/* FILM EFFECTS of the next RAW conversions as the RAW editor asks for them, in the mods' own setting
 * values. While a request is set the effect passes of a conversion use it instead of the shooting
 * settings, which are never written; without one (stock's RAW CONVERSION) they keep reading those. */
struct FM_RawEffects {
    unsigned char halation, halation_color, halation_size;
    unsigned char mist, mist_type;
    unsigned char leaks, leaks_color, leaks_expired;
    unsigned char vignette, rolloff;
    unsigned int leak_seed;         /* nonzero: the same leak in the preview and the saved JPEG */
};

static inline int FM_RawEffects_equal(const struct FM_RawEffects *a, const struct FM_RawEffects *b)
{
    return a->halation == b->halation && a->halation_color == b->halation_color &&
        a->halation_size == b->halation_size && a->mist == b->mist && a->mist_type == b->mist_type &&
        a->leaks == b->leaks && a->leaks_color == b->leaks_color && a->leaks_expired == b->leaks_expired &&
        a->vignette == b->vignette && a->rolloff == b->rolloff && a->leak_seed == b->leak_seed;
}

#endif
