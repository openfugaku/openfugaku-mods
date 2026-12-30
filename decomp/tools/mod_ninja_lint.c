/* Native source policy for the saved ARM32 graph. Match mod.py's lexical rules,
 * not C preprocessing or parsing: even comment markers in strings count. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_SOURCE_SIZE = 32 * 1024 * 1024 };

static bool ascii_word(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

static bool hex_digit(unsigned char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static bool prefix(const char *text, const char *name)
{
    return !strncmp(text, name, strlen(name));
}

static size_t decode(const char *text, uint32_t *rune)
{
    const unsigned char *p = (const unsigned char *)text;
    unsigned first = p[0];
    if (first < 0x80) {
        *rune = first;
        return 1;
    }
    if (first < 0xc2 || first > 0xf4)
        return 0;
    size_t count = first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
    unsigned value = first & (0x7f >> count);
    for (size_t i = 1; i < count; ++i) {
        unsigned next = p[i];
        if (next < 0x80 || next > 0xbf)
            return 0;
        value = (value << 6) | (next & 0x3f);
    }
    if ((count == 3 && value < 0x800) || (count == 4 && value < 0x10000) ||
        (value >= 0xd800 && value <= 0xdfff) || value > 0x10ffff)
        return 0;
    *rune = value;
    return count;
}

static size_t space_width(const char *text)
{
    unsigned byte = (unsigned char)*text;
    if (byte < 0x80)
        return (byte >= 0x09 && byte <= 0x0d) || (byte >= 0x1c && byte <= 0x20);
    uint32_t rune;
    size_t width = decode(text, &rune);
    if (!width)
        return 0;
    /* Python's Unicode whitespace (the default regex \s). */
    return rune == 0x85 || rune == 0xa0 || rune == 0x1680 ||
           (rune >= 0x2000 && rune <= 0x200a) || rune == 0x2028 || rune == 0x2029 ||
           rune == 0x202f || rune == 0x205f || rune == 0x3000 ? width : 0;
}

static const char *skip_space(const char *text)
{
    size_t width;
    while ((width = space_width(text)))
        text += width;
    return text;
}

static bool known_nonword(const char *text)
{
    unsigned char c = (unsigned char)*text;
    return c < 0x80 ? !ascii_word(c) : space_width(text) != 0;
}

static bool known_boundary_before(const char *start, const char *text)
{
    if (start == text)
        return true;
    --text;
    while (((unsigned char)*text & 0xc0) == 0x80)
        --text;
    return known_nonword(text);
}

static bool possible_boundary_before(const char *start, const char *text)
{
    return text == start || !ascii_word((unsigned char)text[-1]);
}

static void strip_comments(char *text, bool assembly)
{
    bool more_block_comments = true;
    for (char *p = text; *p;) {
        char *end = NULL;
        if (*p == '/' && p[1] == '*' && more_block_comments) {
            end = strstr(p + 2, "*/");
            if (end)
                end += 2;
            else
                more_block_comments = false;
        } else if ((*p == '/' && p[1] == '/') || (assembly && *p == '@')) {
            end = p + strcspn(p, "\n");
        }
        if (!end) {
            ++p;
            continue;
        }
        for (; p < end; ++p)
            if (*p != '\n')
                *p = ' ';
    }
}

struct declaration {
    const char *name;
    unsigned arguments;
    unsigned address_fields;
};

static bool mask_native_addresses(const char *code, char *masked)
{
    static const struct declaration declarations[] = {
        {"NATIVE_SETTING", 14, (1u << 2) | (1u << 10) | (1u << 12)},
        {"NATIVE_QFN_CONTAINER", 5, (1u << 1) | (1u << 3)},
    };
    /* Avoid quadratic scans of unbalanced or deeply nested declarations. */
    size_t budget = 16 * strlen(code) + 1024;
    for (const char *p = code; *p; ++p) {
        if (*p != 'N' || !known_boundary_before(code, p))
            continue;
        for (size_t i = 0; i < sizeof declarations / sizeof *declarations; ++i) {
            const struct declaration *rule = &declarations[i];
            if (!prefix(p, rule->name))
                continue;
            const char *open = skip_space(p + strlen(rule->name));
            if (*open != '(')
                continue;
            p = open;  /* The pattern ends at the opening parenthesis. */
            const char *starts[14], *ends[14], *begin = open + 1;
            size_t depth = 1;
            unsigned count = 0;
            bool closed = false;
            for (const char *arg = begin; *arg; ++arg) {
                if (!budget)
                    return false;
                --budget;
                if (*arg == '(')
                    ++depth;
                else if (*arg == ')')
                    --depth;
                if (depth && (depth != 1 || *arg != ','))
                    continue;
                if (count == rule->arguments)
                    break;
                starts[count] = begin;
                ends[count++] = arg;
                begin = arg + 1;
                if (!depth) {
                    closed = true;
                    break;
                }
            }
            if (closed && count == rule->arguments) {
                for (unsigned arg = 0; arg < count; ++arg) {
                    if (!(rule->address_fields & (1u << arg)))
                        continue;
                    const char *literal = skip_space(starts[arg]);
                    if (literal >= ends[arg] || !prefix(literal, "0x"))
                        continue;
                    size_t digits = 0;
                    while (digits < 8 && hex_digit((unsigned char)literal[2 + digits]))
                        ++digits;
                    if (digits >= 6 && skip_space(literal + 2 + digits) == ends[arg])
                        memset(masked + (literal - code), ' ', 2 + digits);
                }
            }
            break;
        }
    }
    return true;
}

