#include "../../../include/fm_fast_clarity.h"

/* The live settings: IMAGE DISP. */
#define IMAGE_DISP (*(const volatile unsigned short *)(0x01AF2808u + 0xAAu))
#define IMAGE_DISP_CONTINUOUS 0x9Cu

extern const volatile unsigned int FM_FastClarityGuard[];      /* guard.generated.S: word 1 is the state */

enum FM_FastClarityState FM_FastClarity_state(void)
{
    return (enum FM_FastClarityState)FM_FastClarityGuard[1];
}

int FM_FastClarity_displayWaits(void) { return IMAGE_DISP == IMAGE_DISP_CONTINUOUS; }
