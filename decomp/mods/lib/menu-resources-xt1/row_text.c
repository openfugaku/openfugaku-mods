#include "xt1_row_text.h"
#include "x70mod.h"
#include "ui/menus/selection_renderer_views.h"

#include <limits.h>
#include <stdint.h>

extern const unsigned char __x70mod_region_start[];
extern const unsigned char __x70mod_region_end[];
extern void overlay_draw_selection_tree(void);
extern void overlay_draw_grid_resource_with_mode(int column, int row,
                                                  unsigned int resource,
                                                  int mode);
extern int overlay_draw_selection_value(
    struct ov48u_selection_value_request *request);
extern void xt1_stock_text_draw_bytes(const char *text, int x, int y,
                                      int font_height, uint16_t width,
                                      uint16_t height);

#define XT1_POPUP_REQUEST_COLUMN 13
#define XT1_POPUP_FALLBACK_COLUMN 14

static int region_contains(uintptr_t start, uintptr_t end,
                           uintptr_t address, uintptr_t size)
{
    return start < end && address >= start && address < end &&
           size <= end - address;
}

static int supported_text(const struct xt1_row_text_resource *resource,
                          uintptr_t start, uintptr_t end)
{
    uintptr_t text_address = (uintptr_t)resource->text;
    unsigned int length;

    if (resource->magic != XT1_ROW_TEXT_RESOURCE_MAGIC || !resource->text ||
        resource->text_fn || resource->icon || resource->indent != 0 ||
        resource->row_label != XT1_ROW_TEXT_PLAIN || resource->dimmed ||
        resource->fit_width || !region_contains(start, end, text_address, 1))
        return 0;

    for (length = 0; length <= XT1_ROW_TEXT_MAX_BYTES; ++length) {
        uintptr_t address;
        unsigned char byte;

        if (length > UINTPTR_MAX - text_address) return 0;
        address = text_address + length;
        if (!region_contains(start, end, address, 1)) return 0;
        byte = *(const unsigned char *)address;
        if (!byte) return length != 0;
        if (length == XT1_ROW_TEXT_MAX_BYTES || byte < 0x20 || byte > 0x7e)
            return 0;
    }
    return 0;
}

void xt1_row_text_selection_resource(int column, int row,
                                    unsigned int resource_id, int mode)
{
    uintptr_t start = (uintptr_t)__x70mod_region_start;
    uintptr_t end = (uintptr_t)__x70mod_region_end;
    uintptr_t resource_address = (uintptr_t)resource_id;
    const struct xt1_row_text_resource *resource;

    if (!(start < end && resource_address >= start && resource_address < end)) {
        overlay_draw_grid_resource_with_mode(column, row, resource_id, mode);
        return;
    }

    if ((resource_address & 3u) ||
        !region_contains(start, end, resource_address, sizeof(*resource)) ||
        mode != 1 || column < 1 || column > 32 || row < 1 || row > 32)
        return;

    resource = (const struct xt1_row_text_resource *)resource_address;
    if (!supported_text(resource, start, end)) return;

    /* overlay_draw_grid_resource_with_mode uses (column-1)*20 and
     * (row-1)*24. This path is the plain text origin (row_label 0), so no
     * list/card icon advance is guessed here. The all-0xffff tuple preserves
     * the XT1 byte-text wrapper's native font and box defaults. */
    xt1_stock_text_draw_bytes(resource->text, (column - 1) * 20,
                              (row - 1) * 24, 0xffff, 0xffff, 0xffff);
}

/* overlay_draw_selection_tree's popup fallback draws request.resource at
 * grid column 14 and the request row. Use that checked stock origin directly;
 * request.column is 13 and is not interchangeable with the fallback column.
 * A nonzero result means this request is consumed, not necessarily rendered:
 * an unsupported mod pointer must never reach either stock renderer. */
int xt1_popup_selection_resource(
    struct ov48u_selection_value_request *request)
{
    uintptr_t start = (uintptr_t)__x70mod_region_start;
    uintptr_t end = (uintptr_t)__x70mod_region_end;
    uintptr_t resource_address;
    const struct xt1_row_text_resource *resource;

    if (!request) return 1;
    resource_address = (uintptr_t)request->resource;
    if (!(start < end && resource_address >= start && resource_address < end))
        return overlay_draw_selection_value(request);

    if ((resource_address & 3u) ||
        !region_contains(start, end, resource_address, sizeof(*resource)) ||
        request->column != XT1_POPUP_REQUEST_COLUMN ||
        request->row < 1 || request->row > 32)
        return 1;

    resource = (const struct xt1_row_text_resource *)resource_address;
    if (!supported_text(resource, start, end)) return 1;

    xt1_stock_text_draw_bytes(resource->text,
                              (XT1_POPUP_FALLBACK_COLUMN - 1) * 20,
                              (request->row - 1) * 24,
                              0xffff, 0xffff, 0xffff);
    return 1;
}

FM_HOOK_CALL(overlay_draw_selection_tree,
              overlay_draw_grid_resource_with_mode, 1,
              xt1_row_text_selection_resource);
FM_HOOK_CALL(overlay_draw_selection_tree,
              overlay_draw_selection_value, 1,
              xt1_popup_selection_resource);
FM_HOOK_CALL(overlay_draw_selection_tree,
              overlay_draw_selection_value, 2,
              xt1_popup_selection_resource);
