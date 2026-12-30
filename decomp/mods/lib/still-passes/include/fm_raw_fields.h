#ifndef FM_RAW_FIELDS_H
#define FM_RAW_FIELDS_H

/* The mod settings of a RAW conversion, packed into one word. */
enum FM_RawField { FM_RAW_CLARITY = 0, FM_RAW_CHROME = 4, FM_RAW_BLUE = 6, FM_RAW_HIGHLIGHT = 8, FM_RAW_SHADOW = 12,
                   FM_RAW_SMOOTH_SKIN = 16 };
enum { FM_RAW_DEFAULT = 5 };
enum { FM_RAW_VALUES_BITS = 18, FM_RAW_SMOOTH_SKIN_TAG = 0x1f06, FM_RAW_SMOOTH_SKIN_VERSION = 0x1000 };
static inline unsigned int FM_Xt20Raw_mask(enum FM_RawField field)
{
    return (field == FM_RAW_CLARITY || field == FM_RAW_HIGHLIGHT || field == FM_RAW_SHADOW) ? 15u : 3u;
}
static inline unsigned int FM_Xt20Raw_field(unsigned int values, enum FM_RawField field)
{
    return (values >> field) & FM_Xt20Raw_mask(field);
}
#endif
