/* Minimal <string.h> for the freestanding ARM32 build. */
#ifndef NUTTX_NET_ARM_STRING_H
#define NUTTX_NET_ARM_STRING_H

#include <stddef.h>

void *memcpy(void *destination, const void *source, size_t count);
void *memmove(void *destination, const void *source, size_t count);
void *memset(void *destination, int value, size_t count);
int memcmp(const void *left, const void *right, size_t count);
size_t strlen(const char *string);
int strcmp(const char *left, const char *right);
int strncmp(const char *left, const char *right, size_t count);
char *strcpy(char *destination, const char *source);
char *strchr(const char *string, int character);
char *strtok_r(char *string, const char *delimiter, char **save);
size_t strlcpy(char *destination, const char *source, size_t size);

#endif /* NUTTX_NET_ARM_STRING_H */
