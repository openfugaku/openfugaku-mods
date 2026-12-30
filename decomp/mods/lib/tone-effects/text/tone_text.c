/* Tone effects as recipe text (x70_tone_text.h). */
#include "x70_tone_text.h"
#include "../../include/x70_tone_fx.h"

enum { NONE, VIGNETTE, ROLLOFF, SHADOWS, HIGHLIGHTS, BALANCE, WC, MG, KEYS };
static const char *const keys[KEYS] = {"", "vignette", "rolloff", "shadows", "highlights", "balance", "wc", "mg"};
static const char *const ignored[] = {"highlight", "split", "toning", "monochromatic", "color", "colour", "tone",
                                      "effects"};
static const char *const levels[4] = {"off", "weak", "medium", "strong"};
static const char *const hues[X70_TONE_HUES] = {"red", "orange", "yellow", "green", "cyan", "blue", "purple",
                                                 "magenta"};

static int letter(char c)
{
    return (unsigned int)((c | 32) - 'a') < 26u || (unsigned int)(c - '0') < 10u;
}

static int find(const char *word, unsigned int length, const char *const *list, int count)
{
    int i;
    unsigned int k;
    for (i = 0; i < count; ++i) {
        for (k = 0; k < length && (word[k] | 32) == list[i][k]; ++k)
            ;
        if (k == length && !list[i][k])
            return i;
    }
    return -1;
}

int x70_tone_text_parse(const char *s, struct x70_tone_settings *t)
{
    int key = NONE, i;
    while (*s) {
        const char *word;
        unsigned int length;
        int sign = 0;
        while (*s && !letter(*s) && *s != '+' && *s != '-')
            ++s;
        if (!*s)
            break;
        if (*s == '+' || *s == '-')
            sign = *s++ == '-' ? -1 : 1;
        for (word = s; letter(*s); ++s)
            ;
        length = (unsigned int)(s - word);
        if (sign || (unsigned int)(*word - '0') < 10u) {
            int value = 0;
            unsigned int k;
            if (!length || length > 1)
                return 0;
            for (k = 0; k < length; ++k)
                if ((unsigned int)(word[k] - '0') >= 10u)
                    return 0;
                else
                    value = value * 10 + word[k] - '0';
            value = sign < 0 ? -value : value;
            if (key == WC)
                t->wc = value;
            else if (key == MG)
                t->mg = value;
            else if (key == BALANCE)
                t->balance = value;
            else
                return 0;
            key = NONE;
        } else if ((i = find(word, length, keys, KEYS)) > 0) {
            key = i;
        } else if (find(word, length, ignored, (int)(sizeof ignored / sizeof ignored[0])) >= 0) {
            continue;
        } else if ((i = find(word, length, levels, 4)) >= 0) {
            if (key == VIGNETTE)
                t->vignette = i;
            else if (i == 2 || (key != ROLLOFF && key != SHADOWS && key != HIGHLIGHTS))
                return 0;                       /* MEDIUM is the vignette's only */
            else
                *(key == ROLLOFF ? &t->rolloff : key == SHADOWS ? &t->shadow : &t->highlight) = i == 3 ? 2 : i;
        } else if ((i = find(word, length, hues, X70_TONE_HUES)) >= 0 && (key == SHADOWS || key == HIGHLIGHTS)) {
            *(key == SHADOWS ? &t->shadow_hue : &t->highlight_hue) = i;
        } else {
            return 0;
        }
    }
    return 1;
}

struct out {
    char *at, *end;
};

static void put(struct out *o, const char *text)
{
    while (*text && o->at + 1 < o->end)
        *o->at++ = *text++;
    *o->at = 0;
}

static void number(struct out *o, int value)
{
    char text[3] = {value < 0 ? '-' : '+', (char)('0' + (value < 0 ? -value : value)), 0};
    put(o, value ? text : "0");
}

static void part(struct out *o, const char *name, const char *hue, const char *level)
{
    put(o, name);
    put(o, " ");
    if (hue) {
        put(o, hue);
        put(o, " ");
    }
    put(o, level);
    put(o, ", ");
}

void x70_tone_text_format(const struct x70_tone_settings *s, char *effects, unsigned int effects_size, char *mono,
                          unsigned int mono_size)
{
    static const char *const grades3[3] = {"off", "weak", "strong"};
    struct out o = {effects, effects + effects_size};
    if (!effects_size || !mono_size)
        return;
    *effects = 0;
    if (s->vignette)
        part(&o, "vignette", 0, levels[s->vignette & 3]);
    if (s->rolloff)
        part(&o, "rolloff", 0, grades3[s->rolloff % 3]);
    if (s->shadow)
        part(&o, "shadows", hues[s->shadow_hue & 7], grades3[s->shadow % 3]);
    if (s->highlight)
        part(&o, "highlights", hues[s->highlight_hue & 7], grades3[s->highlight % 3]);
    if ((s->shadow || s->highlight) && s->balance) {
        put(&o, "balance ");
        number(&o, s->balance);
        put(&o, ", ");
    }
    if (o.at - effects >= 2 && o.at[-2] == ',')
        o.at[-2] = 0;                           /* the last separator */
    o.at = mono;
    o.end = mono + mono_size;
    *mono = 0;
    if (s->wc || s->mg) {
        put(&o, "WC ");
        number(&o, s->wc);
        put(&o, " MG ");
        number(&o, s->mg);
    }
}
