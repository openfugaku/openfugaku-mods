#ifndef X70_MTAR_STDIO_H
#define X70_MTAR_STDIO_H
#include <stddef.h>
/* Declarations only for upstream's unused FILE backend. GC discards it. */
void *fopen(const char *,const char *);
int fclose(void *),fseek(void *,long,int);
size_t fread(void *,size_t,size_t,void *),fwrite(const void *,size_t,size_t,void *);
int sscanf(const char *,const char *,...);
#define SEEK_SET 0
#endif
