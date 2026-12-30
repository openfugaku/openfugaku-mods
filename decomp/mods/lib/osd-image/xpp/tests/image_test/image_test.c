/* Test mod for lib/osd-image on the X-T20 (../../../README.md, "X-Processor Pro"): a screen
 * overlay queues one 2x2 image (A,B,G,R words) at (osd_image_test_x, osd_image_test_y)
 * stretched to 48x48 on every pass while osd_image_test_shown is nonzero. Pixels are
 * bytes A,B,G,R, so opaque magenta is the word 0xff00ffff. */
#include "fm_event.h"
#include "x70mod.h"
#include "x70_osd_image.h"
#include "x70_screen_overlay.h"

X70_SHARED volatile unsigned int osd_image_test_shown, osd_image_test_x = 64, osd_image_test_y = 64;
X70_SHARED volatile unsigned int osd_image_test_paints, osd_image_test_queued;
/* 0: the 2x2 image stretched to 48x48; 1: a 48x48 image unstretched; 2: one solid row
 * (stride 0) of 48 pixels repeated over 48 rows. */
X70_SHARED volatile unsigned int osd_image_test_mode;
X70_SHARED volatile int osd_image_test_status = -2;
static const unsigned int magenta[4] = { 0xff00ffffu, 0xff00ffffu, 0xff00ffffu, 0xff00ffffu };

static unsigned int square[48 * 48];

static void paint(void)
{
    unsigned int mode = osd_image_test_mode, i, width = 2, stride = 2;
    const unsigned int *pixels = magenta;

    ++osd_image_test_paints;
    if (!osd_image_test_shown) return;
    if (mode) {
        for (i = 0; i < 48 * 48; i++) square[i] = magenta[0];
        pixels = square;
        width = 48;
        stride = mode == 1 ? 48 : 0;
    }
    if (x70_osd_image_in_group(1, (int)osd_image_test_x, (int)osd_image_test_y, pixels, width,
                               mode == 1 ? 48 : (mode == 2 ? 48 : 2), stride, 48, 48))
        ++osd_image_test_queued;
}

static void init(void) { osd_image_test_status = x70_screen_overlay_register(paint); }
FM_ON(FM_BootSettings, init);
