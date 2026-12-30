/* lib/films/picker/xpro3-200-xp4 looks (#2094's lib/films/xe4): "built in + adjust on top" (2026-11-18; the
 * X70 and X100F implement the same names and values; the X-E4 uses the X100F column, its film data being the X100F
 * fit). Supersedes the LEICA X lock (lock.c, SIMLOCK-TABLE.md): no row is locked or greyed, nothing is refused.
 *
 *   - Baked look: each film's look is in the film, like a native film simulation. The matrix carries the WB shift
 *     (generate_xe4.py bake_shift; LEICA X's R+1 B-2 and COLOR +2 were already in its calibrated matrix) and
 *     processing.c LEICA X's HIGHLIGHT -1 on top of the camera's slider. The stock rows (COLOR, TONE CURVE's
 *     HIGHLIGHT, the WB SHIFT grid) keep the user's own offset, from 0, applied on top.
 *   - Hint: the user's value precedes the baked amount in the COLOR row, TONE CURVE row and WB SHIFT grid.
 *     The text is composed at draw time. The shared movie settings keep their stock text.
 *   - Defaults (recipes/xpp: the neutral reset of a hand pick, a load whose recipe leaves the field out): WB mode /
 *     Kelvin, grain roughness / size and COLOR CHROME / FX BLUE, written as real stock settings, editable after.
 *   - PENDING on the X-E4 (values kept for parity, not applied or hinted): CLARITY -2 on both CINESTILL 800T (no
 *     clarity bake: the emulator does not model the clarity engine, stock stops there), HIGHLIGHT ROLLOFF and
 *     HALATION (no such effect on the card yet).
 * Computed when asked: no state, no tick, nothing written here. */
#include "x70mod.h"
#include "film_xe4.h"
#include "fm_film_body.h"          /* lib/films (xpp/choice.c: film_choice_key, film_select_recipe) and the X-Pro3 binding */
#include "fm_hook.h"

#ifdef XPP_SETP_FILM_SIM
#define FILM_PROPERTY XPP_SETP_FILM_SIM     /* X-Pro3 2.00: 0x3d4 */
#else
#define FILM_PROPERTY 0x42d
#endif
enum {
    WB_AUTO = 2, WB_DAYLIGHT = 4, WB_KELVIN = 0x8007,
    OFF = 1, WEAK = 2, STRONG = 3,      /* grain */
#ifdef XP4_FILM_TEXT_COLOR_FIRST
    TEXT_COLOR_FIRST = XP4_FILM_TEXT_COLOR_FIRST,  /* X-Pro3 2.00: COLOR 0x13e5f48 records word 1, 0x641.. */
#else
    TEXT_COLOR_FIRST = 0x39c,
#endif
    COLOR_ROWS = 9,                     /* COLOR tables' rows 0..8 word 1: +4 .. -4 */
#ifdef XP4_FILM_SOURCE_PROPERTY
    SOURCE_PROPERTY = XP4_FILM_SOURCE_PROPERTY,     /* X-Pro3 2.00: 0x330 */
#else
    SOURCE_PROPERTY = 0x372,
#endif
    SOURCE_OTHER = 0x20,                            /* value_readers.c: the menu reads the movie settings */
};

/* FILM-LOOKS.md "Baked look and defaults" (X100F shift column). */
static const struct xe4_film_look looks[] = {
    /* key  shift  col hl  clar roll hal  wb           K     grain  large cc fxb */
    { 0x22,  1, -2, 2, -1,  0,  0,  0,  WB_AUTO,     0,    OFF,    0,   2, 2 },   /* LEICA X */
    { 0x23,  0,  0, 0,  0,  0,  0,  0,  WB_AUTO,     0,    STRONG, 0,   0, 0 },   /* SUPERIA 400 */
    { 0x24,  1, -1, 0,  0,  0,  1,  0,  WB_AUTO,     0,    WEAK,   0,   0, 0 },   /* PORTRA 400 */
    { 0x25, -2,  0, 0,  0, -2,  1,  2,  WB_KELVIN,   3200, STRONG, 0,   0, 0 },   /* CINESTILL 800T NIGHT */
    { 0x26,  0, -3, 0,  0,  0,  0,  0,  WB_DAYLIGHT, 0,    STRONG, 0,   0, 0 },   /* KODAK GOLD 200 */
    { 0x27,  0,  0, 0,  0, -2,  1,  2,  WB_KELVIN,   5000, WEAK,   0,   0, 0 },   /* CINESTILL 800T DAY */
};
extern volatile unsigned int film_choice_key;
extern volatile int film_choice_status;
int FM_filmCurrentKey(void);     /* lib/films xpp/choice.c: the added film shown, -1 unless stock's film is PROVIA */
extern unsigned long long setp_get_live64(unsigned int setting);
extern char uilib_film_sim_direct[];

const struct xe4_film_look *film_xe4_look(unsigned int key)
{
    unsigned int i;
    for (i = 0; i < sizeof looks / sizeof looks[0]; ++i)
        if (looks[i].key == key) return &looks[i];
    return 0;
}

const struct xe4_film_look *film_xe4_current_look(void)
{
    int key = FM_filmCurrentKey();
    if (film_choice_status != 0 || key < 0) return 0;
    return film_xe4_look((unsigned int)key);
}

