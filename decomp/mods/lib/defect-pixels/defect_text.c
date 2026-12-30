/* The text of a list of defect pixels (fm_defect_text.h). */
#include "fm_defect_text.h"

static int blank(char c) { return c == ' ' || c == '\t'; }

/* One decimal number of at most five digits; returns the index after it, or -1. */
static int number(const char *line, int at, int end, int *value)
{
    int digits = 0, v = 0;
    while (at < end && line[at] >= '0' && line[at] <= '9') {
        if (++digits > 5)
            return -1;
        v = v * 10 + (line[at] - '0');
        at++;
    }
    if (!digits)
        return -1;
    *value = v;
    return at;
}

/* 1: coordinates in x and y; 0: blank or comment; -1: anything else. */
static int parse_line(const char *line, int end, int *x, int *y)
{
    int at = 0;
    while (at < end && blank(line[at]))
        at++;
    if (at == end || line[at] == '#')
        return 0;
    at = number(line, at, end, x);
    if (at < 0 || at == end || !blank(line[at]))
        return -1;
    while (at < end && blank(line[at]))
        at++;
    at = number(line, at, end, y);
    if (at < 0)
        return -1;
    while (at < end && blank(line[at]))
        at++;
    return at == end ? 1 : -1;
}

int FM_DefectText_parse(const char *text, int length, struct FM_DefectArea area, unsigned int *keys,
                        struct FM_DefectReport *report)
{
    int start = 0, count = 0, i;
    char *clear = (char *)report;
    for (i = 0; i < (int)sizeof *report; i++)
        clear[i] = 0;
    if (length >= 3 && (unsigned char)text[0] == 0xef && (unsigned char)text[1] == 0xbb &&
        (unsigned char)text[2] == 0xbf)
        start = 3;                              /* UTF-8 byte order mark */
    while (start < length) {
        int end = start, x, y, kind;
        while (end < length && text[end] != '\n') {
            if (text[end] == 0)                 /* a NUL is never text */
                end = length + 1;
            else
                end++;
        }
        report->lines += 1;
        if (end > length) {
            kind = -1;
            end = length;
        } else {
            int line_end = end;
            if (line_end > start && text[line_end - 1] == '\r')
                line_end--;
            kind = parse_line(text + start, line_end - start, &x, &y);
        }
        if (kind < 0) {
            report->error_line = report->lines;
            return report->status = FM_DEFECT_TEXT_SYNTAX;
        }
        if (kind > 0) {
            if (x < area.x_min || x > area.x_max || y < area.y_min || y > area.y_max) {
                report->out_of_range += 1;
            } else {
                if (count == area.most) {
                    report->error_line = report->lines;
                    return report->status = FM_DEFECT_TEXT_TOO_MANY;
                }
                keys[count++] = FM_DEFECT_KEY(x, y);
            }
        }
        start = end + 1;
    }
    report->entries = count;
    return report->status = count ? FM_DEFECT_TEXT_OK : FM_DEFECT_TEXT_EMPTY;
}

static void sift(unsigned int *keys, int root, int count)
{
    for (;;) {
        int child = 2 * root + 1;
        unsigned int swap;
        if (child >= count)
            return;
        if (child + 1 < count && keys[child + 1] > keys[child])
            child++;
        if (keys[root] >= keys[child])
            return;
        swap = keys[root];
        keys[root] = keys[child];
        keys[child] = swap;
        root = child;
    }
}

int FM_DefectText_sortUnique(unsigned int *keys, int count)
{
    int i, kept = 0;
    for (i = count / 2 - 1; i >= 0; i--)
        sift(keys, i, count);
    for (i = count - 1; i > 0; i--) {
        unsigned int swap = keys[0];
        keys[0] = keys[i];
        keys[i] = swap;
        sift(keys, 0, i);
    }
    for (i = 0; i < count; i++)
        if (!kept || keys[i] != keys[kept - 1])
            keys[kept++] = keys[i];
    return kept;
}
