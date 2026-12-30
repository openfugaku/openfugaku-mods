#ifndef FM_SCALED_CANVAS_RESZ_STOCK_H
#define FM_SCALED_CANVAS_RESZ_STOCK_H

/* resz.h's calls and registers on the X-T4 2.12: included by it alone. */
#define RESZ_ask ((int (*)(uint32_t, uint32_t))0x0127E350u)
#define RESZ_yield ((int (*)(uint32_t))0x0127E3A0u)
#define RESZ_take ((int (*)(void))0x020BFA2Cu)
#define RESZ_start ((int (*)(struct resz_pass *))0x020BFA54u)
#define RESZ_end ((int (*)(void))0x020C009Cu)
#define RESZ_give ((int (*)(void))0x020C00BCu)
#define RESZ_task ((uint32_t (*)(void))0x0127DC18u)
#define RESZ_wait ((int (*)(uint32_t, uint32_t *, uint32_t))0x0127DFD8u)
#define RESZ_notify ((int (*)(uint32_t, uint32_t))0x0127E0C8u)
#define RESZ_sleep ((void (*)(uint32_t))0x0127DC28u)            /* ticks of 10 ms */
#define RESZ_address(at) ((uint32_t)(uintptr_t)(at))            /* one and the same: the chain has looked at the mapping */
#define RESZ_REGISTER(offset) (*(volatile uint32_t *)(0xFFF7E000u + (offset)))
#define RESZ_INTERRUPT __attribute__((target("arm")))

/* Since the start of the kernel, modulo 2^32: the tick, and the timer that counts 540000 steps of 54 MHz down behind it. */
static uint32_t RESZ_microseconds(void)
{
    uint32_t tick, left = 0, tries = 0;
    do {
        tick = *(volatile uint32_t *)0x0005BB64u;
        (void)((int (*)(uint32_t, uint32_t *))0x0005A21Cu)(7, &left);
    } while (tick != *(volatile uint32_t *)0x0005BB64u && ++tries < 4);
    return tick * 10000u + (540000u - (left > 540000u ? 540000u : left)) / 54u;
}
#endif
