/* CUSTOM WIDTH and CUSTOM HEIGHT, where the preset table holds the selection. Each side is a nonzero
 * number of hundredths. The middle row is the current value; the others are the numbers each
 * decimal step gives. */
#include "fm_aspect_choice.h"

#if FM_STOCK_ASPECT_LISTED
#include "fm_action_declare.h"
#include "fm_capture_formats.h"
#include "fm_menu_declare.h"

static const int steps[] = {-1000, -100, -10, -1, 0, 1, 10, 100, 1000};

static int step_count(uint32_t item)
{
    (void)item;
    return sizeof steps / sizeof steps[0];
}

static int read_side(unsigned int side)
{
    unsigned short pair[2];
    FM_CaptureFormats_aspect(FM_CAPTURE_CUSTOM, pair);
    return pair[side];
}

static void side_option(unsigned int side, int index, struct FM_ActionOption *out)
{
    unsigned short pair[2];
    FM_CaptureFormats_aspect(FM_CAPTURE_CUSTOM, pair);
    int value = (pair[side] - 1 + steps[index] + 9999) % 9999 + 1;
    pair[side] = value;
    out->allowed = FM_AspectChoice_canEditCustom(pair);
    out->key = value;
    char *p = out->caption.utf8;
    if (value >= 1000)
        *p++ = '0' + value / 1000;
    *p++ = '0' + value / 100 % 10;
    *p++ = '.';
    *p++ = '0' + value / 10 % 10;
    *p++ = '0' + value % 10;
    *p = 0;
}

static enum FM_Result write_side(unsigned int side, int value)
{
    if (value < 1 || value > 9999)
        return FM_Result_REJECTED;
    unsigned short pair[2];
    FM_CaptureFormats_aspect(FM_CAPTURE_CUSTOM, pair);
    pair[side] = value;
    if (!FM_AspectChoice_editCustom(pair))
        return FM_Result_REJECTED;
    return FM_Result_DONE;
}

static int width_read(uint32_t item) { (void)item; return read_side(0); }
static int height_read(uint32_t item) { (void)item; return read_side(1); }

static void width_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    (void)item;
    side_option(0, index, out);
}

static void height_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    (void)item;
    side_option(1, index, out);
}

static enum FM_Result width_write(uint32_t item, int value)
{
    (void)item;
    return write_side(0, value);
}

static enum FM_Result height_write(uint32_t item, int value)
{
    (void)item;
    return write_side(1, value);
}

FM_ACTION(custom_width, .label = "CUSTOM WIDTH", .kind = FM_ActionKind_RANGE,
          .read = width_read, .write = width_write, .count = step_count,
          .option = width_option, .option_limit = 9, .settings = &shape_settings);
FM_MENU(custom_width, VALUE(custom_width));
FM_MENU_ATTACH(custom_width, OPTIONAL(IN(shape)), ORDER(6));

FM_ACTION(custom_height, .label = "CUSTOM HEIGHT", .kind = FM_ActionKind_RANGE,
          .read = height_read, .write = height_write, .count = step_count,
          .option = height_option, .option_limit = 9, .settings = &shape_settings);
FM_MENU(custom_height, VALUE(custom_height));
FM_MENU_ATTACH(custom_height, OPTIONAL(IN(shape)), ORDER(7));
#endif
