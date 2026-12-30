#ifndef TOUCH_STOCK_HOLD_HOST_OSAL_STATE_H
#define TOUCH_STOCK_HOLD_HOST_OSAL_STATE_H

struct TouchContact {
    int contact_code;
    union { unsigned short reserved_04; struct { unsigned char active, reserved05; }; };
    unsigned short x;
    unsigned short y;
    union { unsigned short reserved_0a; struct { unsigned char pressure, reserved0b; }; };
};

struct TouchEvent {
    unsigned char reserved_00;
    unsigned char kind;
    unsigned short reserved_02;
    struct TouchContact contacts[2];
};

typedef char TouchEventSizeCheck[sizeof(struct TouchEvent) == 28 ? 1 : -1];

#endif
