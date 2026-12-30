#ifndef FM_FREESTANDING_STDIO_H
#define FM_FREESTANDING_STDIO_H

#include <stddef.h>
#include <stdarg.h>

typedef struct fm_FILE FILE;

extern FILE *stderr;

int printf(const char *format, ...);
int fprintf(FILE *stream, const char *format, ...);
int snprintf(char *buffer, size_t size, const char *format, ...);
int vsnprintf(char *buffer, size_t size, const char *format, va_list arguments);
int setbuf(FILE *stream, char *buffer);

#endif
