/* Unloaded choice inventory for inline canvas settings. Values are observed,
 * never queried by calling guest code. The declared callback is the actual
 * screen inline_choice, and count is the consumer's compiled capacity. */
#ifndef X70_WALKTHROUGH_CANVAS_H
#define X70_WALKTHROUGH_CANVAS_H
#include "x70_canvas_host.h"
struct x70_walkthrough_inline {
    unsigned int owner, host, screen, row, callback, count, value_address;
    unsigned int values, stride, table_count, last_value;
};
#define X70_WALKTHROUGH_INLINE_LAYOUT \
const unsigned int x70_walkthrough_inline_layout[] \
__attribute__((used, aligned(4), section(".x70mod.walkthrough_inline_layout"))) = { \
    0x78575449u, 1, sizeof(struct x70_walkthrough_inline), \
    __builtin_offsetof(struct x70_canvas_screen, rows), \
    __builtin_offsetof(struct x70_canvas_screen, inline_choice) }
/* values=NULL means indexes 0..count-1. Otherwise table_count values are
 * read at values+i*stride; an optional final choice has last_value. */
#define X70_WALKTHROUGH_INLINE(name,host_,screen_,row_,callback_,count_,value_,values_,stride_,table_count_,last_) \
const unsigned int name = 0; \
static const struct x70_walkthrough_inline name##_walkthrough \
__attribute__((used, aligned(4), section(".x70mod.walkthrough_inline_choices"))) = { \
    (unsigned int)&name, (unsigned int)(host_), screen_, row_, (unsigned int)(callback_), \
    count_, (unsigned int)(value_), (unsigned int)(values_), stride_, table_count_, last_ }
#endif
