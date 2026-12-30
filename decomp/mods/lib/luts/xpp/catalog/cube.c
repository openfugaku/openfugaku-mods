/* The .cube header the catalog reads (first <= 2 KiB): TITLE, LUT_3D_SIZE,
 * LUT_1D_SIZE and an optional "# INPUT ..." comment. Host-testable. */
#include <string.h>
#include "internal.h"

static int word_is(const char *line, int length, const char *word)
{
    int n = (int)strlen(word), i;
    if (length < n)
        return 0;
    for (i = 0; i < n; ++i) {
        char c = line[i];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        char w = word[i];
        if (w >= 'a' && w <= 'z')
            w = (char)(w - 'a' + 'A');
        if (c != w)
            return 0;
    }
    return length == n || line[n] == ' ' || line[n] == '\t' || line[n] == ':';
}

static int contains_text(const char *text, int length, const char *needle)
{
    int n = (int)strlen(needle), i, j;
    for (i = 0; i + n <= length; ++i) {
        for (j = 0; j < n; ++j) {
            char a = text[i + j], b = needle[j];
            if (a >= 'a' && a <= 'z')
                a = (char)(a - 'a' + 'A');
            if (b >= 'a' && b <= 'z')
                b = (char)(b - 'a' + 'A');
            if (a != b)
                break;
        }
        if (j == n)
            return 1;
    }
    return 0;
}

static int title_input(const char *title, int length)
{
    if (contains_text(title, length, "F-LOG") || contains_text(title, length, "FLOG"))
        return LUT_INPUT_FLOG;
    if (contains_text(title, length, "LOGC") || contains_text(title, length, "LOG C"))
        return LUT_INPUT_LOGC3;
    if (contains_text(title, length, "REC709") || contains_text(title, length, "REC.709") ||
        contains_text(title, length, "709"))
        return LUT_INPUT_REC709;
    return LUT_INPUT_UNKNOWN;
}

/* An integer after `skip` spaces; -1 when the text is not an integer. */
static int integer_at(const char *text, int length, int skip)
{
    int value = 0, digits = 0, i = skip;
    while (i < length && (text[i] == ' ' || text[i] == '\t'))
        ++i;
    while (i < length && text[i] >= '0' && text[i] <= '9') {
        if (value < 100000)
            value = value * 10 + (text[i] - '0');
        ++digits;
        ++i;
    }
    return digits ? value : -1;
}

void FM_LutCube_read(struct FM_LutCube *cube, const char *text, int length)
{
    int offset = 0;
    memset(cube, 0, sizeof *cube);
    cube->input = LUT_INPUT_UNKNOWN;
    while (offset < length) {
        int start = offset, end, i;
        while (offset < length && text[offset] != '\n')
            ++offset;
        end = offset;
        if (offset < length)
            ++offset;
        if (end > start && text[end - 1] == '\r')
            --end;
        for (i = start; i < end && (text[i] == ' ' || text[i] == '\t'); ++i)
            ;
        start = i;
        if (start >= end)
            continue;
        if (text[start] == '#') {
            int value = start + 1;
            while (value < end && (text[value] == ' ' || text[value] == '\t'))
                ++value;
            if (word_is(text + value, end - value, "INPUT")) {
                int begin = value + 5;
                char name[16];
                int input;
                while (begin < end && (text[begin] == ' ' || text[begin] == '\t' || text[begin] == ':'))
                    ++begin;
                if (end - begin >= (int)sizeof name)
                    end = begin + (int)sizeof name - 1;
                memcpy(name, text + begin, (size_t)(end - begin));
                name[end - begin] = 0;
                input = FM_Lut_input_from_text(name);
                if (input > 0)
                    cube->input = (unsigned char)input;
            }
            continue;
        }
        if (word_is(text + start, end - start, "TITLE")) {
            int value = start + 5, finish;
            while (value < end && (text[value] == ' ' || text[value] == '\t' || text[value] == ':'))
                ++value;
            if (value < end && text[value] == '"') {
                ++value;
                for (finish = value; finish < end && text[finish] != '"'; ++finish)
                    ;
            } else {
                finish = end;
                while (finish > value && (text[finish - 1] == ' ' || text[finish - 1] == '\t'))
                    --finish;
            }
            if (!cube->title_set && finish > value) {
                int n = finish - value;
                if (n > LUT_NAME_BYTES - 1)
                    n = LUT_NAME_BYTES - 1;
                memcpy(cube->title, text + value, (size_t)n);
                cube->title[n] = 0;
                cube->title_set = 1;
            }
            continue;
        }
        if (word_is(text + start, end - start, "LUT_3D_SIZE")) {
            int value = integer_at(text + start, end - start, 11);
            if (!cube->have_size && value >= 0) {
                cube->have_size = 1;
                cube->size = value > 0xffff ? 0xffff : value;
            }
            continue;
        }
        if (word_is(text + start, end - start, "LUT_1D_SIZE")) {
            cube->one_d = 1;
            continue;
        }
    }
    /* No input comment: the title words decide (the brief's order). */
    if (cube->input == LUT_INPUT_UNKNOWN && cube->title_set)
        cube->input = (unsigned char)title_input(cube->title, (int)strlen(cube->title));
}
