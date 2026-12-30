#pragma once
#define X70_LIFETIME_BUSY 1
int x70_lifetime_hold(int (*stop)(void *context), void *context);
