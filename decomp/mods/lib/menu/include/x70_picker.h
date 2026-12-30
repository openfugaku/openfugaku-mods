#ifndef X70_PICKER_H
#define X70_PICKER_H
#include "x70_menu.h"

/* Opt in with menu/picker. Immutable entries; no setting or Apply operation.
 * Printable ASCII: name <=32 bytes, description <=96 bytes (three lines).
 * Bitmap ids must resolve through the stock getters, including consumer
 * table extensions and X70_BITMAP_RESOURCE declarations. */
enum x70_picker_result {
    X70_PICKER_OK=0,
    X70_PICKER_INVALID_OR_BUSY=-1,
    X70_PICKER_BITMAP_UNRESOLVED=-2
};
struct x70_picker_entry { unsigned int bitmap; const char *name, *description; };
struct x70_picker;
typedef void (*x70_picker_callback)(const struct x70_picker *, unsigned int index);
struct x70_picker_row {
    unsigned short name[33], description[3][33];
};
struct x70_picker_storage {
    unsigned int capacity, prepared;
    const struct x70_picker *owner;
    struct x70_picker_row *rows;
    struct x70_menu_record *records;
    struct x70_menu_child *children;
};
#define X70_PICKER_STORAGE(name, entries) \
    static X70_SHARED struct x70_picker_row name##_rows[sizeof(entries)/sizeof((entries)[0])]; \
    static X70_SHARED struct x70_menu_record name##_records[sizeof(entries)/sizeof((entries)[0])]; \
    static X70_SHARED struct x70_menu_child name##_children[sizeof(entries)/sizeof((entries)[0])+1]; \
    static X70_SHARED struct x70_picker_storage name = { \
        sizeof(entries)/sizeof((entries)[0]), 0, 0, name##_rows, name##_records, name##_children }
struct x70_picker {
    const struct x70_picker_entry *entries;
    unsigned int count;
    struct x70_picker_storage *storage;
    x70_picker_callback highlighted, activated, back;
    void *user;
};
/* UI task. 0 success, -1 invalid/busy, -2 unresolvable bitmap (see above).
 * From a menu action, open then return
 * rewritten BACK; presentation waits for cursor inactivity and C_REC 4/5.
 * One host at a time. Callbacks may close this picker and mount another host.
 * OK/BACK are consumed, including repeats/releases after close. */
int x70_picker_open(const struct x70_picker *, unsigned int initial);
/* Existing menu/canvas-host lifetime: bind/unbind are quiet data operations.
 * The host owns input, row movement, close/redraw and live notices. Call select
 * from its row callback, ready from its UI readiness callback after close. */
int x70_picker_bind(const struct x70_picker *, const struct x70_menu_item *overlay, unsigned int initial);
int x70_picker_select(const struct x70_picker *, unsigned int index);
int x70_picker_ready(void); /* 1 ready, 0 close barrier pending, -1 inactive */
int x70_picker_close(const struct x70_picker *);
const struct x70_picker *x70_picker_active(void);
unsigned int x70_picker_index(void);
/* Overlay owner's existing scene/input routes, not consumer drawing APIs. */
int x70_picker_scene(void);
int x70_picker_overlay_repeats(const struct x70_menu_item *);
#endif
