#ifndef FM_STOCK_SETTINGS_CASES_H
#define FM_STOCK_SETTINGS_CASES_H

#include <assert.h>
#include <stdint.h>

struct FM_TestStockButtons {
    void *context;
    uint32_t (*read)(void *, unsigned int);
    void (*assign)(void *, unsigned int, uint32_t);
};

static inline void FM_TestStockButtonIsolation(const struct FM_TestStockButtons *buttons,
    uint32_t first_choice, uint32_t second_choice)
{
    assert(buttons->read(buttons->context, 0) != first_choice);
    uint32_t second_opening = buttons->read(buttons->context, 1);
    assert(second_opening != second_choice);
    buttons->assign(buttons->context, 0, first_choice);
    assert(buttons->read(buttons->context, 0) == first_choice);
    assert(buttons->read(buttons->context, 1) == second_opening);
    buttons->assign(buttons->context, 1, second_choice);
    assert(buttons->read(buttons->context, 1) == second_choice);
    assert(buttons->read(buttons->context, 0) == first_choice);
}

struct FM_TestStockPreview {
    void *context;
    uint32_t (*processing)(void *);
    void (*step)(void *, uint32_t);
    void (*witness)(void *);
    void (*cancel)(void *);
};

static inline void FM_TestStockPreviewOpenRestore(const struct FM_TestStockPreview *preview,
    uint32_t choice)
{
    uint32_t opening = preview->processing(preview->context);
    assert(opening != choice);
    preview->step(preview->context, choice);
    preview->witness(preview->context);
    assert(preview->processing(preview->context) == choice);
    preview->cancel(preview->context);
    preview->witness(preview->context);
    assert(preview->processing(preview->context) == opening);
}

#endif
