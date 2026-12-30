#include <stddef.h>

#include "fm_event.h"
#include "../../include/fm_stock_aspect.h"
#include "include/fm_stock_aspect_saved.h"
#include "picture_shape_xp5_stock_aspect_target.generated.h"

FM_EVENT_DEFINE(FM_StockAspectApply);

extern void fuji_copy(void *to, const void *from, size_t bytes);

unsigned int FM_StockAspectApply_code(unsigned int requested, uint64_t caller);

/* Reached from the thunk in arch/aarch64/hooks.S. */
unsigned int FM_StockAspectApply_code(unsigned int requested, uint64_t caller)
{
    unsigned int code = requested;
    FM_StockAspectApply_emit(&(struct FM_StockAspectApply){requested, &code, caller});
    return code;
}

void FM_StockAspectSettings_copy(void *record, const void *store, size_t bytes);
void FM_StockAspectCustom_copy(void *record, const void *store, size_t bytes);

/*
 * Each stands in for the copy of the settings store into the record stock then
 * appends to flash: the main settings, and the custom settings C1-C7. The store
 * in RAM keeps the aspect in use, which stock's lists write on every highlight
 * step and apply back.
 */
void FM_StockAspectSettings_copy(void *record, const void *store, size_t bytes)
{
    fuji_copy(record, store, bytes);
    FM_StockAspectSaved_filter(record, PICTURE_SHAPE_XP5_STOCK_ASPECT_ASPECT_JOURNAL_OFFSETS,
                               PICTURE_SHAPE_XP5_STOCK_ASPECT_ASPECT_JOURNAL_OFFSETS_COUNT);
}

void FM_StockAspectCustom_copy(void *record, const void *store, size_t bytes)
{
    fuji_copy(record, store, bytes);
    FM_StockAspectSaved_filter(record, PICTURE_SHAPE_XP5_STOCK_ASPECT_ASPECT_CUSTOM_OFFSETS,
                               PICTURE_SHAPE_XP5_STOCK_ASPECT_ASPECT_CUSTOM_OFFSETS_COUNT);
}
