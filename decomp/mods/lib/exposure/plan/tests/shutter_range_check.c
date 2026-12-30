#include <assert.h>
#include "fm_shutter_range.h"

static void holds(struct FM_ShutterRange range, int limit, short tv, short gain, short tv_after, short gain_after)
{
    /* Stock repeats decisions: a second pass changes nothing, and still owes what it could not give. */
    const int owed = gain + (tv_after - tv) - gain_after;
    for (int pass = 0; pass < 2; ++pass) {
        assert(FM_Exposure_holdShutter(&range, limit, &tv, &gain) == (pass ? 0 : owed));
        assert(tv == tv_after && gain == gain_after);
    }
}

int main(void)
{
    const struct FM_ShutterRange any = FM_SHUTTER_ANY;
    struct FM_ShutterRange range = any, reverse = any;

    FM_Exposure_limitShutter(&range, 500, 700);
    FM_Exposure_limitShutter(&range, 558, 800);
    FM_Exposure_limitShutter(&reverse, 558, 800);
    FM_Exposure_limitShutter(&reverse, 500, 700);
    assert(range.slowest == 558 && range.fastest == 700);
    assert(reverse.slowest == 558 && reverse.fastest == 700);

    holds(any, 400, 600, 100, 600, 100);
    holds(range, 400, 600, 100, 600, 100);                                 /* already inside */
    holds((struct FM_ShutterRange){558, 558}, 400, 664, 200, 558, 94);     /* slower, less gain */
    holds((struct FM_ShutterRange){690, 690}, 400, 664, 200, 690, 226);    /* faster, more gain */
    holds((struct FM_ShutterRange){558, 558}, 400, 664, 40, 558, 0);       /* too bright */
    holds((struct FM_ShutterRange){758, 758}, 220, 664, 200, 758, 220);    /* too dark */
    holds((struct FM_ShutterRange){758, 758}, 220, 664, 250, 758, 250);    /* stock past the limit */
    holds((struct FM_ShutterRange){650, 650}, 220, 664, 250, 650, 236);    /* past it, moving back in */
    holds((struct FM_ShutterRange){558, 558}, 400, 664, -10, 558, -10);
    holds((struct FM_ShutterRange){670, 670}, 400, 664, -10, 670, -4);     /* below 0, moving back in */
    holds((struct FM_ShutterRange){700, 600}, 400, 650, 100, 700, 150);    /* crossing ends */

    /* 180 degrees at 24p is Tv 558; the gain range is 0..300. */
    assert(FM_Exposure_shutterMiss(&(struct FM_ShutterRange){558, 558}, 300, 389) == 0);
    assert(FM_Exposure_shutterMiss(&(struct FM_ShutterRange){558, 558}, 300, 258) == 0);
    assert(FM_Exposure_shutterMiss(&(struct FM_ShutterRange){558, 558}, 300, 558) == 0);
    assert(FM_Exposure_shutterMiss(&(struct FM_ShutterRange){558, 558}, 300, 200) == 58);   /* too dark */
    assert(FM_Exposure_shutterMiss(&(struct FM_ShutterRange){558, 558}, 300, 600) == -42);  /* too bright */
    assert(FM_Exposure_shutterMiss(&any, 300, -5000) == 0);
    assert(FM_Exposure_shutterMiss(&any, 300, 5000) == 0);
    assert(FM_Exposure_shutterMiss(&(struct FM_ShutterRange){558, any.fastest}, 300, 100) == 158);
    assert(FM_Exposure_shutterMiss(&(struct FM_ShutterRange){any.slowest, 558}, 300, 700) == -142);
    assert(FM_Exposure_shutterMiss(&(struct FM_ShutterRange){700, 600}, 300, 750) == -50);  /* crossing: slowest */

    static const struct { unsigned int f_number; int value; } apertures[] =
        {{0, 0}, {95, -15}, {100, 0}, {140, 97}, {280, 297}, {560, 497}, {800, 600}, {1600, 800}, {2200, 892}};
    for (unsigned int i = 0; i < sizeof apertures / sizeof *apertures; ++i) {
        int value = FM_Exposure_apertureValue(apertures[i].f_number);
        assert(value >= apertures[i].value - 1 && value <= apertures[i].value + 1);
    }
    return 0;
}
