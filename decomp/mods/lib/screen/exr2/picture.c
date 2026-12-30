/* Stock display source; display_apply_saved_state describes YYCbCr. */
#include <stdint.h>
#include "../include/fm_screen_picture.h"
#include "drivers/display/display_input_state.h"
int FM_Screen_picture(struct FM_ScreenPicture *picture)
{
    /* The X70's saved scanout registers (display_apply_saved_state at
     * 0x962d54) describe the stock-owned YYCbCr main-picture surface. */
    const unsigned int engine = FM_Screen_activeEngine();
    if (!picture || engine >= 2) return 0;
    const volatile unsigned int *saved = (const void *)&display_saved_bank.contexts[engine];
    if (!(saved[0] & 1)) return 0;
    const unsigned int size = saved[0x38 / 4], source = saved[0x3c / 4], padding = saved[0x40 / 4];
    const unsigned int width = (size >> 16) + 1, height = (size & 0xffff) + 1;
    const unsigned int address = source & ((1u << 30) - 1u);
    if (source >> 30 > 1 || !address || (address & 3) || (padding & ~0xfffu) ||
        width < 64 || width > 4096 || height < 32 || height > 2160 || (width & 1)) return 0;
    *picture = (struct FM_ScreenPicture){
        (const volatile unsigned char *)(uintptr_t)address, width, height, padding, size, source};
    return 1;
}

