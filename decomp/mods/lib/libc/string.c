/* Freestanding byte operations for mod code, independent of firmware exports. */
#include <string.h>
#include <stdint.h>

/* Character buffers may alias any object. Word transfers use the same
 * rule once both pointers are aligned, without reading past the range. */
typedef uint32_t memory_word __attribute__((__may_alias__));

void *memcpy(void *dest, const void *src, size_t n)
{
    unsigned char *d = dest;
    const unsigned char *s = src;
    if (((uintptr_t)d & 3u) == ((uintptr_t)s & 3u)) {
        while (n && ((uintptr_t)d & 3u)) { *d++ = *s++; --n; }
        while (n >= 32) {
            memory_word *dw = (memory_word *)d;
            const memory_word *sw = (const memory_word *)s;
            dw[0] = sw[0]; dw[1] = sw[1]; dw[2] = sw[2]; dw[3] = sw[3];
            dw[4] = sw[4]; dw[5] = sw[5]; dw[6] = sw[6]; dw[7] = sw[7];
            d += 32; s += 32; n -= 32;
        }
        while (n >= 4) {
            *(memory_word *)d = *(const memory_word *)s;
            d += 4; s += 4; n -= 4;
        }
    }
    while (n--) *d++ = *s++;
    return dest;
}

void *memmove(void *dest, const void *src, size_t n)
{
    unsigned char *d = dest;
    const unsigned char *s = src;
    if ((uintptr_t)d <= (uintptr_t)s) {
        while (n--) *d++ = *s++;
    } else {
        while (n) { --n; d[n] = s[n]; }
    }
    return dest;
}

void *memset(void *dest, int value, size_t n)
{
    unsigned char *d = dest;
    memory_word word = (unsigned char)value;
    word |= word << 8;
    word |= word << 16;
    while (n && ((uintptr_t)d & 3u)) { *d++ = (unsigned char)value; --n; }
    while (n >= 32) {
        memory_word *dw = (memory_word *)d;
        dw[0] = word; dw[1] = word; dw[2] = word; dw[3] = word;
        dw[4] = word; dw[5] = word; dw[6] = word; dw[7] = word;
        d += 32; n -= 32;
    }
    while (n >= 4) { *(memory_word *)d = word; d += 4; n -= 4; }
    while (n--) *d++ = (unsigned char)value;
    return dest;
}

int memcmp(const void *left, const void *right, size_t n)
{
    const unsigned char *a = left, *b = right;
    if (((uintptr_t)a & 3u) == ((uintptr_t)b & 3u)) {
        while (n && ((uintptr_t)a & 3u)) {
            if (*a != *b) return (int)*a - (int)*b;
            ++a; ++b; --n;
        }
        while (n >= 4 && *(const memory_word *)a == *(const memory_word *)b) {
            a += 4; b += 4; n -= 4;
        }
    }
    while (n--) {
        if (*a != *b) return (int)*a - (int)*b;
        ++a;
        ++b;
    }
    return 0;
}

size_t strlen(const char *s)
{
    const char *end = s;
    while (*end) ++end;
    return (size_t)(end - s);
}

int strcmp(const char *left, const char *right)
{
    const unsigned char *a = (const unsigned char *)left;
    const unsigned char *b = (const unsigned char *)right;
    while (*a && *a == *b) { ++a; ++b; }
    return (int)*a - (int)*b;
}

int strncmp(const char *left, const char *right, size_t n)
{
    const unsigned char *a = (const unsigned char *)left;
    const unsigned char *b = (const unsigned char *)right;
    while (n--) {
        if (*a != *b || !*a) return (int)*a - (int)*b;
        ++a;
        ++b;
    }
    return 0;
}

char *strcpy(char *dest, const char *src)
{
    char *d = dest;
    while ((*d++ = *src++))
        ;
    return dest;
}

/* GCC rewrites strcpy(d + strlen(d), s) and strcpy-then-strlen into these. */
char *strcat(char *dest, const char *src)
{
    strcpy(dest + strlen(dest), src);
    return dest;
}

char *stpcpy(char *dest, const char *src)
{
    while ((*dest = *src++))
        ++dest;
    return dest;
}

char *strchr(const char *s, int c)
{
    unsigned char wanted = (unsigned char)c;
    for (;;) {
        if ((unsigned char)*s == wanted) return (char *)s;
        if (!*s) return 0;
        ++s;
    }
}

char *strstr(const char *haystack, const char *needle)
{
    size_t length;
    if (!*needle) return (char *)haystack;
    length = strlen(needle);
    for (; *haystack; ++haystack)
        if (*haystack == *needle && !memcmp(haystack, needle, length))
            return (char *)haystack;
    return 0;
}
