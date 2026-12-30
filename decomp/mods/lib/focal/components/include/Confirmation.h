#ifndef FOCAL_CONFIRMATION_H
#define FOCAL_CONFIRMATION_H

#include <stdint.h>

#include "focal_lazy_list.h"
#include "focal_list_page.h"
#include "SettingsSummary.h"

#define FOCAL_CONFIRMATION_LINES 5u

enum { FOCAL_CONFIRMATION_Z = 60 };

struct x70_menu_node;

/* Optional body drawn during declaration, after the message lines. */
struct Focal_ConfirmationContent {
    void (*draw)(const void *context);
    const void *context;
    float height;
    Clay_Color background, text;
};

/* App-owned message data read while the alert is declared. */
struct Focal_Confirmation {
    const struct x70_menu_node *node;
    struct Focal_Row title;
    struct Focal_Text lines[FOCAL_CONFIRMATION_LINES];
    struct Focal_Text accept, cancel;
    /* Optional third choice, placed between accept and cancel. */
    struct Focal_Text alternate;
    unsigned char line_count;
    /* It tells about work that still runs: no answer puts it away, its caller does when the work ends (MenuModal). */
    unsigned char stays;
    struct Focal_SettingsSummary summary;
    /* A screen-centered body measured at the available message width. */
    struct Focal_ConfirmationContent (*body)(struct Focal_Confirmation *dialog, float width);
};

struct Focal_ConfirmationDelegate {
    void (*focused)(void *context, unsigned int index);
    void (*rows)(void *context, const struct Focal_LazyRows *rows);
    void (*answered)(void *context, int accepted, int dismissed);
    void (*moved_out)(void *context);
    void (*alternate)(void *context);
};

struct Focal_ConfirmationProps {
    uint32_t id;
    const struct Focal_Confirmation *dialog;
    const struct Focal_ConfirmationDelegate *delegate;
    void *context;
    struct Focal_FocusRequest focus;
    uint32_t anchor;
    uint32_t underneath;
    unsigned char presented, single, accent;
    /* A plain alert: no title bar and no danger border; the message sits on
     * the panel's gray. */
    unsigned char plain;
    /* Keep the action focus at the ends instead of wrapping between accept and
     * cancel. Stock's dialogs clamp; the X70 keeps the component's wrap. */
    unsigned char no_wrap;
    unsigned char attach_to_root;
    unsigned char wide;
    /* Optional title and outline colors. Zero alpha uses the theme's alert. */
    Clay_Color alert_color, alert_ink;
    struct Focal_ConfirmationContent content;
};

void Focal_Confirmation(struct Focal_ConfirmationProps props);
void Focal_Confirmation_setSummary(struct Focal_Confirmation *dialog, struct Focal_SettingsSummary summary);
#define FOCAL_CONFIRMATION(...) Focal_Confirmation((struct Focal_ConfirmationProps){__VA_ARGS__})

#endif
