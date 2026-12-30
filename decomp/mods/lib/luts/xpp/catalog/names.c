/* LUT names, 8.3 file names and catalog order. Host-testable: no card or
 * firmware calls. */
#include <string.h>
#include "internal.h"

static char fold(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

int FM_Lut_same_text(const char *a, const char *b)
{
    int i;
    for (i = 0; a[i] && b[i]; ++i)
        if (fold(a[i]) != fold(b[i]))
            return 0;
    return a[i] == 0 && b[i] == 0;
}

int FM_Lut_fold_compare(const char *a, const char *b)
{
    int i;
    for (i = 0; a[i] && b[i]; ++i) {
        char x = fold(a[i]), y = fold(b[i]);
        if (x != y)
            return x < y ? -1 : 1;
    }
    if (a[i])
        return 1;
    return b[i] ? -1 : 0;
}

void FM_Lut_copy(char *out, int capacity, const char *text)
{
    int i;
    if (capacity <= 0)
        return;
    for (i = 0; i + 1 < capacity && text[i]; ++i)
        out[i] = text[i];
    out[i] = 0;
}

void FM_Lut_upper(char *text)
{
    int i;
    for (i = 0; text[i]; ++i)
        if (text[i] >= 'a' && text[i] <= 'z')
            text[i] = (char)(text[i] - 'a' + 'A');
}

static int extension_is(const char *ext, int length, const char *want)
{
    int i;
    if ((int)strlen(want) != length)
        return 0;
    for (i = 0; i < length; ++i)
        if (fold(ext[i]) != fold(want[i]))
            return 0;
    return 1;
}

int FM_Lut_file_kind(const char *name)
{
    int length = (int)strlen(name), dot = -1, i;
    for (i = 0; i < length; ++i)
        if (name[i] == '.')
            dot = i;
    if (dot < 1 || dot + 1 >= length)
        return LUT_FILE_OTHER;
    if (extension_is(name + dot + 1, length - dot - 1, "JSN"))
        return LUT_FILE_JSN;
    if (extension_is(name + dot + 1, length - dot - 1, "LUT"))
        return LUT_FILE_LUT;
    if (extension_is(name + dot + 1, length - dot - 1, "JS4"))
        return LUT_FILE_JS4;
    if (extension_is(name + dot + 1, length - dot - 1, "LU4"))
        return LUT_FILE_LU4;
    if (extension_is(name + dot + 1, length - dot - 1, "CUB"))
        return LUT_FILE_CUB;
    return LUT_FILE_OTHER;
}

/* The 8.3 stem of `name` in upper case, as the catalog identity uses it. */
int FM_Lut_stem(char *out, int capacity, const char *name)
{
    int i;
    if (capacity <= 0)
        return 0;
    for (i = 0; i + 1 < capacity && name[i] && name[i] != '.'; ++i)
        out[i] = fold(name[i]);
    out[i] = 0;
    return i;
}

/* The ACROS-style column label: the JSN's own "short" when present, else the
 * first run of at least three digits in the name ("Kodak 2383" -> "2383"),
 * else the first word, letters and digits only, cut to six ("Amber Evening"
 * -> "AMBER", "ETERNA" -> "ETERNA"). */
void FM_Lut_short_from_name(char *out, int capacity, const char *name)
{
    int i = 0, n = 0;
    if (capacity <= 0)
        return;
    while (name[i]) {
        if (name[i] >= '0' && name[i] <= '9') {
            int start = i;
            while (name[i] >= '0' && name[i] <= '9')
                ++i;
            if (i - start >= 3) {
                for (; start < i && n + 1 < capacity; ++start)
                    out[n++] = name[start];
                out[n] = 0;
                return;
            }
            continue;
        }
        ++i;
    }
    i = 0;
    while (name[i] && !((name[i] >= '0' && name[i] <= '9') ||
                        (name[i] >= 'A' && name[i] <= 'Z') || (name[i] >= 'a' && name[i] <= 'z')))
        ++i;
    for (; name[i] && n + 1 < capacity; ++i) {
        if (name[i] >= 'a' && name[i] <= 'z')
            out[n++] = (char)(name[i] - 'a' + 'A');
        else if ((name[i] >= 'A' && name[i] <= 'Z') || (name[i] >= '0' && name[i] <= '9'))
            out[n++] = name[i];
        else
            break;
    }
    out[n] = 0;
    if (!n)
        FM_Lut_copy(out, capacity, "LUT");
}

void FM_Lut_unique_shorts(struct lut_entry *group, unsigned int count)
{
    for (unsigned int i = 1; i < count; ++i) {
        char *label = group[i].short_name;
        unsigned int previous = 0;
        while (previous < i && !FM_Lut_same_text(group[previous].short_name, label))
            ++previous;
        if (previous == i) continue;

        for (unsigned int suffix = 2; suffix <= count + 1; ++suffix) {
            char candidate[LUT_SHORT_BYTES] = {0};
            unsigned int digits = suffix < 10 ? 1 : 2;
            FM_Lut_copy(candidate, sizeof candidate - digits, label);
            unsigned int end = strlen(candidate);
            if (digits == 2) candidate[end++] = '0' + suffix / 10;
            candidate[end] = '0' + suffix % 10;
            unsigned int other = 0;
            while (other < count && !FM_Lut_same_text(group[other].short_name, candidate))
                ++other;
            if (other == count) {
                memcpy(label, candidate, sizeof candidate);
                break;
            }
        }
    }
}

/* Files directly in LUTS first, then groups by folder name; inside a group by
 * display name, both case-insensitive; the path breaks a remaining tie. */
int FM_Lut_compare(const struct lut_entry *a, const struct lut_entry *b)
{
    int order;
    if (!a->group[0] || !b->group[0]) {
        if (a->group[0] != b->group[0])
            return a->group[0] ? 1 : -1;
    } else if ((order = FM_Lut_fold_compare(a->group, b->group)) != 0) {
        return order;
    }
    if ((order = FM_Lut_fold_compare(a->name, b->name)) != 0)
        return order;
    return FM_Lut_fold_compare(a->path, b->path);
}

static const struct { const char *text; unsigned char input; } input_names[] = {
    {"F-LOG", LUT_INPUT_FLOG}, {"FLOG", LUT_INPUT_FLOG},
    {"LOG C3", LUT_INPUT_LOGC3}, {"LOGC3", LUT_INPUT_LOGC3}, {"LOG-C3", LUT_INPUT_LOGC3},
    {"REC.709", LUT_INPUT_REC709}, {"REC709", LUT_INPUT_REC709}, {"709", LUT_INPUT_REC709},
};

int FM_Lut_input_from_text(const char *text)
{
    unsigned int i;
    char value[16];
    FM_Lut_copy(value, sizeof value, text);
    /* Trim surrounding spaces and a trailing period. */
    int start = 0, end = (int)strlen(value);
    while (value[start] == ' ' || value[start] == '\t')
        ++start;
    while (end > start && (value[end - 1] == ' ' || value[end - 1] == '\t' || value[end - 1] == '\r'))
        --end;
    value[end] = 0;
    for (i = 0; i < sizeof input_names / sizeof input_names[0]; ++i)
        if (FM_Lut_same_text(value + start, input_names[i].text))
            return input_names[i].input;
    return -1;
}