static bool starts_hook(const char *p)
{
    static const char *const hooks[] = {
        "FM_HOOK_BL", "FM_HOOK_B", "FM_HOOK_WORD", "FM_HOOK_INSN", "FM_HOOK_CALL",
        "fm_hook_bl", "fm_hook_b", "fm_hook_word", "fm_hook_insn", "fm_hook_call",
        "FM_HOOK_ENTRY_ARGS", "X70MOD_RECORD",
    };
    for (size_t i = 0; i < sizeof hooks / sizeof *hooks; ++i)
        if (prefix(p, hooks[i]) && known_nonword(p + strlen(hooks[i])))
            return true;
    return false;
}

static void mask_hook_words(char *code)
{
    for (char *p = code; *p;) {
        if (!known_boundary_before(code, p) || !starts_hook(p)) {
            ++p;
            continue;
        }
        /* HOOK_ARGS consumes the rest of this line, not balanced arguments.
         * The inner regex blanks up to eight digits after lowercase 0x. */
        while (*p && *p != '\n') {
            if (p[0] == '0' && p[1] == 'x') {
                size_t digits = 0;
                while (digits < 8 && hex_digit((unsigned char)p[2 + digits]))
                    ++digits;
                if (digits >= 6) {
                    memset(p, ' ', 2 + digits);
                    p += 2 + digits;
                    continue;
                }
            }
            ++p;
        }
    }
}

static size_t raw_length(const char *p)
{
    size_t digits = 0;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        while (digits < 8 && hex_digit((unsigned char)p[2 + digits]))
            ++digits;
        return digits >= 6 && !ascii_word((unsigned char)p[2 + digits]) ? 2 + digits : 0;
    }
    if (prefix(p, "FUN_") || prefix(p, "DAT_")) {
        while (hex_digit((unsigned char)p[4 + digits]))
            ++digits;
        return digits && !ascii_word((unsigned char)p[4 + digits]) ? 4 + digits : 0;
    }
    return 0;
}

static bool check_raw(const char *path, const char *code)
{
    bool found = false;
    size_t line = 1;
    for (const char *p = code; *p;) {
        size_t width = possible_boundary_before(code, p) ? raw_length(p) : 0;
        if (width) {
            fprintf(stderr, "%s:%zu: raw firmware address or name '%.*s'"
                    " (use stock symbol names, or \"allow_raw\": true in mod.json)\n",
                    path, line, (int)width, p);
            p += width;
            found = true;
        } else if (*p++ == '\n') {
            ++line;
        }
    }
    return found;
}

static const char *stock_override(const char *p)
{
    static const char name[] = "x70_stock_choice_override";
    if (!prefix(p, name))
        return NULL;
    p += sizeof name - 1;
    if (prefix(p, "_register"))
        p += sizeof "_register" - 1;
    return !ascii_word((unsigned char)*p) ? p : NULL;
}

static const char *stock_enroll(const char *p)
{
    static const char name[] = "x70_stock_choice_enroll";
    return prefix(p, name) && !ascii_word((unsigned char)p[sizeof name - 1])
           ? p + sizeof name - 1 : NULL;
}

