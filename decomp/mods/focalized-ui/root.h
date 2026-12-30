#ifndef FOCALIZED_ROOT_H
#define FOCALIZED_ROOT_H

#include "app.h"

struct Focalized_RootProps {
    enum Focalized_AppChoice app;
    uint32_t opening;
    struct Focalized_AppOpening open;
    /* The session is not closed: the app is on screen. */
    unsigned char shown;
    /* Shown, the app reads stock's values as it is laid out: Q, a menu page
     * below its root, a network operation at any depth or a closing app. */
    unsigned char reads_stock;
};
void Focalized_Root(struct Focalized_RootProps props);
#define FOCALIZED_ROOT(...) \
    Focalized_Root((struct Focalized_RootProps){__VA_ARGS__})

extern const struct Focalized_AppDelegate Focalized_sessionAppDelegate;

#endif
