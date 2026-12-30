/* The diagnostic service's attach fill, with the mods' ranges kept. */
#include <stdint.h>
#include <stdio.h>

enum { START = 0x5522000, BYTES = 0x3320000 };
/* Stock's, as service_fill.c links them. */
volatile unsigned char ui_mode;
volatile int bulk_zero_ready;
unsigned int *const service_fill_info[4] = {0, 0, (unsigned int *)(uintptr_t)START, 0};
char service_attach_fill_call[4];
extern volatile unsigned int FM_serviceFills;
void FM_ServiceFill_attach(void);

static unsigned int stock_calls, count, spans[8][2];
unsigned int service_fill_bytes(void) { return BYTES; }
void service_attach_fill(void) { ++stock_calls; }
void stock_fill_words(unsigned int *to, unsigned int value, unsigned int words)
{
    const unsigned int at = (unsigned int)(uintptr_t)to;
    if (value != 0xffffffffu || count >= 8) { count = 99; return; }
    spans[count][0] = at;
    spans[count++][1] = at + words * 4u;
}

static int failures;
#define EXPECT(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); ++failures; } } while (0)

int main(void)
{
    /* Before the mods run, and outside REC, PLAY and their menus: stock's own. */
    ui_mode = 4; FM_ServiceFill_attach(); EXPECT(stock_calls == 1 && !count);
    bulk_zero_ready = 1;
    ui_mode = 2; FM_ServiceFill_attach(); EXPECT(stock_calls == 2 && !count);
    ui_mode = 7; FM_ServiceFill_attach(); EXPECT(stock_calls == 3 && !count);
    for (unsigned int mode = 3; mode <= 6; ++mode) {
        count = 0;
        ui_mode = (unsigned char)mode;
        FM_ServiceFill_attach();
        EXPECT(stock_calls == 3 && count == 3 && FM_serviceFills == mode - 2);
        EXPECT(spans[0][0] == START && spans[0][1] == 0x5700000);
        EXPECT(spans[1][0] == 0x5900000 && spans[1][1] == 0x7051000);
        EXPECT(spans[2][0] == 0x738b000 && spans[2][1] == START + BYTES);
    }
    return failures != 0;
}
