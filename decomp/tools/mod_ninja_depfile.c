/* Rebase GCC's Make depfile from a staged ARM source view to physical paths. */
#define _XOPEN_SOURCE 700

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

struct token {
    char *text;
    size_t size;
    size_t capacity;
};

static void append(struct token *token, int ch)
{
    if (token->size == token->capacity) {
        size_t capacity = token->capacity ? 2 * token->capacity : 256;
        char *text = realloc(token->text, capacity);
        if (!text) {
            perror("ARM32 depfile token");
            exit(EXIT_FAILURE);
        }
        token->text = text;
        token->capacity = capacity;
    }
    token->text[token->size++] = (char)ch;
}

static void write_path(FILE *out, const char *path)
{
    for (size_t slashes = 0; *path; ++path) {
        if (*path == ' ' || *path == '\t') {
            /* Make doubles the original slashes immediately before a blank. */
            for (size_t i = 0; i <= slashes; ++i)
                fputc('\\', out);
        } else if (*path == '#' || *path == ':') {
            fputc('\\', out);
        } else if (*path == '$') {
            fputc('$', out);
        }
        fputc(*path, out);
        slashes = *path == '\\' ? slashes + 1 : 0;
    }
}

static bool write_dependency(FILE *out, struct token *token)
{
    if (!token->size)
        return true;
    append(token, '\0');
    /* Resolving against GCC's cwd also honors `..` after a directory alias.
       Ninja otherwise collapses those segments before following symlinks. */
    char *resolved = realpath(token->text, NULL);
    if (!resolved) {
        perror(token->text);
        return false;
    }
    fputc(' ', out);
    write_path(out, resolved);
    free(resolved);
    token->size = 0;
    return true;
}

static bool rebase(FILE *in, FILE *out, const char *target)
{
    /* The compile edge always uses `-MD -MT object`, without `-MP`. */
    for (const char *label = "object:"; *label; ++label) {
        if (getc(in) != *label)
            return false;
    }
    write_path(out, target);
    fputc(':', out);

    struct token token = {0};
    bool ok = false, has_dependency = false;
    for (;;) {
        int ch = getc(in);
        size_t slashes = 0;
        while (ch == '\\') {
            ++slashes;
            ch = getc(in);
        }
        bool blank = ch == ' ' || ch == '\t';
        bool escaped_blank = blank && (slashes % 2);
        bool continued = ch == '\n' && slashes;
        if (escaped_blank)
            slashes /= 2;
        else if (slashes && (continued || ch == '#'))
            --slashes;
        for (size_t i = 0; i < slashes; ++i)
            append(&token, '\\');

        if (continued)
            continue;
        if (!escaped_blank && (blank || ch == '\n' || ch == EOF)) {
            has_dependency |= token.size != 0;
            if (!write_dependency(out, &token))
                break;
            if (ch == EOF) {
                fputc('\n', out);
                ok = has_dependency && !ferror(in) && !ferror(out);
                break;
            }
        } else {
            if (ch == '\0' || ch == '\r' || (ch == '$' && getc(in) != '$'))
                break;
            append(&token, ch);
        }
    }
    free(token.text);
    return ok;
}

int main(int argc, char **argv)
{
    if (argc != 4 || argv[3][0] != '/') {
        fprintf(stderr, "Usage: %s GCC_DEPFILE NINJA_DEPFILE ABSOLUTE_TARGET\n", argv[0]);
        return EXIT_FAILURE;
    }
    FILE *in = fopen(argv[1], "r");
    if (!in) {
        perror(argv[1]);
        return EXIT_FAILURE;
    }
    FILE *out = fopen(argv[2], "w");
    if (!out) {
        perror(argv[2]);
        fclose(in);
        return EXIT_FAILURE;
    }
    bool ok = rebase(in, out, argv[3]);
    fclose(in);
    if (fclose(out) || !ok) {
        remove(argv[2]);
        fprintf(stderr, "Could not rebase GCC dependencies from %s\n", argv[1]);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