/* The overlay arena is out of a branch's reach of the exec region: call through a register (value_readers.c). */
static int film_sim_direct(void)
{
    int (*fn)(void);
    __asm__("" : "=r"(fn) : "0"(uilib_film_sim_direct));
    return fn();
}

static char *put(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *put_signed(char *p, int v)     /* "+2", "-1", "0" */
{
    if (v) *p++ = v < 0 ? '-' : '+';
    *p++ = (char)('0' + (v < 0 ? -v : v));
    *p = 0;
    return p;
}

/* COLOR gets a stock numeric message. The tone row and WB grid instead
 * format narrow strings before passing them to the native texture builder. */
#ifndef XP4_FILMS_NO_TONE_ROW
extern const char uilib_tone_curve_value[];
#endif
extern const char uilib_wb_shift_value[];

static const struct xe4_film_look *shown_look(void)
{
    const struct xe4_film_look *look = film_xe4_current_look();
    if (look && !film_sim_direct() && setp_get_live64(SOURCE_PROPERTY) == SOURCE_OTHER) return 0;
    return look;
}

static char hint_value[64];

/* Narrow value strings are drawn in a fixed-pitch face: n characters take n * height * 53/102 texture units (19.0 px a
 * character at height 26; the screen is 1.41 px to a unit; measured on the X-E4 emulator, spaces and signs included). Values are
 * right-justified (11-23): the tone row ends at VALUE_RIGHT, the right margin the stock values reach (UNCOMPRESSED ends at
 * 862 px = 611 units), and starts no nearer than TONE_LEFT_MIN to the label. */
#define VALUE_RIGHT 612
#define TONE_LEFT_MIN 322
static unsigned int narrow_units(unsigned int n, unsigned int height) { return (n * height * 53 + 51) / 102; }

int film_xe4_draw_hint_hook(unsigned int *args)
{
    const char *value = (const char *)args[3];
    const struct xe4_film_look *look = 0;
    char hint[20], *p;
    unsigned int n = 0, height, units, left;
#ifdef XP4_FILMS_NO_TONE_ROW
    /* X-Pro3 2.00: no TONE CURVE row (no twin of the X-E4 row drawer 0x3ab73b0 or its value buffer, xpro3re). */
    int tone = 0;
#else
    int tone = value == uilib_tone_curve_value && args[7] == 150 && args[1] == 468;   /* the I.Q. row's value cell (x 468 = 660 px) */
#endif
    /* The WB picker shares the buffer but uses a different texture width. */
    int wb = value == uilib_wb_shift_value && args[7] == 300 && args[8] == 1;
    if (!tone && !wb) return 0;
    look = shown_look();
    if (tone) {
        /* The native string (half stops and pending edits kept), then " (SIM H-1)" while the film bakes a highlight. */
        while (n < 64 - sizeof hint && value[n]) {
            hint_value[n] = value[n];
            ++n;
        }
        if (value[n]) return 0;
        if (look && look->highlight) {
            p = put_signed(put(hint, " (SIM H"), look->highlight);
            put(p, ")");
            for (p = hint; *p; ++p) hint_value[n++] = *p;
        }
        hint_value[n] = 0;
        height = look && look->highlight ? (n > 20 ? 22 : 26) : args[4];   /* the hint is set smaller; signed half steps need more room */
        units = narrow_units(n, height);
        left = VALUE_RIGHT > units + TONE_LEFT_MIN ? VALUE_RIGHT - units : TONE_LEFT_MIN;
        args[3] = (unsigned int)hint_value;
        args[1] = left;
        args[4] = args[6] = height;
        args[7] = units + 8;            /* the texture holds the whole string: nothing is squeezed */
        return 0;
    }
    if (!look || (!look->shift_r && !look->shift_b)) return 0;
    p = put_signed(put(hint, " (SIM R"), look->shift_r);
    p = put_signed(put(p, " B"), look->shift_b);
    put(p, ")");
    /* Copy the native string, retaining half stops and pending grid edits. */
    while (n < 64 - sizeof hint && value[n]) {
        hint_value[n] = value[n];
        ++n;
    }
    if (value[n]) return 0;
    for (p = hint; *p; ++p) hint_value[n++] = *p;
    hint_value[n] = 0;
    args[3] = (unsigned int)hint_value;
    /* The stock neutral value starts partway into the grid footer.
     * Start the longer value at its left inset and keep it inside. */
    args[1] = 315;
    args[4] = args[6] = 20;
    args[7] = 280;
    return 0;
}
FM_ARM32_LONG_ENTRY_ARGS(uilib_draw_narrow_value, film_xe4_draw_hint_hook);

static char color_text[COLOR_ROWS][16];

const char *film_xe4_hint_text(unsigned int id)
{
    const struct xe4_film_look *look;
    char *p;
    if (id < TEXT_COLOR_FIRST || id >= TEXT_COLOR_FIRST + COLOR_ROWS) return 0;
    if (!(look = shown_look()) || !look->color) return 0;
    p = put_signed(color_text[id - TEXT_COLOR_FIRST], 4 - (int)(id - TEXT_COLOR_FIRST));
    p = put(p, " (SIM ");
    p = put_signed(p, look->color);
    put(p, ")");
    return color_text[id - TEXT_COLOR_FIRST];
}
