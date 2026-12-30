#include "shape_aspect.h"
#include "fm_hook.h"
#include "xpp_menu_entries.h"

/* image_dimensions_text() (0x23fa948) -> "6000x4000(24M)   ", the selected
 * IMAGE SIZE's pixels, in a static buffer. The Fn chooser's detail tile calls it
 * from 0x2429254 (target symbol detail_tile_dimensions_return); while an added
 * chooser is open the tile shows the crop of that size instead, as the X70 does
 * for its added ratios (16x8-aligned, centred). */
extern char detail_tile_dimensions_return[];
char xt20_aspect_dimensions_text[24];
typedef const char *dimensions_text_fn(void);
void image_dimensions_text_hook_stock(void);   /* defined by FM_HOOK_ENTRY_ARGS below */

static const char *number_at(const char *text, unsigned int *value)
{
    unsigned int digits = 0;
    *value = 0;
    while (*text >= '0' && *text <= '9' && digits < 6) { *value = *value * 10 + (unsigned int)(*text++ - '0'); ++digits; }
    return digits ? text : 0;
}

static char *put_number(char *out, unsigned int value)
{
    char reverse[10];
    unsigned int count = 0;
    do { reverse[count++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (count) *out++ = reverse[--count];
    return out;
}

int image_dimensions_text_hook(unsigned int *args)
{
    const char *stock, *text;
    unsigned int width, height, megapixels, length;
    image_aspect_ratio_t ratio;
    struct image_aspect_bounds bounds;
    char *out;
    if ((!xpp_menu_chooser_entry() && !xpp_menu_chooser_item()) || args[-1] != (unsigned int)detail_tile_dimensions_return) return 0;
    stock = FM_ENTRY_ARGS_STOCK(image_dimensions_text_hook, dimensions_text_fn)();
    args[0] = (unsigned int)stock;
    text = number_at(stock, &width);
    if (!text || *text++ != 'x' || !(text = number_at(text, &height)) || *text != '(') return 1;
    ratio = shape_aspect_ratio_current();
    if (shape_aspect_ratio_native(ratio)) return 1;
    if (!image_aspect_bounds_for(ratio, width, height, 16, 8, &bounds)) return 1;
    megapixels = (bounds.width * bounds.height + 500000) / 1000000;
    out = put_number(xt20_aspect_dimensions_text, bounds.width);
    *out++ = 'x';
    out = put_number(out, bounds.height);
    *out++ = '(';
    out = put_number(out, megapixels);
    *out++ = 'M'; *out++ = ')';
    for (length = 0; stock[length] && length < sizeof xt20_aspect_dimensions_text - 1; ++length) {}
    while ((unsigned int)(out - xt20_aspect_dimensions_text) < length) *out++ = ' ';
    *out = 0;
    args[0] = (unsigned int)xt20_aspect_dimensions_text;
    return 1;
}

FM_HOOK_ENTRY_ARGS(image_dimensions_text, image_dimensions_text_hook);
