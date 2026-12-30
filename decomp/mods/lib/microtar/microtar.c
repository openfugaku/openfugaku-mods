#include <stdio.h>
/* Upstream only formats octal header fields: keep stdio out of the firmware. */
static int mtar_octal(char *out,const char *format,unsigned int value)
{
    char digits[12]; unsigned int n=0,i,width=format[1]=='0'?6:0;
    do {digits[n++]=(char)('0'+(value&7));value>>=3;} while(value);
    for(i=n;i<width;i++)*out++='0';
    for(i=n;i;i--)*out++=digits[i-1];
    *out=0;return n>width?n:width;
}
#define sprintf mtar_octal
#include "../../../../repos/microtar/src/microtar.c"
