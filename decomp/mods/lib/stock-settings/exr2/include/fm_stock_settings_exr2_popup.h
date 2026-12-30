#ifndef FM_STOCK_SETTINGS_EXR2_POPUP_H
#define FM_STOCK_SETTINGS_EXR2_POPUP_H

#define FM_STOCK_SETTINGS_EXR2_POPUP_LIMIT 999u

struct FM_StockSettingsExr2PopupChoice {
    unsigned int key;
    unsigned int caption;
    unsigned int primary;
    unsigned int secondary;
};

enum FM_StockSettingsExr2PopupResult {
    FM_STOCK_SETTINGS_EXR2_POPUP_INVALID = -1,
    FM_STOCK_SETTINGS_EXR2_POPUP_CAPACITY = -2
};

/* Read a flat stock popup in display order, joining its Q artwork by value key.
 * Returns the number of choices or a negative FM_STOCK_SETTINGS_EXR2_POPUP_* result. */
int FM_StockSettingsExr2_popupRead(const void *children,
                        const void *records,
                        const void *q_children,
                        const void *q_records,
                        struct FM_StockSettingsExr2PopupChoice *out,
                        unsigned int capacity);
int FM_StockSettingsExr2_popupCount(const void *children,
                         const void *records,
                         const void *q_children,
                         const void *q_records);
int FM_StockSettingsExr2_popupDimensions(const void *children,
                              const void *records,
                              const void *q_children,
                              const void *q_records,
                              unsigned int *count, unsigned int *q_count);
int FM_StockSettingsExr2_popupReadAt(const void *children,
                           const void *records,
                           const void *q_children,
                           const void *q_records,
                           unsigned int index,
                           struct FM_StockSettingsExr2PopupChoice *out);
/* Fast indexed read using dimensions validated and cached by the caller. */
int FM_StockSettingsExr2_popupReadAtCached(
    const void *children,
    const void *records,
    const void *q_children,
    const void *q_records, unsigned int count,
    unsigned int q_count, unsigned int index,
    struct FM_StockSettingsExr2PopupChoice *out);

#endif
