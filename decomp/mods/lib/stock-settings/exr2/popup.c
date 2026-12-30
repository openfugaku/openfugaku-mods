/* Read stock popup captions and Q artwork from the resident source arrays. */
#include "fm_stock_settings_exr2_popup.h"
#include "fm_stock_action_facts.h"
#include <limits.h>
#include <string.h>

/* The checked native child row is a 32-bit key followed by a pointer. */
struct NativeChild { int key; const void *node; };

static struct NativeChild child_at(const void *children, unsigned int index)
{
    struct NativeChild child;
    memcpy(&child, (const unsigned char *)children + index * sizeof child, sizeof child);
    return child;
}

static unsigned int record_word(const void *records, unsigned int index, unsigned int word)
{
    unsigned int value;
    memcpy(&value, (const unsigned char *)records + index * FM_STOCK_POPUP_RECORD_BYTES + word * sizeof value,
        sizeof value);
    return value;
}

static int stock_popup_choice_count(const void *children,
                                    const void *records,
                                    unsigned int *count, int require_records)
{
    unsigned int index;

    if (!FM_STOCK_POPUP_RECORD_BYTES || !children || (require_records && !records)) return 0;
    for (index = 0; index <= FM_STOCK_SETTINGS_EXR2_POPUP_LIMIT; ++index) {
        struct NativeChild child = child_at(children, index);
        if (child.key == INT_MAX - 1) {
            if (child.node) return 0;
            *count = index;
            return 1;
        }
    }
    return 0;
}

static void q_artwork(const void *children,
                      const void *records,
                      unsigned int count, unsigned int key,
                      unsigned int *primary, unsigned int *secondary)
{
    unsigned int index;

    *primary = 0;
    *secondary = 0;
    if (!children || !records) return;
    for (index = 0; index < count; ++index) {
        if ((unsigned int)child_at(children, index).key == key) {
            *primary = record_word(records, index, 0);
            *secondary = record_word(records, index, 1);
        }
    }
}

static int read_context(const void *children,
                        const void *records,
                        const void *q_children,
                        const void *q_records,
                        unsigned int *count, unsigned int *q_count)
{
    *q_count = 0;
    if (!stock_popup_choice_count(children, records, count, 1)) return 0;
    if (!q_children && !q_records) return 1;
    if (!q_children || !q_records ||
        !stock_popup_choice_count(q_children, q_records, q_count, 1)) return 0;
    return 1;
}

static void read_choice(const void *children,
                        const void *records,
                        const void *q_children,
                        const void *q_records,
                        unsigned int q_count, unsigned int index,
                        struct FM_StockSettingsExr2PopupChoice *choice)
{
    unsigned int caption = record_word(records, index, 1);
    choice->key = (unsigned int)child_at(children, index).key;
    choice->caption = caption ? caption : record_word(records, index, 0);
    q_artwork(q_children, q_records, q_count, choice->key, &choice->primary,
              &choice->secondary);
}

int FM_StockSettingsExr2_popupCount(const void *children,
                                    const void *records,
                                    const void *q_children,
                                    const void *q_records)
{
    unsigned int count, q_count;

    if (!read_context(children, records, q_children, q_records, &count,
                      &q_count))
        return FM_STOCK_SETTINGS_EXR2_POPUP_INVALID;
    return (int)count;
}

int FM_StockSettingsExr2_popupDimensions(
    const void *children,
    const void *records,
    const void *q_children,
    const void *q_records,
    unsigned int *count, unsigned int *q_count)
{
    if (!count || !q_count ||
        !read_context(children, records, q_children, q_records, count,
                      q_count))
        return FM_STOCK_SETTINGS_EXR2_POPUP_INVALID;
    return 1;
}

int FM_StockSettingsExr2_popupReadAtCached(
    const void *children,
    const void *records,
    const void *q_children,
    const void *q_records, unsigned int count,
    unsigned int q_count, unsigned int index,
    struct FM_StockSettingsExr2PopupChoice *out)
{
    if (!FM_STOCK_POPUP_RECORD_BYTES || !out || !children || !records || count > FM_STOCK_SETTINGS_EXR2_POPUP_LIMIT ||
        q_count > FM_STOCK_SETTINGS_EXR2_POPUP_LIMIT ||
        ((q_children == 0) != (q_records == 0)) ||
        ((q_children == 0) != (q_count == 0)))
        return FM_STOCK_SETTINGS_EXR2_POPUP_INVALID;
    if (index >= count) return 0;
    read_choice(children, records, q_children, q_records, q_count, index, out);
    return 1;
}

int FM_StockSettingsExr2_popupReadAt(
    const void *children,
    const void *records,
    const void *q_children,
    const void *q_records, unsigned int index,
    struct FM_StockSettingsExr2PopupChoice *out)
{
    unsigned int count, q_count;

    if (!out || !read_context(children, records, q_children, q_records, &count,
                              &q_count))
        return FM_STOCK_SETTINGS_EXR2_POPUP_INVALID;
    return FM_StockSettingsExr2_popupReadAtCached(children, records, q_children,
        q_records, count, q_count, index, out);
}

int FM_StockSettingsExr2_popupRead(
    const void *children,
    const void *records,
    const void *q_children,
    const void *q_records,
    struct FM_StockSettingsExr2PopupChoice *out, unsigned int capacity)
{
    unsigned int count, q_count, index;

    if (!out || !read_context(children, records, q_children, q_records, &count,
                              &q_count))
        return FM_STOCK_SETTINGS_EXR2_POPUP_INVALID;
    if (capacity < count) return FM_STOCK_SETTINGS_EXR2_POPUP_CAPACITY;

    for (index = 0; index < count; ++index)
        read_choice(children, records, q_children, q_records, q_count, index,
                    &out[index]);
    return (int)count;
}
