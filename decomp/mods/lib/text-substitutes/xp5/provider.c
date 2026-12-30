/* X-Processor 5 text substitution (NOTES.md). */
#include <stdint.h>

#include "api.h"
#include "fm_event.h"
#include "fm_hook.h"
#include "../include/fm_text_substitutes.h"

FM_EVENT_DEFINE(FM_StockTextAsked);

static const uint16_t *look_up(uint64_t id, uint32_t line)
{
    const uint16_t *text = 0;
    FM_StockTextAsked_emit(&(struct FM_StockTextAsked){id, line, &text});
    return text ? text : FM_STOCK(xm5_get_msg_line)(id, line);
}

FM_HOOK_ENTRY(xm5_get_msg_line, look_up);
