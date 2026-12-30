/* Host stand-in for the firmware mod header. */
#ifndef DECLARED_HOST_X70MOD_H
#define DECLARED_HOST_X70MOD_H
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define X70_SHARED
#endif
