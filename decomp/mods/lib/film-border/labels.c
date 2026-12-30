/* Edge strings (lib/film-border/include/fm_film_border.h). */
#include "private/render.h"

static unsigned int append(char *out, unsigned int at, const char *text)
{
    while (text && *text && at + 1u < FM_BORDER_LABEL_SIZE)
        out[at++] = *text++;
    out[at] = 0;
    return at;
}

static unsigned int append_number(char *out, unsigned int at, unsigned int value)
{
    char digits[3];
    digits[0] = value > 9 ? (char)('0' + value / 10) : (char)('0' + value);
    digits[1] = value > 9 ? (char)('0' + value % 10) : 0;
    digits[2] = 0;
    return append(out, at, digits);
}

static unsigned int item(char *bottom, unsigned int at, const char *name, unsigned int frame, int conversion)
{
    at = append(bottom, at, name);
    at = append(bottom, at, conversion ? "  " : " " FM_BORDER_ARROW " ");
    at = append_number(bottom, at, frame);
    at = append(bottom, at, "A");
    return conversion ? append(bottom, at, " " FM_BORDER_ARROW) : at;
}

static unsigned int length(const char *text)
{
    unsigned int n = 0;
    while (text[n]) ++n;
    return n;
}

void FM_Border_labels(int conversion, unsigned int frame, unsigned int limit, const char *film,
                       const char *recipe, char *top, char *bottom)
{
    const unsigned int most = FM_BORDER_LABEL_SIZE - 1u;
    unsigned int at;
    if (conversion) {
        at = append_number(top, 0, frame);
        at = append(top, at, "  " FM_BORDER_ARROW "  ");
        at = append_number(top, at, frame);
        (void)append(top, at, "A");
    } else {
        at = append(top, 0, FM_BORDER_ARROW " ");
        (void)append_number(top, at, frame);
    }
    at = item(bottom, 0, film, frame, conversion);
    if (!recipe || !*recipe)
        return;
    if (conversion) {
        at = append(bottom, at, FM_BORDER_ITEM_SEP);
        (void)item(bottom, at, recipe, frame, 1);
    } else if (at + 2 + length(recipe) + 5 + 2 <= (limit < most ? limit : most)) {
        at = append(bottom, at, "  ");
        (void)item(bottom, at, recipe, frame, 0);
    }
}
