/* The optical viewfinder's bright frame follows an added ratio on the X-Pro3 2.00 (README.md,
 * "X-Pro3 2.00"). Addresses below are the X-Pro3's.
 *
 * The frame calculator 0x1fe3b40(mode, ...) works out the bright frame from the sensor frame's
 * half-width and half-height in millimetres (11.815 and 7.875, scaled by (D - f) / f for the subject
 * distances 2000 and 65535). The OVF frame layer 0x358b014 runs it in mode 3 through 0x1f85478, and
 * 0x1fe45b0 runs it in modes 0 and 2. Each result comes from bright_frame_project (0x1fe3754), which
 * takes single floats in core registers: r0 is the 24-byte result, r1 the distance, r2 the half-width
 * and r3 the half-height. The calculator makes all 15 of its calls, and nothing else calls it.
 * Before every call the calculator picks the half-sizes by the camera's own aspect (eAspect +0x70
 * of the INPUT copy bright_frame_input points to, read at 0x1fe3d28, 0x1fe3e78, 0x1fe3fd8,
 * 0x1fe4158 and 0x1fe4400):
 *   - 3:2 passes both half-sizes;
 *   - 16:9 multiplies the half-height by 0.8455;
 *   - 1:1 passes the half-height for both.
 *
 * An added ratio keeps eAspect at 3:2 (still-crop crops the JPEG), so the finder would show the whole
 * 3:2 frame. The hook makes the change stock makes for its own ratios: at a native 3:2 in stills it
 * scales the two half-sizes to the ratio's centered crop of the 3:2 frame, then the projection runs.
 * The frame only ever shrinks on one axis, so it stays inside the stock 3:2 frame. 45x (#2103, card
 * 44r) hooks the same entry for its extra IMAGE SIZE ratios.
 *
 * The build uses -mfloat-abi=soft, so the scaling works on the single float's bits. Only a body
 * with the finder links this part. */
#include "x70mod.h"

#include "fm_hook.h"
#include "../../include/fm_picture_aspect.h"
#include "fm_aspect_bounds.h"

/* Target symbol: the pointer to the INPUT block the calculator reads its eAspect from (+0x70, 1 is
 * 3:2) and the projection its eRecordMode (+0, XP4_RECORD_MODE_MOVIE in movie). The block is a copy
 * that follows input_settings one frame computation later: in the emulator, while the ASPECT RATIO
 * list moved from 16:9 to 21:9, the calculator still applied 16:9 when input_aspect already read
 * 3:2, and a hook gated on input_aspect scaled the 16:9 frame again. The hook reads this copy, so
 * it scales only half-sizes stock passed as 3:2. */
extern const volatile unsigned char *volatile bright_frame_input;

/* A 3:2 frame in thousandths: the crop's sides over these stay below 2^12 (scale_single). */
enum { NATIVE_ASPECT_3_2 = 1, RECORD_MODE_MOVIE = XP4_RECORD_MODE_MOVIE, FRAME_WIDTH = 3000,
       FRAME_HEIGHT = 2000 };

/* bits * num / den for a positive normal single and 0 < num < den < 2^12; anything else is
 * returned unchanged. The top 20 bits of the significand times num fit 32 bits, and the
 * quotient keeps at least 18 significant bits before it is normalized. */
static unsigned int scale_single(unsigned int bits, unsigned int num, unsigned int den)
{
    unsigned int exponent = bits >> 23 & 0xffu, q;
    if (bits >> 31 || !exponent || exponent == 0xffu || !num || num >= den || den >= 1u << 12) return bits;
    q = (((bits & 0x7fffffu) | 0x800000u) >> 4) * num / den;
    while (q < 1u << 19 && exponent > 1u) {
        q <<= 1;
        --exponent;
    }
    if (q < 1u << 19) return bits;
    return exponent << 23 | (q << 4 & 0x7fffffu);
}

/* bright_frame_project(result, distance, half_width, half_height), all single floats. */
int bright_frame_project_hook(unsigned int *args)
{
    const volatile unsigned char *input = bright_frame_input;
    const struct FM_PictureAspect aspect = FM_PictureShape_aspect();
    struct FM_crop_rect crop;
    if (!input || input[XP4_INPUT_ASPECT_OFFSET] != NATIVE_ASPECT_3_2 || input[0] == RECORD_MODE_MOVIE ||
        !FM_aspect_bounds(&crop, aspect.width, aspect.height, FRAME_WIDTH, FRAME_HEIGHT, 1, 1))
        return 0;
    args[2] = scale_single(args[2], crop.width, FRAME_WIDTH);
    args[3] = scale_single(args[3], crop.height, FRAME_HEIGHT);
    return 0;
}

FM_HOOK_ENTRY_ARGS(bright_frame_project, bright_frame_project_hook);
