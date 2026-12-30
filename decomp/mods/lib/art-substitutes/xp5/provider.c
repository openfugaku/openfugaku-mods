/* X-Processor 5 artwork substitution (NOTES.md). */
#include <stdint.h>

#include "api.h"
#include "fm_event.h"
#include "fm_hook.h"
#include "../include/fm_art_substitutes.h"

FM_EVENT_DEFINE(FM_StockArtAsked);

static const void *look_up(uint64_t id)
{
    const void *art = 0;
    FM_StockArtAsked_emit(&(struct FM_StockArtAsked){id, &art});
    return art ? art : FM_STOCK(xm5_get_ico_ptr)(id);
}

FM_HOOK_ENTRY(xm5_get_ico_ptr, look_up);
