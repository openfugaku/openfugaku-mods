/* Early EXR II selector sampling. Stage 2 owns
 * the idle converter only until stock starts its input tasks. */
#include <string.h>

struct down_input {
    char firmware[16];
    unsigned short channel, low, high;
};
#include "down.generated.h"

#define ADC(offset) (*(volatile unsigned int *)(FM_ADC_BASE + (offset)))

static int sample_down(const struct down_input *input)
{
    unsigned int mask = 1u << input->channel;
    unsigned int remaining, sample;
    volatile unsigned int settle;
    int held = 0;

    /* Use the stock continuous mode for one completed scan. No RTOS timer
     * exists yet. Bound both settling delays and the wait for completion. */
    ADC(0) = 0x8000;
    for (settle = 0; settle < 256; ++settle) {}
    ADC(4) = 8;
    ADC(8) = mask;
    ADC(0x0c) = 0xff0b0005;
    ADC(0x28) = 0x10;
    ADC(0) = 0x8004;
    for (settle = 0; settle < 512; ++settle) {}
    ADC(0) = 0x8005;
    for (remaining = 100000; remaining; --remaining) {
        if (ADC(0x24) & mask) {
            sample = ADC(0x30 + 4 * input->channel) & 0xffffu;
            ADC(0x24) = mask;
            held = input->low <= sample && sample <= input->high;
            break;
        }
    }
    ADC(0) = 0x8000;
    return held;
}

int fm_stage2_down_held(const char *firmware)
{
    unsigned int i;
    for (i = 0; i < sizeof down_inputs / sizeof down_inputs[0]; ++i)
        if (strcmp(firmware, down_inputs[i].firmware) == 0)
            return sample_down(&down_inputs[i]);
    return 0;
}
