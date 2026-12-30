/* Bounded copies into the state's text fields. */
#include "setup_internal.h"

#include <string.h>

void FM_Setup__copy_text(char *out, unsigned int capacity, const char *text)
{
    unsigned int length = 0;
    if (!out || !capacity)
        return;
    if (text) {
        while (text[length] && length + 1u < capacity)
            ++length;
        memcpy(out, text, length);
    }
    out[length] = '\0';
}

static unsigned int append(char *out, unsigned int used, unsigned int capacity, const char *text)
{
    while (text && *text && used + 1u < capacity)
        out[used++] = *text++;
    out[used] = '\0';
    return used;
}

void FM_Setup__fail(struct FM_SetupError *error, enum FM_SetupFailure failure, int code,
                    const char *text, const char *subject)
{
    char *out = error->text, digits[12];
    const unsigned int capacity = sizeof error->text;
    unsigned int used = 0, magnitude, count = 0;
    const char *mark = text ? strstr(text, "%s") : 0;

    error->failure = failure;
    error->code = code;
    out[0] = '\0';
    if (mark && subject) {
        while (text < mark && used + 1u < capacity)
            out[used++] = *text++;
        used = append(out, used, capacity, subject);
        text = mark + 2;
    }
    used = append(out, used, capacity, text);
    if (!code)
        return;
    magnitude = code < 0 ? 0u - (unsigned int)code : (unsigned int)code;
    do { digits[count++] = (char)('0' + magnitude % 10u); magnitude /= 10u; } while (magnitude);
    used = append(out, used, capacity, " Error ");
    if (code < 0) used = append(out, used, capacity, "-");
    while (count && used + 1u < capacity) out[used++] = digits[--count];
    out[used] = '\0';
    (void)append(out, used, capacity, ".");
}
