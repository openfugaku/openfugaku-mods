/* Host driver for strong_tone.c: argv = mode dr_index highlight_option shadow_option film, 22 gain controls,
 * 9 curve segment exponents, 28 curve points. Prints the gain controls, the band bytes/halfwords after
 * edit_bands, then the 28 curve points after edit_curve, then whether edit_levels says STRONG. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../strong_tone.c"

void FM_FilmEngine_contribute(FM_FilmContribution *contribution) { (void)contribution; }

int main(int argc, char **argv)
{
    static unsigned char dev[0x400] __attribute__((aligned(8)));
    struct scan_options *o = (struct scan_options *)dev;
    struct configuration_export_fields *f = (struct configuration_export_fields *)dev;
    unsigned short gain[22];
    unsigned char bands[0x80], segments[9];
    unsigned short points[28];
    int i;
    FM_FilmLevels levels = {0};
    const FM_FilmStageEdit edit = {
        .development = dev, .levels = &levels, .gain = gain, .bands = bands, .segments = segments, .points = points
    };
    if (argc != 6 + 22 + 9 + 28) return 2;
    FM_Development_strongTone(atoi(argv[1]) == 3);
    f->value158 = atoi(argv[2]);
    o->option_0fc = atoi(argv[3]);
    o->option_100 = atoi(argv[4]);
    o->option_114 = atoi(argv[5]);
    for (i = 0; i < 22; ++i) gain[i] = (unsigned short)atoi(argv[6 + i]);
    for (i = 0; i < 9; ++i) segments[i] = (unsigned char)atoi(argv[28 + i]);
    for (i = 0; i < 28; ++i) points[i] = (unsigned short)atoi(argv[37 + i]);
    memset(bands, 0xa5, sizeof bands);
    edit_gain(&edit);
    edit_bands(&edit);
    edit_curve(&edit);
    edit_levels(&edit);
    for (i = 0; i < 22; ++i) printf("%u ", gain[i]);
    printf("\n");
    for (i = 0; i < 4; ++i) printf("%u ", bands[0x5c + i]);
    for (i = 0; i < 5; ++i) printf("%d %u ", *(short *)(bands + 0x60 + 4*i), *(unsigned short *)(bands + 0x62 + 4*i));
    printf("\n");
    for (i = 0; i < 28; ++i) printf("%u ", points[i]);
    printf("\n%d\n", levels.strong_range);
    return 0;
}
