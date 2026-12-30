#ifndef XT1_ROW_TEXT_H
#define XT1_ROW_TEXT_H

#include <stdint.h>

/* XT1's adapter accepts the shared 28-byte resource record only as a narrow
 * static-text view. It intentionally does not implement the X70 icon-column,
 * callback, dimming, or fit-width resource features. */
#define XT1_ROW_TEXT_RESOURCE_MAGIC 0x58545852u
#define XT1_ROW_TEXT_PLAIN 0
#define XT1_ROW_TEXT_MAX_BYTES 32u

struct xt1_row_text_resource {
    uint32_t magic;
    const char *text;
    const char *(*text_fn)(const struct xt1_row_text_resource *resource);
    uint32_t icon;
    int16_t indent;
    int16_t row_label;
    int (*dimmed)(const struct xt1_row_text_resource *resource);
    uint32_t fit_width;
};

struct ov48u_selection_value_request;

_Static_assert(sizeof(struct xt1_row_text_resource) == 28,
               "XT1 row text resource ABI size");
_Static_assert(__builtin_offsetof(struct xt1_row_text_resource, text) == 4,
               "XT1 row text pointer offset");
_Static_assert(__builtin_offsetof(struct xt1_row_text_resource, text_fn) == 8,
               "XT1 row text callback offset");
_Static_assert(__builtin_offsetof(struct xt1_row_text_resource, icon) == 12,
               "XT1 row text icon offset");
_Static_assert(__builtin_offsetof(struct xt1_row_text_resource, indent) == 16,
               "XT1 row text indent offset");
_Static_assert(__builtin_offsetof(struct xt1_row_text_resource, row_label) == 18,
               "XT1 row text class offset");
_Static_assert(__builtin_offsetof(struct xt1_row_text_resource, dimmed) == 20,
               "XT1 row text dimming offset");
_Static_assert(__builtin_offsetof(struct xt1_row_text_resource, fit_width) == 24,
               "XT1 row text fit offset");

#define XT1_ROW_TEXT_RESOURCE(name, value) \
    const struct xt1_row_text_resource name \
        __attribute__((used, aligned(4))) = { \
            .magic = XT1_ROW_TEXT_RESOURCE_MAGIC, .text = (value), \
            .row_label = XT1_ROW_TEXT_PLAIN \
        }

#define XT1_ROW_TEXT_ID(resource) ((unsigned int)(uintptr_t)&(resource))

/* Render static printable ASCII at the XT1 selection-tree grid origin.
 * Non-mod IDs retain the original grid-resource call exactly. An invalid or
 * unsupported resource inside the mod region is intentionally left undrawn. */
void xt1_row_text_selection_resource(int column, int row,
                                    unsigned int resource_id, int mode);

/* Nonzero consumes a popup request so stock cannot interpret a mod pointer.
 * Unsupported mod resources are suppressed without drawing; non-mod resource
 * IDs are delegated to the original stock value renderer unchanged. */
int xt1_popup_selection_resource(
    struct ov48u_selection_value_request *request);

#endif
