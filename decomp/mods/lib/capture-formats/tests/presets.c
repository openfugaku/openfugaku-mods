#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fm_capture_formats.h"

static void catalogs(void)
{
    static const unsigned short catalog[][2] = {FM_ASPECT_CATALOG(FM_ASPECT_PAIR)};
    static const unsigned short defaults[][2] = {FM_ASPECT_DEFAULTS(FM_ASPECT_PAIR)};
    static const unsigned short xp4[][2] = {FM_ASPECT_XP4(FM_ASPECT_PAIR)};
    static const unsigned short expected[][2] = {
        {17,6}, {65,24}, {239,100}, {47,20}, {37,20}, {16,9}, {3,2}, {4,3}, {5,4}, {7,6}, {1,1}
    };
    static const unsigned int enabled[] = {0,1,3,5,6,7,8,9,10};
    assert(sizeof catalog == sizeof expected && !memcmp(catalog, expected, sizeof catalog));
    assert(sizeof defaults / sizeof *defaults == 9 && sizeof xp4 / sizeof *xp4 == 11);
    assert(xp4[3][0] == 7 && xp4[3][1] == 3);
    assert(xp4[6][0] == 143 && xp4[6][1] == 100);
    for (unsigned int i = 0; i < 9; ++i) {
        assert(!memcmp(defaults[i], catalog[enabled[i]], sizeof *defaults));
        assert(!memcmp(defaults[i], xp4[i + (i >= 3) + (i >= 5)], sizeof *defaults));
    }
    for (unsigned int i = 0; i < 11; ++i) {
        unsigned short pair[2];
        assert(FM_CaptureFormats_aspect(i + 1, pair));
        assert(!memcmp(pair, catalog[i], sizeof pair));
    }
}

int main(void)
{
    catalogs();
    static const struct {
        const char *name;
        int index;
        int reserved;
        const char *key;
    } choices[] = {FM_CAPTURE_CHOICES};
    static const char *const stored[] = {"17-6", "65-24", "2-39-1", "2-35-1", "1-85-1", "16-9", "3-2", "4-3", "5-4", "7-6", "1-1", "custom"};
    assert(sizeof choices / sizeof choices[0] == sizeof stored / sizeof stored[0]);
    unsigned short pair[2];
    assert(!FM_CaptureFormats_aspect(FM_CAPTURE_CUSTOM + 1, pair));
    assert(FM_CaptureFormats_aspect(0, pair) && !pair[0] && !pair[1]);
    assert(FM_CaptureFormats_aspect(FM_CAPTURE_CUSTOM, pair) && pair[0] == 220 && pair[1] == 100);
    FM_CaptureFormats_custom((unsigned short[2]){4, 3});
    assert(FM_CaptureFormats_aspect(FM_CAPTURE_CUSTOM, pair) && pair[0] == 4 && pair[1] == 3);
    for (int i = 0; i < FM_CAPTURE_CUSTOM; ++i) {
        assert(choices[i].index == i + 1 && !strcmp(choices[i].key, stored[i]));
        if (i + 1 != FM_CAPTURE_CUSTOM) {
            assert(FM_CaptureFormats_aspect(i + 1, pair));
            double w, h;
            assert(sscanf(choices[i].name, "%lf:%lf", &w, &h) == 2);
            assert(w * pair[1] == h * pair[0]);
        }
    }
}
