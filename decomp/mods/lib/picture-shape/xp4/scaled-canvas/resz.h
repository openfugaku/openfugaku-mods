#ifndef FM_SCALED_CANVAS_RESZ_H
#define FM_SCALED_CANVAS_RESZ_H

#include <stdint.h>

/* The camera's resize engine (RESZ, 0xFFF7E000), through the four stock calls with which playback centers a scaled picture on
 * its canvas (X-T4 2.12, 0x02269284): take it, start a pass, end it, give it back. Packed Y0 Y1 Cb Cr in and out.
 *
 * Stock's calls have no limits of their own: the take waits for semaphore 3 for ever, the start goes round for ever on an
 * address or a pitch it does not like, and the end waits for an engine that is still at work. engine.c asks and looks
 * before each of them. */

/* The start's argument, as stock reads it. It writes the two steps. */
struct resz_pass {
    uint32_t source, target;
    uint32_t source_width, source_height, target_width, target_height;
    uint32_t source_pitch, target_pitch;        /* in pixels */
    void (*ended)(void);                        /* from the engine's interrupt */
    uint8_t formats[4];                         /* 0: packed 4:2:2 */
    uint32_t step_x, step_y;
};

enum { RESZ_SEMAPHORE = 3, RESZ_FLAG = 0x10, RESZ_IDLE = 0x01000100, RESZ_TRANSFERS = 1u << 28 };

#ifdef FM_SCALED_CANVAS_HOST_TEST
int RESZ_ask(uint32_t semaphore, uint32_t milliseconds);        /* 0: we have it */
int RESZ_yield(uint32_t semaphore);
int RESZ_take(void);
int RESZ_start(struct resz_pass *pass);
int RESZ_end(void);
int RESZ_give(void);
uint32_t RESZ_task(void);
int RESZ_wait(uint32_t flags, uint32_t *seen, uint32_t milliseconds);   /* 0: one of the task's flags came, and is taken away */
int RESZ_notify(uint32_t task, uint32_t flags);
void RESZ_sleep(uint32_t ticks);
uint32_t RESZ_microseconds(void);
uint32_t RESZ_address(const volatile void *at);          /* the bus's name for it */
extern volatile uint32_t resz_fake_registers[0x120 / 4];
#define RESZ_REGISTER(offset) resz_fake_registers[(offset) / 4]
#define RESZ_INTERRUPT
#else
#include "xt4-212/resz_stock.h"
#endif

#endif
