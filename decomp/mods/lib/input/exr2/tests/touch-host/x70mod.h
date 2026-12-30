#ifndef X70MOD_H
#define X70MOD_H
/* Host stand-in: the check calls the replacements itself. */
#define X70_SHARED
#define X70MOD_KIND_BL 0
#define X70MOD_RECORD(kind, site, replacement, stock, name) \
    __attribute__((unused)) static const void *X70MOD_JOIN(record_, __COUNTER__) = (replacement)
#define X70MOD_JOIN(a, b) X70MOD_PASTE(a, b)
#define X70MOD_PASTE(a, b) a##b
#endif
