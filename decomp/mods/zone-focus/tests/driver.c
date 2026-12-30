/* Host driver for the depth-of-field math, the readout and the X70 lens model: prints one line per case;
 * test_dof.py checks them against floating-point formulas. */
#include <stdio.h>
#include "readout.h"
#include "fixed_lens.h"

int main(void)
{
    static const int pulses[] = {206, 100, -26, -57, -73, -77, -82, -93, -101, -110, -118, -119, -130};
    static const unsigned int n100[] = {280, 400, 560, 800, 1100, 1600};
    static const unsigned int coc[] = {8, 11, 12, 15, 16, 20};
    unsigned int p, n, c;

    for (p = 0; p < sizeof pulses / sizeof pulses[0]; p++)
        for (n = 0; n < sizeof n100 / sizeof n100[0]; n++)
            for (c = 0; c < sizeof coc / sizeof coc[0]; c++) {
                struct FM_DepthOfField zone;
                char meters[ZONE_TEXT], feet[ZONE_TEXT];

                FM_DepthOfField_limits(FM_FocusX70_distance(pulses[p]), FM_FOCUS_X70_FOCAL_TENTHS, n100[n], coc[c], &zone);
                zone_format_readout(meters, &zone, 0);
                zone_format_readout(feet, &zone, 1);
                printf("%d %u %u %u %u %u %u %d|%s|%s\n", pulses[p], n100[n], coc[c], zone.focus_mm,
                       zone.near_mm, zone.far_mm, zone.hyperfocal_mm, zone_at_hyperfocal(&zone), meters, feet);
            }
    {
        static const unsigned int mm[] = {300, 449, 995, 1500, 9949, 9950, 12400, 99499, 99500, 0, 304, 3047, 3048, 100580};
        char text[ZONE_TEXT];

        for (p = 0; p < sizeof mm / sizeof mm[0]; p++) {
            zone_format_distance(text, mm[p], 0);
            printf("m %u|%s", mm[p], text);
            zone_format_distance(text, mm[p], 1);
            printf("|%s|%u|%u\n", text, zone_scale_x(mm[p], 240), 0u);
        }
    }
    printf("coc %u %u %u %u\n", zone_enlarged_coc_um(20, 28, 28), zone_enlarged_coc_um(20, 28, 35),
           zone_enlarged_coc_um(20, 28, 50), zone_enlarged_coc_um(1, 28, 50));
    return 0;
}
