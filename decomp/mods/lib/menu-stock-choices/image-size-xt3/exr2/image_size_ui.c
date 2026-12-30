/* IMAGE SIZE's own texts, for every aspect ratio: the dimensions and
 * megapixels in the Q menu and under the choices. */
#include "x70mod.h"
#include "api.h"
#include "shape_aspect.h"
#include "fm_ui_input.h"
#include "pixel_footer.h"
#include "ui/menus/overlay_menu_ui_state.h"
#include "ui/menus/output_state.h"
#include "ui/menus/ui_drawing.h"
#include "ui/record/ui_input_settings.h"
#include "x70_menu.h"

extern unsigned int overlay_category_matrix_value(unsigned int selection);

/* The size stock's drawing state holds, at the selected body's offset. */
static inline int shown_size(void)
{
    const size_t offset = (size_t)((const char *)&FM_UI_INPUT(ea_pixel) - (const char *)&ui_input_settings);
    return *(const int *)((const char *)ov48_ui.value + offset);
}

/* The footer strip, in the overlay's text grid. */
enum { FOOTER_ROW = 19, SIZE_COLUMN = 3, FRAMES_COLUMN = 21, FRAMES_LABEL_COLUMN = 27 };
enum { FRAMES_MOST = 99999 };
enum { PAD_WITH_SPACES = 2 };
struct picture_size { unsigned int width, height, megapixels; };

static int read_picture_size(struct picture_size *picture, int size)
{
    if (!image_size_dimensions(size, shape_aspect_ratio_current(), &picture->width, &picture->height))
        return 0;
    /* The routine answers in tenths of a megapixel. */
    picture->megapixels = overlay_round_scaled_percentage(picture->width, picture->height) / 10;
    return picture->megapixels != 0;
}

static char *put_number(char *at, unsigned int value, int digits, const char *after)
{
    char number[16] = {0};
    const char *from = number;

    overlay_format_number_with_zero((unsigned char *)number, (int)value, digits, PAD_WITH_SPACES);
    while (*from) *at++ = *from++;
    while (*after) *at++ = *after++;
    *at = 0;
    return at;
}

static char *put_height(char *at, const struct picture_size *picture, const char *after)
{
    at = put_number(at, picture->height, 4, "(");
    return put_number(at, picture->megapixels, 2, after);
}

/* The Q menu's value; the spaces clear a longer one drawn before it. */
void ov48_format_image_size_text(unsigned int selection, char *destination)
{
    struct picture_size picture;

    (void)selection;
    if (read_picture_size(&picture, shown_size()))
        put_height(put_number(destination, picture.width, 4, "x"), &picture, "M)   ");
}
FM_OVERRIDE(ov48_format_image_size_text);

/* L, M and S hold their aspect choices four apart. */
static int highlighted_size(unsigned int selection)
{
    return selection == 1 || selection == 5 || selection == 9 ? (int)(selection / 4) : shown_size();
}

static void draw_frames_left(unsigned int selection, unsigned int frame_text, unsigned int frames_text)
{
    char text[16] = {0};
    unsigned int frames = overlay_category_matrix_value(selection);

    if (frames > FRAMES_MOST) frames = FRAMES_MOST;
    put_number(text, frames, 5, "");
    overlay_set_grid_text(FRAMES_COLUMN, FOOTER_ROW, text);
    overlay_draw_grid_resource(FRAMES_LABEL_COLUMN, FOOTER_ROW, frames < 2 ? frame_text : frames_text);
}

/* This footer fills the help bar, so other overlays (the Fujimod build footer) keep clear of it. */
void FM_ImageSize_drawPixelFooter(unsigned int selection, unsigned int frame_text, unsigned int frames_text)
{
    struct picture_size picture;

    x70_menu_footer_cover(0, 720);
    overlay_fill_grid_cell_box(1, FOOTER_ROW, 32, 20, 17, 7, 0xcc);
    overlay_set_palette_components(overlay_lookup_width(3), 255, 0, 0);
    if (read_picture_size(&picture, highlighted_size(selection))) {
        char width[16] = {0}, height[32] = {0};
        const int columns = (int)(put_number(width, picture.width, 4, "x") - width);
        overlay_set_grid_text(SIZE_COLUMN, FOOTER_ROW, width);
        put_height(height, &picture, "M)");
        overlay_set_grid_text((signed char)(SIZE_COLUMN + columns + 1), FOOTER_ROW, height);
    }
    if (output_state.value->mode != 3) draw_frames_left(selection, frame_text, frames_text);
}