static const char *stock_declaration(const char *p)
{
    static const char type[] = "x70_persistent_stock_choice";
    if (!prefix(p, "struct") || !space_width(p + sizeof "struct" - 1))
        return NULL;
    p = skip_space(p + sizeof "struct" - 1);
    if (!prefix(p, type) || !space_width(p + sizeof type - 1))
        return NULL;
    p = skip_space(p + sizeof type - 1);
    /* The regex excludes a pointer star immediately after optional space. */
    const char *begin = p;
    while (ascii_word((unsigned char)*p) || ((unsigned char)*p >= 0x80 && !space_width(p)))
        ++p;
    return p != begin ? p : NULL;
}

static bool check_stock_choices(const char *path, const char *code, bool trusted)
{
    static const char *(*const patterns[])(const char *) = {stock_override, stock_enroll, stock_declaration};
    bool found = false;
    for (size_t i = 0; i < (trusted ? 1 : sizeof patterns / sizeof *patterns); ++i) {
        size_t line = 1;
        for (const char *p = code; *p;) {
            const char *end = possible_boundary_before(code, p) ? patterns[i](p) : NULL;
            if (end) {
                fprintf(stderr, "%s:%zu: stock-choice registration must use X70_STOCK_CHOICE"
                        " with a stable settings key and value names\n", path, line);
                found = true;
                for (; p < end; ++p)
                    line += *p == '\n';
            } else if (*p++ == '\n') {
                ++line;
            }
        }
    }
    return found;
}

static char *read_text(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    char *text = NULL;
    if (fseek(file, 0, SEEK_END))
        goto fail;
    long size = ftell(file);
    if (size < 0 || size > MAX_SOURCE_SIZE || fseek(file, 0, SEEK_SET))
        goto fail;
    text = malloc((size_t)size + 1);
    if (!text || fread(text, 1, (size_t)size, file) != (size_t)size ||
        fgetc(file) != EOF || ferror(file) || memchr(text, 0, (size_t)size))
        goto fail;
    text[size] = '\0';
    char *out = text;
    for (const char *p = text; *p;) {
        uint32_t rune;
        size_t width = decode(p, &rune);
        if (!width)
            goto fail;
        if (*p == '\r') {
            *out++ = '\n';
            p += p[1] == '\n' ? 2 : 1;
        } else {
            memmove(out, p, width);
            out += width;
            p += width;
        }
    }
    *out = '\0';
    fclose(file);
    return text;
fail:
    free(text);
    fclose(file);
    return NULL;
}

static bool assembly_path(const char *path, bool stock)
{
    if (stock) {
        const char *slash = strrchr(path, '/');
        path = slash ? slash + 1 : path;
        /* pathlib treats leading dots as part of the basename, not a suffix. */
        while (*path == '.')
            ++path;
    }
    size_t n = strlen(path);
    return n >= (stock ? 3u : 2u) && !strcmp(path + n - 2, ".S");
}

static int lint(const char *path, bool raw, bool stock, bool trusted)
{
    char *text = read_text(path);
    if (!text) {
        fprintf(stderr, "%s: ARM32 lint could not read bounded UTF-8 source\n", path);
        return 2;
    }
    char *code = malloc(strlen(text) + 1);
    if (!code) {
        free(text);
        return 2;
    }
    bool found = false;
    if (stock) {
        strcpy(code, text);
        strip_comments(code, assembly_path(path, true));
        found = check_stock_choices(path, code, trusted);
    }
    if (raw) {
        if (!stock || assembly_path(path, false) != assembly_path(path, true)) {
            strcpy(code, text);
            strip_comments(code, assembly_path(path, false));
        }
        strcpy(text, code);
        if (!mask_native_addresses(code, text)) {
            fprintf(stderr, "%s: native metadata declarations exceed ARM32 lint's scan limit\n", path);
            free(code);
            free(text);
            return 2;
        }
        mask_hook_words(text);
        found |= check_raw(path, text);
    }
    free(code);
    free(text);
    return found ? 1 : 0;
}

int main(int argc, char **argv)
{
    bool raw = false, stock = false, trusted = false;
    for (int i = 1; i + 1 < argc; ++i) {
        if (!strcmp(argv[i], "--raw"))
            raw = true;
        else if (!strcmp(argv[i], "--stock-choice"))
            stock = true;
        else if (!strcmp(argv[i], "--trusted-stock-choice"))
            trusted = true;
        else
            goto usage;
    }
    if (argc >= 2 && !prefix(argv[argc - 1], "--") && (!trusted || stock))
        return lint(argv[argc - 1], raw, stock, trusted);
usage:
    fprintf(stderr, "Usage: %s [--raw] [--stock-choice] [--trusted-stock-choice] PATH\n", argv[0]);
    return 2;
}
