/* STRONG: the X100VI 1.31 STRONG H/S gain table and Velvia/ASTIA luma bands, as stock ISP parameters.
 *
 * The X100VI's STRONG is DR400 with its ordinary code-0 H/S record (curves 40/80/120/160/245/250), one step past
 * the -2/-2 the menu offers. STRONG here keeps stock DR400 and H/S -2/-2 (d-range-priority/priority.c), so stock and tone-steps
 * select the body's DR400 -2/-2 record; lib/film-engine then hands the 22 controls of each pass to
 * edit_gain, which scales them per control by STRONG / reference record. A family-1 pass, the
 * reference itself, becomes the generated X100VI table of the film's look exactly; other records (another
 * film group's table) take the same relative change. The ported X100VI films scale their own row instead
 * (lib/film-engine/exr2, FM_FilmLevels.strong_range). Passes that are not DR400, -2/-2 keep their table.
 *
 * The gain fields are 13 bits (8191 = x16); the X100VI's STRONG reaches x26 in the deepest shadows. The film curve
 * after the gain table supplies the rest: edit_curve rewrites its segments below x = 1024 as the curve of
 * T(x), the X100VI-gain output for the brightness whose capped-table output is x (generated per look). Each
 * segment keeps its knots exact and takes its inner points from T at 1/3 and 2/3. The curve acts per channel, so
 * the lift is per channel where the gain is per pixel. */
#include "x70mod.h"
#include "../../include/fm_development_strong_tone.h"
#include "strong_tone.h"
#include "fm_film_contribution.h"
#include "d_range_priority_strong.h"
#include "connectivity/ptp/vendor/imaging_config/scan_option_layout.h"
#include "connectivity/ptp/vendor/imaging_config/configuration_lookup.h"

/* Set on the UI task; the passes read it wherever they are built. */
static X70_SHARED volatile unsigned int strong_on;
void FM_Development_strongTone(bool on) { strong_on = on; }

enum { SOFT_OPTION = 4, DR400 = 2 };   /* stock option index of -2; DR index of DR400 */

/* The pass's DR as configuration_export_selection_byte (0x9ddd54) reads it for the record slot: slot 3 is
 * DR index 2 unless the special 0x1a0/0x230 context forces slot 0. */
static int strong_pass(const struct scan_options *o)
{
    const struct configuration_export_fields *f = (const struct configuration_export_fields *)o;
    if (!strong_on || o->option_0fc != SOFT_OPTION || o->option_100 != SOFT_OPTION)
        return 0;
    return !(f->value1a0 == 2 && f->value230 != 0) && f->value158 == DR400;
}

static unsigned int look(const struct scan_options *o)
{
    unsigned int film = (unsigned int)o->option_114;
    return film < DRP_STRONG_FILMS ? drp_strong_look[film] : 0;
}

static void edit_levels(const FM_FilmStageEdit *edit)
{
    if (strong_pass(edit->development)) edit->levels->strong_range = true;
}
FM_FILM_CONTRIBUTION(range_levels, FM_FILM_STAGE_LEVELS, FM_FILM_ORDER_RANGE, edit_levels);

static void edit_gain(const FM_FilmStageEdit *edit)
{
    const struct scan_options *o = edit->development;
    unsigned short *out = edit->gain;
    unsigned int i, l, v, same = 1;
    if (!strong_pass(o)) return;
    l = look(o);
    for (i = 0; i != 22; ++i) same &= out[i] == drp_strong_reference[i];
    for (i = 0; i != 22; ++i) {
        v = same ? drp_strong_tables[l][i] : (out[i] * drp_strong_ratios[l][i] + 2048) >> 12;
        out[i] = (unsigned short)(v > DRP_STRONG_CAP ? DRP_STRONG_CAP : v);
    }
}

FM_FILM_CONTRIBUTION(range_gain, FM_FILM_STAGE_GAIN, FM_FILM_ORDER_RANGE, edit_gain);

static unsigned int toe(unsigned int l, unsigned int x)
{
    unsigned int i = x >> 4, f = x & 15;
    if (x >= DRP_STRONG_TOE_LIMIT) return x;
    return (drp_strong_toe[l][i] * (16 - f) + drp_strong_toe[l][i + 1] * f + 8) >> 4;
}

/* The engine's curve Bezier at x (emulator/film_stage.py bezier: t in 9 bits, rounded). */
static unsigned int curve_at(const unsigned char *segments, const unsigned short *p, unsigned int x)
{
    unsigned int k, start = 0, shift;
    for (k = 0; k != 9; ++k) {
        shift = 4 + (segments[k] & 7);
        if (x < start + (1u << shift)) {
            unsigned long long t = (unsigned long long)(x - start) << 9 >> shift, u = 512 - t;
            return (unsigned int)((u*u*u*p[3*k] + 3*u*u*t*p[3*k + 1] + 3*u*t*t*p[3*k + 2] + t*t*t*p[3*k + 3]
                                   + (1ull << 26)) >> 27);
        }
        start += 1u << shift;
    }
    return p[27];
}

static unsigned short inner(int a, int y1, int y2, int d, int sign)
{
    int v = sign > 0 ? -5*a + 18*y1 - 9*y2 + 2*d : 2*a - 9*y1 + 18*y2 - 5*d;
    v = (v >= 0 ? v + 3 : v - 3) / 6;
    return (unsigned short)(v < 0 ? 0 : v > 16383 ? 16383 : v);
}

static void edit_curve(const FM_FilmStageEdit *edit)
{
    const struct scan_options *o = edit->development;
    unsigned char *segments = edit->segments;
    unsigned short *points = edit->points;
    unsigned short source[28];
    unsigned int k, n, start = 0, l;
    int a, y1, y2, d;
    if (!strong_pass(o)) return;
    l = look(o);
    for (k = 0; k != 28; ++k) source[k] = points[k];
    for (k = 0; k != 9 && start < DRP_STRONG_TOE_LIMIT; ++k, start += n) {
        n = 16u << (segments[k] & 7);
        a = (int)curve_at(segments, source, toe(l, start));
        y1 = (int)curve_at(segments, source, toe(l, start + n/3));
        y2 = (int)curve_at(segments, source, toe(l, start + 2*n/3));
        d = (int)curve_at(segments, source, toe(l, start + n));
        points[3*k] = (unsigned short)a;
        points[3*k + 1] = inner(a, y1, y2, d, 1);
        points[3*k + 2] = inner(a, y1, y2, d, -1);
        points[3*k + 3] = (unsigned short)d;
    }
}

FM_FILM_CONTRIBUTION(range_curve, FM_FILM_STAGE_CURVE, FM_FILM_ORDER_RANGE, edit_curve);

static void edit_bands(const FM_FilmStageEdit *edit)
{
    const struct scan_options *o = edit->development;
    unsigned char *out = edit->bands;
    unsigned int i, j;
    if (edit->added || !strong_pass(o)) return;     /* a film with its own look has its own bands */
    for (i = 0; i != DRP_STRONG_BAND_FILMS; ++i) {
        const struct drp_strong_bands *b = &drp_strong_bands[i];
        if ((unsigned int)o->option_114 != drp_strong_band_film[i]) continue;
        for (j = 0; j != 4; ++j) out[0x5c + j] = b->bounds[j];
        for (j = 0; j != 5; ++j) {
            *(short *)(out + 0x60 + 4*j) = b->corrections[j];
            *(unsigned short *)(out + 0x62 + 4*j) = b->gains[j];
        }
    }
}
FM_FILM_CONTRIBUTION(range_bands, FM_FILM_STAGE_BANDS, FM_FILM_ORDER_RANGE, edit_bands);
