#include "../include/fm_jpeg_output.h"

#define DEMANDS 4
static FM_StillJpegDemand *demands[DEMANDS];

int FM_StillJpeg_registerDemand(FM_StillJpegDemand *demand)
{
    unsigned int i;
    for (i = 0; i < DEMANDS; ++i)
        if (!demands[i] || demands[i] == demand) {
            demands[i] = demand;
            return 1;
        }
    return 0;
}

/* stock's bytes or the largest demand, at most the ceiling; 0 (unsupported or disabled) stays 0. */
unsigned int FM_StillJpeg_demanded(unsigned int stock, unsigned int ceiling)
{
    unsigned int i, bytes = stock;
    for (i = 0; stock && i < DEMANDS && demands[i]; ++i) {
        unsigned int wanted = demands[i](stock);
        if (wanted > bytes)
            bytes = wanted;
    }
    return bytes > ceiling ? ceiling : bytes;
}
