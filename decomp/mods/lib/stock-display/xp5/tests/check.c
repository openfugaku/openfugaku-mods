/* The packet layout the provider publishes names the fields of the stock
 * widget record the draw reads (xs20-330 widget draw 0x04ea70f8). */
#include <stddef.h>
#include <stdint.h>
#include "fm_stock_display_packet.h"

struct widget {
    uint64_t flags;            /* +0x00 (halfword read) */
    uint64_t handle;           /* +0x08 */
    uint8_t unread_10[8];
    uint32_t kind;             /* +0x18 */
    int16_t x, y;              /* +0x1c, +0x1e */
    uint8_t clip_and_window[4];
    uint16_t width, height;    /* +0x24, +0x26 */
    uint8_t body[0x68 - 0x28];
};

_Static_assert(sizeof(struct widget) == FM_STOCK_DISPLAY_PACKET_BYTES, "record size");
_Static_assert(offsetof(struct widget, handle) == FM_STOCK_DISPLAY_PACKET_ID, "handle");
_Static_assert(offsetof(struct widget, kind) == FM_STOCK_DISPLAY_PACKET_KIND, "kind");
_Static_assert(offsetof(struct widget, width) == FM_STOCK_DISPLAY_PACKET_SIZE, "size word");
_Static_assert(offsetof(struct widget, height) == FM_STOCK_DISPLAY_PACKET_SIZE + 2, "height follows width");
_Static_assert(FM_STOCK_DISPLAY_PACKET_TYPE_WORD == 0, "the kind is not the first word");
#ifdef FM_STOCK_DISPLAY_PACKET_STYLE
#error "no style word is located for this record"
#endif

int main(void)
{
    struct widget record = { .kind = 0x11, .width = 7, .height = 9 };
    uint32_t size = *(uint32_t *)((unsigned char *)&record + FM_STOCK_DISPLAY_PACKET_SIZE);
    return size == (7u | 9u << 16) ? 0 : 1;
}
