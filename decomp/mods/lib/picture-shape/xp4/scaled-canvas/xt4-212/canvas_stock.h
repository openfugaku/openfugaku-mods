#ifndef FM_SCALED_CANVAS_CANVAS_STOCK_H
#define FM_SCALED_CANVAS_CANVAS_STOCK_H

/* canvas.c's calls, and the row of stock's table that says an encode has ended, on the X-T4 2.12: included by it alone. */
#define POOL_take ((int (*)(struct name *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, struct entry *))0x0219AFCCu)
#define POOL_find ((void (*)(struct name *, uint32_t, uint32_t, struct entry *))0x02199B30u)
#define POOL_give ((void (*)(struct name *, uint32_t, uint32_t, uint32_t))0x0219A194u)
#define POOL_LAYOUT (*(const volatile uint8_t *)0x0372D4E0u)
#define stock_encode_ended ((void (*)(uint8_t *))0x0401A438u)
#define PIXELS(address) ((uint8_t *)(address))
#define ENCODE_ENDED 0x0401C414u
#define STOCK_ENCODE_ENDED 0x0401A438u
#endif
