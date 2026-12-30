/* lib/resources X70-family overlay renderer: mod text resources drawn by the
 * ov48b resource renderer and the menu overlay (README.md). Resource ids and
 * pools are the portable core in resources.c. */
#include "api.h"
#include "x70mod.h"
#include "x70_resources.h"
#include "x70_resource_pool.h"
#include "x70_bitmaps.h"
#include "x70_text.h"
#include "x70_resource_spill.h"
#include "ui/render/ov48b_state.h"
#include "ui/menus/ui_drawing.h"
#include "ui/menus/selection_renderer_views.h"

/* One native catalogue offer shared by the optional Fn/picker adapters.
 * Each receiver returns NULL outside its own synchronous drawing scope. */
unsigned short *(*x70_resources_catalog_offer)(unsigned int, int);
static unsigned short *catalog_text(unsigned int resource, int variant)
{
    extern unsigned short *x70_qfn_fn_catalog(unsigned int, int) __attribute__((weak));
    extern unsigned short *x70_picker_catalog(unsigned int, int) __attribute__((weak));
    unsigned short *text = x70_resources_catalog_offer ? x70_resources_catalog_offer(resource, variant) : 0;
    if (!text && x70_qfn_fn_catalog) text = x70_qfn_fn_catalog(resource, variant);
    if (!text && x70_picker_catalog) text = x70_picker_catalog(resource, variant);
    return text ? text : (unsigned short *)ov48b_catalog_text(resource, variant);
}
FM_HOOK_CALL(ov48b_resource_text, ov48b_catalog_text, 1, catalog_text);

static unsigned int utf8_leading_icon(const char *text)
{
    const unsigned char *bytes=(const unsigned char *)text;
    unsigned int code;
    if (!bytes || !bytes[0]) return 0;
    if (bytes[0]<0x80) code=bytes[0];
    else if ((bytes[0]&0xe0)==0xc0 && bytes[1] && (bytes[1]&0xc0)==0x80)
        code=((bytes[0]&0x1f)<<6)|(bytes[1]&0x3f);
    else if ((bytes[0]&0xf0)==0xe0 && bytes[1] && (bytes[1]&0xc0)==0x80 &&
             bytes[2] && (bytes[2]&0xc0)==0x80)
        code=((bytes[0]&0x0f)<<12)|((bytes[1]&0x3f)<<6)|(bytes[2]&0x3f);
    else if ((bytes[0]&0xf8)==0xf0 && bytes[1] && (bytes[1]&0xc0)==0x80 &&
             bytes[2] && (bytes[2]&0xc0)==0x80 && bytes[3] &&
             (bytes[3]&0xc0)==0x80)
        code=((bytes[0]&7)<<18)|((bytes[1]&0x3f)<<12)|
             ((bytes[2]&0x3f)<<6)|(bytes[3]&0x3f);
    else return 0;
    return code>=0xe000 && code<=0xf8ff ? code : 0;
}

/* Stock text encodes ASCII as private glyphs 0xe100 + byte
 * (ov48b_encode_byte_text); those are characters, not icons. */
static int text_icon_code(unsigned int code)
{
    return code>=0xe000 && code<=0xf8ff && !(code>=0xe100 && code<=0xe1ff);
}

static unsigned int valid_resource_artwork(unsigned int resource)
{
    /* Mod bitmaps use validated declaration addresses instead of stock IDs. */
    return (resource>=0xe000 && resource<=0xf8ff) ||
           (resource&0xffff0000u)==0xff000000u ||
           x70_bitmap_resource(resource) ? resource : 0;
}

const char *x70_resource_caption(unsigned int resource, int omit_icon)
{
    static char caption[385];
    struct x70_text_view view;
    const struct x70_text_resource *custom=x70_text_view(resource, &view);
    const unsigned short *text;
    if (custom) {
        const char *value=custom->text ? custom->text :
            custom->text_fn ? custom->text_fn(custom) : "";
        unsigned int icon;
        if (!value) value="";
        if (omit_icon && (icon=utf8_leading_icon(value)))
            value+=icon<=0xffff ? 3 : 4;
        return value;
    }
    text=ov48b_resource_text(resource,0);
    if (!text) return "";
    if (omit_icon && text_icon_code(text[0])) ++text;
    {
        unsigned int index, used=0;
        for (index=0; text[index] && index<128; ++index) {
            unsigned int code=text[index];
            if (code>=0xe100 && code<=0xe1ff) code-=0xe100;
            if (code<0x80) caption[used++]=(char)code;
            else {
                if (code>=0x800) caption[used++]=(char)(0xe0|code>>12);
                caption[used++]=(char)((code>=0x800 ? 0x80 : 0xc0)|((code>>6)&63));
                caption[used++]=(char)(0x80|(code&63));
            }
        }
        caption[used]=0;
    }
    return caption;
}

unsigned int x70_resource_artwork(unsigned int resource)
{
    struct x70_text_view view;
    const struct x70_text_resource *custom=x70_text_view(resource, &view);
    const unsigned short *text;
    unsigned int artwork;
    if (valid_resource_artwork(resource)) return resource;
    if (custom) {
        artwork=valid_resource_artwork(custom->icon);
        if (artwork) return artwork;
        artwork=utf8_leading_icon(custom->text ? custom->text :
            custom->text_fn ? custom->text_fn(custom) : "");
        return valid_resource_artwork(artwork);
    }
    text=ov48b_resource_text(resource,0);
    if (!text) return 0;
    return text_icon_code(text[0]) ? text[0] : 0;
}

/* Stock row labels are one string, an icon glyph then the name; the name
 * starts 48 overlay pixels after the icon's x (DATE/TIME: icon at LCD 118,
 * name at LCD 167). */
#include "menu_text_target.h"
#define STOCK_ROW_FONT MENU_TEXT_STOCK_MENU_FONT
#define STOCK_LIST_FONT MENU_TEXT_STOCK_LIST_FONT
#define NATIVE_ICON_FIRST 0xf000u
#define NATIVE_ICON_LAST 0xfaffu

/* A stock text icon contributes its native catalog glyph to the same run.
 * Bitmap icons retain their getter/draw path; their slot is measured from
 * the same stock native icon metrics, before fitting the remaining label. */
static unsigned short row_icon_glyph(unsigned int icon)
{
    const unsigned short *text;
    if (icon>=NATIVE_ICON_FIRST && icon<=NATIVE_ICON_LAST) return icon;
    if (!icon || icon>0xde6 || ov48b_classify_resource(icon)!=1) return 0;
    text=ov48b_resource_text(icon,0);
    return text && text[0]>=NATIVE_ICON_FIRST && text[0]<=NATIVE_ICON_LAST ? text[0] : 0;
}
/* A stock prefix is a font glyph, so it shares native alignment and scale
 * with its suffix in every menu/Q presentation. Never retain a language-table
 * pointer: the catalogue may change while the resource remains registered. */
const char *x70_text_stock_prefix(const struct x70_text_resource *resource)
{
    const struct x70_stock_prefix_resource *prefixed = (const void *)resource;
    unsigned short glyph = row_icon_glyph(prefixed->source);
    unsigned int used = 0;
    const char *suffix = prefixed->suffix;
    char *buffer = prefixed->buffer;
    if (!glyph || !suffix || !buffer || prefixed->capacity < 4) return 0;
    buffer[used++] = (char)(0xe0 | glyph >> 12);
    buffer[used++] = (char)(0x80 | ((glyph >> 6) & 63));
    buffer[used++] = (char)(0x80 | (glyph & 63));
    while (*suffix) {
        if (used + 1 >= prefixed->capacity) return 0;
        buffer[used++] = *suffix++;
    }
    buffer[used] = 0;
    return buffer;
}

static int row_text(int x,int y,const char *text,int indent,unsigned short glyph,const struct x70_text_resource *resource)
{
    int row_class=resource->row_label,advance=0,available=ov48b_resource_advance(resource->fit_label ? resource->fit_label :
        row_class==X70_TEXT_ROW_CARD || row_class==X70_TEXT_ROW_CARD_PLAIN ? STOCK_ROW_FONT : STOCK_LIST_FONT);
    if (!text || !*text) return 0;
    if (!glyph && row_class!=X70_TEXT_ROW_PLAIN && row_class!=X70_TEXT_ROW_CARD_PLAIN) {
        advance=x70_text_native_icon_advance();
        if (advance<0) return advance;
    }
    available-=advance+indent;
    if (available<=0) return -2;
    return x70_text_native_row(x+advance+indent,y,text,glyph,available);
}

#include "x70_item_record.h"

/* Stock item records use the selected target's layout (x70_item_record.h).
 * Included after the caption pool above so that X70 objects keep its
 * static-local name and section order. */
#define draw_item(item) overlay_draw_resource_item((const struct item_019c *)(item))

/* Row vectors use the checked bitmap frame, independent of font advance.
 * An explicit frame compensates a stock sprite's transparent padding.
 * Without one, a mod bitmap keeps its declared size centered in the 48x48
 * frame: a 40x30 setting icon lands at the stock badge (inset 4, 9; LCD
 * 44x30 ink) instead of stretching to the whole row. Caption prefixes
 * retain their untouched stock font cell. */
volatile unsigned int x70_resources_row_icon_depth;
static void row_icon(const struct x70_item_record *item,unsigned int icon,unsigned short glyph,                     const struct x70_bitmap_row_frame *frame)
{
    struct state_019c saved;
    struct x70_item_record image;
    struct x70_bitmap_row_frame native;
    const struct x70_bitmap_resource *bitmap;
    if (!icon) return;
    bitmap=frame ? 0 : x70_bitmap_resource(icon);
    if (bitmap && bitmap->width<=X70MOD_MENU_CALLBACK_ICONS_ROW_WIDTH &&
        bitmap->height<=X70MOD_MENU_CALLBACK_ICONS_ROW_HEIGHT) {
        native.x=(short)((X70MOD_MENU_CALLBACK_ICONS_ROW_WIDTH-bitmap->width)/2);
        native.y=(short)((X70MOD_MENU_CALLBACK_ICONS_ROW_HEIGHT-bitmap->height)/2);
        native.width=bitmap->width;native.height=bitmap->height;
        frame=&native;
    }
    if (glyph) {
        x70_text_native_row(item->x,item->y,"",glyph,0);
        return;
    }
    app_copy_bytes(&saved,&ov48b_palette,sizeof saved);
    app_copy_bytes(&image,item,sizeof image);
    image.id=icon;
    image.x+=frame ? frame->x : 0;
    image.y+=frame ? frame->y : 0;
    image.width=frame ? frame->width : X70MOD_MENU_CALLBACK_ICONS_ROW_WIDTH;
    image.height=frame ? frame->height : X70MOD_MENU_CALLBACK_ICONS_ROW_HEIGHT;
    image.halign=0;image.scale_x=image.scale_y=100;
    image.fg=image.bg=X70_ITEM_RECORD_NO_COLOR;
    x70_bitmap_prepare(icon);

    ++x70_resources_row_icon_depth;
    overlay_draw_resource_item(&image);
    --x70_resources_row_icon_depth;
    app_copy_bytes(&ov48b_palette,&saved,sizeof saved);
}

static void resource_row_icon(unsigned int icon,int x,int y,const struct x70_bitmap_row_frame *frame)
{
    struct x70_item_record image={0};
    image.x=x;image.y=y;
    image.clip_x=ov48b_palette.bounds[0];image.clip_y=ov48b_palette.bounds[1];
    image.clip_w=ov48b_palette.bounds[2];image.clip_h=ov48b_palette.bounds[3];
    row_icon(&image,icon,row_icon_glyph(icon),frame);
}
void x70_resource_row_icon(unsigned int icon,int x,int y) { resource_row_icon(icon,x,y,0); }

/* The menu tree's row labels: overlay_draw_selection_tree draws each row's
 * record resource with its only direct call to
 * overlay_draw_grid_resource_with_mode (0x19fd4d0; SETUP rows at column 6,
 * rows 4, 6, 8 ...), after setting the row's palette, font and pane origin.
 * A mod text resource is queued there as native glyphs, so it takes stock's draw
 * order, pane animation and menu-theme's scope; stock ids pass through. */
void (*x70_resources_tree_resource_observer)(int column, int row, unsigned int resource, int aligned);

/* The right edge of the last row label drawn, stock or mod, so that row's
 * value can keep clear of it (aligned_text below). */
static int label_row = -1, label_right = -1;
static void draw_row_label(int col, int row, unsigned int id, int mode);

void x70_resources_tree_row_resource(int col, int row, unsigned int id, int mode)
{
    struct x70_text_mark mark;
    x70_text_objects_mark(&mark);
    draw_row_label(col, row, id, mode);
    label_row = row;
    label_right = x70_text_objects_right(&mark);
}
FM_HOOK_CALL(overlay_draw_selection_tree, overlay_draw_grid_resource_with_mode, 1, x70_resources_tree_row_resource);

static void draw_row_label(int col, int row, unsigned int id, int mode)
{
    struct x70_text_view view;
    const struct x70_text_resource *resource = x70_text_view(id, &view);
    const struct x70_bitmap_text_icon *binding;
    const char *text;
    unsigned int icon;
    int indent;
    int x = (col - 1) * 20;
    if (x70_resources_tree_resource_observer)
        x70_resources_tree_resource_observer(col, row, id, 0);
    if (!resource) {
        overlay_draw_grid_resource_with_mode(col, row, id, mode);
        return;
    }
    binding=x70_bitmap_text_icon(id);
    icon=binding?binding->bitmap_id:resource->icon;
    indent=binding?binding->indent:resource->indent;
    text=resource->text ? resource->text : resource->text_fn ? resource->text_fn(resource) : 0;
    if (resource->row_label) {
        unsigned short glyph=row_icon_glyph(icon);
        if (icon && !glyph) {
            resource_row_icon(icon,x,(row-1)*24,binding ? binding->row_frame : 0);
        }
        row_text(x,(row-1)*24,text,indent,glyph,resource);
    } else {
        if (text && *text) x70_text_native_current(x+resource->indent,(row-1)*24,text,X70_TEXT_LEFT);
    }
}

/* Values: the menu tree draws a row's value with its second direct call to
 * overlay_draw_aligned_grid_resource (0x19fd754; x = -20, stock's right
 * alignment, or column 9 left-aligned beside a popup); the first (0x19fd4b8)
 * draws the collapsed column's row icons (tree_collapsed_resource). Mod text is right-aligned to end where stock values end (LCD 694,
 * overlay 617), or left-aligned at a given column, in stock's palette.
 * A right-aligned value never reaches its row's label: when it is wider
 * than the space from the label's end plus VALUE_GAP to VALUE_END, its
 * cells shrink to fit, and without any space it is not drawn. */
#define VALUE_END 617
#define VALUE_GAP 12
static void aligned_text(int col, int cols, int row, int halign, const struct x70_text_resource *resource)
{
    const char *text = resource->text ? resource->text : resource->text_fn ? resource->text_fn(resource) : 0;
    int y = (row - 1) * 24, available;
    (void)cols;
    if (!text || !*text) return;
    if (col != -20 && halign != 4) {
        x70_text_native_current((col - 1) * 20, y, text, X70_TEXT_LEFT);
        return;
    }
    if (row != label_row || label_right < 0) {
        x70_text_native_current(VALUE_END, y, text, X70_TEXT_RIGHT);
        return;
    }
    available = VALUE_END - VALUE_GAP - label_right;
    if (x70_text_native_width(text) <= available)
        x70_text_native_current(VALUE_END, y, text, X70_TEXT_RIGHT);
    else if (available > 0)
        x70_text_native_fit_right(VALUE_END, y, text, (unsigned int)available);
}
/* Grid columns from the left edge to the right edge of the value column. */
#define TREE_VALUE_END_COLUMNS 31
/* Optional: nonzero for a vector icon resource a mod draws as a row's value. */
extern int x70_resources_tree_value_icon(unsigned int id) __attribute__((weak));
void x70_resources_tree_aligned_resource(int col, int cols, int row, int rows, int halign, int valign,
                                         unsigned int id, short option, unsigned short scale_x, unsigned short scale_y)
{
    struct x70_text_view view;
    const struct x70_text_resource *resource = x70_text_view(id, &view);
    if (x70_resources_tree_resource_observer)
        x70_resources_tree_resource_observer(col, row, id, 1);
    if (!resource) {
        /* Stock's pen column (-20) is pixels for a vector icon, which would
         * draw off the left edge. The icon's owner has it flush with the
         * right edge of the value column instead (halign 2 ignores x). */
        if (col == -20 && x70_resources_tree_value_icon && x70_resources_tree_value_icon(id)) {
            overlay_draw_aligned_grid_resource(1, TREE_VALUE_END_COLUMNS, row, rows, 2, valign, id,
                                               option, scale_x, scale_y);
            return;
        }
        overlay_draw_aligned_grid_resource(col, cols, row, rows, halign, valign, id, option, scale_x, scale_y);
        return;
    }
    aligned_text(col, cols, row, halign, resource);
}

/* The first aligned call draws each unselected row of a list collapsed
 * beside an option popup (selection mode 2): the row's record word 1 at the
 * label column, then its value left-aligned at column 9. Stock word 1 is the
 * row's icon alone (0xff... caption icons), so the column shows icon and
 * value, and the selected row (word 0, the full label) icon and name. A mod
 * row's word 1 is its row label; draw just its icon there, where the list
 * draws it, as stock does. Its name would otherwise be right-aligned behind
 * the popup, leaving the row without an icon. */
static void tree_collapsed_resource(int col, int cols, int row, int rows, int halign, int valign,
                                    unsigned int id, short option, unsigned short scale_x, unsigned short scale_y)
{
    struct x70_text_view view;
    const struct x70_text_resource *resource = x70_text_view(id, &view);
    const struct x70_bitmap_text_icon *binding;
    unsigned int icon;
    unsigned short glyph;
    int x = (col - 1) * 20, y = (row - 1) * 24;
    if (!resource || !resource->row_label) {
        x70_resources_tree_aligned_resource(col, cols, row, rows, halign, valign, id, option, scale_x, scale_y);
        return;
    }
    if (x70_resources_tree_resource_observer)
        x70_resources_tree_resource_observer(col, row, id, 1);
    binding = x70_bitmap_text_icon(id);
    icon = binding ? binding->bitmap_id : resource->icon;
    if (!icon) return;
    glyph = row_icon_glyph(icon);
    if (glyph) x70_text_native_row(x, y, "", glyph, 0);
    else resource_row_icon(icon, x, y, binding ? binding->row_frame : 0);
}
FM_HOOK_CALL(overlay_draw_selection_tree, overlay_draw_aligned_grid_resource, 1, tree_collapsed_resource);
FM_HOOK_CALL(overlay_draw_selection_tree, overlay_draw_aligned_grid_resource, 2, x70_resources_tree_aligned_resource);

/* Popup rows and other menu-tree items: overlay_draw_menu_tree builds an
 * item from a row record (popup values: x = -20, the pen's column; top
 * pixel; halign 4) and draws it with overlay_draw_resource_item from three
 * sites. For a mod text resource, apply the item's brackets, font and
 * colors as the original does, queue the text, and restore the palette. */
void x70_resources_tree_item(const struct item_019c *record)
{
    const struct x70_item_record *item = (const struct x70_item_record *)record;
    x70_resource_id id = item ? item->id : 0;
    struct x70_text_view view;
    const struct x70_text_resource *resource = item ? x70_text_view(id, &view) : 0;
    const struct x70_bitmap_text_icon *binding;
    struct state_019c saved;
    const char *text;
    unsigned int icon;
    int x, indent;
    if (!resource) {
        draw_item(item);
        return;
    }
    binding = x70_bitmap_text_icon(id);
    icon = binding ? binding->bitmap_id : resource->icon;
    indent = binding ? binding->indent : resource->indent;
    text = resource->text ? resource->text : resource->text_fn ? resource->text_fn(resource) : 0;
    app_copy_bytes(&saved, &ov48b_palette, sizeof saved);
    /* Same bounds setter as the original resource-item path. */
    ov48b_set_bounds(item->clip_x, item->clip_y, item->clip_w, item->clip_h);
    if (item->bracket) overlay_begin_angle_bracket_format();
    if (item->font) overlay_select_panel_font(item->font);
    if (item->fg != X70_ITEM_RECORD_NO_COLOR) {
        overlay_select_primary_palette_color(item->fg);
        overlay_set_primary_low_component(item->fg_alpha);
    }
    if (item->bg != X70_ITEM_RECORD_NO_COLOR) {
        overlay_select_secondary_palette_color(item->bg);
        overlay_set_secondary_low_component(item->bg_alpha);
    }
    /* A row label's item starts where a stock row string's icon glyph
     * goes (a card row behind a popup): the optional icon there, the text
     * one icon advance right, as in the row-label hook. Plain text (popup
     * names) starts at x; x = -20 continues at the pen (values). */
    if (item->x == -20) x = (int)ov48b_palette.coordinate_x;
    else if (!resource->row_label) {
        if (icon) {
            struct x70_item_record icon_item;
            struct state_019c icon_palette;
            app_copy_bytes(&icon_palette, &ov48b_palette, sizeof icon_palette);
            app_copy_bytes(&icon_item, item, sizeof icon_item);
            icon_item.id = icon;
            icon_item.x += 4;
            icon_item.y += 9;
            x70_bitmap_prepare(icon);
            icon_item.fg = icon_item.bg = X70_ITEM_RECORD_NO_COLOR;
            draw_item(&icon_item);
            app_copy_bytes(&ov48b_palette, &icon_palette, sizeof icon_palette);
        }
        x = item->x;
    }
    else {
        unsigned short glyph=row_icon_glyph(icon);
        if (icon && !glyph) {
            row_icon(item,icon,glyph,binding ? binding->row_frame : 0);
            glyph=0;
        }
        row_text(item->x,item->y,text,indent,glyph,resource);
        goto row_item_done;
    }
    overlay_set_palette_x(x+indent);overlay_set_palette_y(item->y);
    if (text && *text) {
        if (resource->fit_width)
            x70_text_native_fit_current(x+indent,item->y,text,resource->fit_width);
        else x70_text_native_current(x+indent,item->y,text,X70_TEXT_LEFT);
    }
row_item_done:
    if (item->bracket) overlay_end_angle_bracket_format();
    app_copy_bytes(&ov48b_palette, &saved, sizeof saved);
}
FM_HOOK_CALL(overlay_draw_menu_tree, overlay_draw_resource_item, 1, x70_resources_tree_item);
FM_HOOK_CALL(overlay_draw_menu_tree, overlay_draw_resource_item, 2, x70_resources_tree_item);
FM_HOOK_CALL(overlay_draw_menu_tree, overlay_draw_resource_item, 3, x70_resources_tree_item);

/* The choice carousel (CONTROL RING SETTING) draws each row's word 1 in the
 * wheel, a 96-unit slot starting 17 units left of x and 48 units high, and
 * the selected row's words 3 and 2 as captions at x = y = -20, where a
 * catalog caption takes the position its catalog entry stores. Mod text in
 * the wheel is centered in the slot, condensed when it would not fit; a mod
 * caption takes the stock ISO caption's (X70_CAROUSEL_CAPTION, per target)
 * position, condensed to end by CAROUSEL_RIGHT. The pixel offsets hold on
 * every bound target: the carousel body's row geometry is checked equal to
 * X70's (tools/bringup/locators/choice_carousel.py). */
#define CAROUSEL_WHEEL_CENTER 32
#define CAROUSEL_WHEEL_WIDTH 88
#define CAROUSEL_RIGHT 628
int ov48b_resource_width(unsigned int resource);
int ov48b_resource_height(unsigned int resource);
static void carousel_item(const struct x70_item_record *item)
{
    struct x70_text_view view;
    const struct x70_text_resource *resource = item ? x70_text_view(item->id, &view) : 0;
    struct state_019c saved;
    const char *text;
    int x;
    if (!resource) {
        draw_item(item);
        return;
    }
    text = resource->text ? resource->text : resource->text_fn ? resource->text_fn(resource) : 0;
    if (!text || !*text) return;
    app_copy_bytes(&saved, &ov48b_palette, sizeof saved);
    ov48b_set_bounds(item->clip_x, item->clip_y, item->clip_w, item->clip_h);
    if (item->fg != X70_ITEM_RECORD_NO_COLOR) {
        overlay_select_primary_palette_color(item->fg);
        overlay_set_primary_low_component(item->fg_alpha);
    }
    if (item->bg != X70_ITEM_RECORD_NO_COLOR) {
        overlay_select_secondary_palette_color(item->bg);
        overlay_set_secondary_low_component(item->bg_alpha);
    }
    if (item->x == -20) {
        x = ov48b_resource_width(X70_CAROUSEL_CAPTION);
        x70_text_native_fit_current(x, ov48b_resource_height(X70_CAROUSEL_CAPTION), text, CAROUSEL_RIGHT - x);
    }
    else if (x70_text_native_width(text) <= CAROUSEL_WHEEL_WIDTH)
        x70_text_native_current(item->x + CAROUSEL_WHEEL_CENTER, item->y, text, X70_TEXT_CENTER);
    else {
        x = item->x + CAROUSEL_WHEEL_CENTER - CAROUSEL_WHEEL_WIDTH / 2;
        x70_text_native_fit_current(x, item->y, text, CAROUSEL_WHEEL_WIDTH);
    }
    app_copy_bytes(&ov48b_palette, &saved, sizeof saved);
}
FM_HOOK_CALL(overlay_draw_choice_carousel, overlay_draw_resource_item, 1, carousel_item);
FM_HOOK_CALL(overlay_draw_choice_carousel, overlay_draw_resource_item, 2, carousel_item);
FM_HOOK_CALL(overlay_draw_choice_carousel, overlay_draw_resource_item, 3, carousel_item);
FM_HOOK_CALL(overlay_draw_choice_carousel, overlay_draw_resource_item, 4, carousel_item);

/* Popup rows: overlay_draw_selection_tree reads each popup row's record
 * (ui_menu_read_child_record_word, 0x19fd8a0) and offers it to the
 * per-setting value renderer overlay_draw_selection_value from two sites
 * before any generic draw; that renderer claims rows of settings it does not
 * know. A mod text resource's text is drawn here, at the stock popup text
 * column (LCD 295: grid column x + 22 overlay pixels) plus its indent, in
 * the palette stock set for the row; the row is reported as drawn. */
#define POPUP_TEXT_INSET 22
void (*x70_resources_popup_row_observer)(const struct ov48u_selection_value_request *request);
#define POPUP_FOOTERS 4
static struct {
    unsigned int setting;
    x70_popup_footer_fn draw;
    x70_option_description_fn describe;
} popup_footers[POPUP_FOOTERS];
int x70_resources_popup_footer_add(unsigned int setting, x70_popup_footer_fn draw,
                                  x70_option_description_fn describe)
{
    unsigned int i;
    if (!setting || (!draw && !describe)) return -1;
    for (i=0;i<POPUP_FOOTERS;++i)
        if (!popup_footers[i].setting || popup_footers[i].setting==setting) {
            popup_footers[i].setting = setting;
            popup_footers[i].draw = draw;
            popup_footers[i].describe = describe;
            return 0;
        }
    return -1;
}
const char *x70_resources_option_description(unsigned int setting, unsigned int key)
{
    unsigned int i;
    for (i = 0; i < POPUP_FOOTERS; ++i)
        if (popup_footers[i].setting == setting && popup_footers[i].describe)
            return popup_footers[i].describe(key);
    return 0;
}
static void popup_footer(const struct ov48u_selection_value_request *request)
{
    unsigned int i;
    if (!request || !request->brackets) return;
    for (i=0;i<POPUP_FOOTERS;++i)
        if (popup_footers[i].draw && popup_footers[i].setting==(unsigned int)request->setting)
            popup_footers[i].draw(request);
}
int x70_resources_tree_selection_value(struct ov48u_selection_value_request *request)
{
    struct x70_text_view view;
    const struct x70_text_resource *resource = request ? x70_text_view(request->resource, &view) : 0;
    const struct x70_bitmap_text_icon *binding;
    const char *text;
    unsigned int icon;
    int indent;
    if (!resource) {
        int drawn=overlay_draw_selection_value(request);
        popup_footer(request);
        return drawn;
    }
    struct ov48b_palette_config palette=ov48b_palette;
    int dimmed=resource->dimmed && resource->dimmed(resource);
    binding = x70_bitmap_text_icon(request->resource);
    icon = binding ? binding->bitmap_id : resource->icon;
    indent = binding ? binding->indent : resource->indent;
    text = resource->text ? resource->text : resource->text_fn ? resource->text_fn(resource) : 0;
    if (text && *text) {
        /* Dimmed as stock dims a disabled row (status 2). */
        if (dimmed)
            overlay_set_selection_value_palette(0, 2, 0);
        if (resource->row_label) {
            int x=(request->column-1)*20, y=(request->row-1)*24;
            /* Native assignment lists offer complete row labels here. Their
             * icon column precedes the popup-value inset, just as in the
             * ordinary row/item paths above. */
            if (icon) x70_resource_row_icon(icon,x,y);
            row_text(x,y,text,indent,0,resource);
        } else {
            if (icon) {
                struct state_019c saved;
                app_copy_bytes(&saved, &ov48b_palette, sizeof saved);
                x70_bitmap_prepare(icon);
                overlay_draw_pixel_resource_default((request->column - 1) * 20 + POPUP_TEXT_INSET + 4,
                                                     (request->row - 1) * 24 + 9, icon);
                app_copy_bytes(&ov48b_palette, &saved, sizeof saved);
            }
            overlay_set_palette_x((request->column - 1) * 20 + POPUP_TEXT_INSET + indent);
            overlay_set_palette_y((request->row - 1) * 24);
            if (resource->fit_width)
                x70_text_native_fit_current((request->column - 1) * 20 + POPUP_TEXT_INSET + indent,
                    (request->row - 1) * 24, text, resource->fit_width);
            else
                x70_text_native_current((request->column - 1) * 20 + POPUP_TEXT_INSET + indent,
                    (request->row - 1) * 24, text, X70_TEXT_LEFT);
        }
    }
    /* A value's disabled palette must not reach the native selection fill
     * or any later row/frame drawing. Queued glyphs already own their colors. */
    if (dimmed) ov48b_palette=palette;
    /* Stock's renderer still runs for the row's own setting and its
     * per-setting art in the right column. For an unknown setting it draws
     * nothing; the mod id itself is not drawable. */
    overlay_draw_selection_value(request);
    popup_footer(request);
    return 1;
}
/* The first site draws each popup row and reports it to the observer; the
 * second redraws the cursor row (highlight formats 0xd and 7). */
static int tree_popup_row(struct ov48u_selection_value_request *request)
{
    if (x70_resources_popup_row_observer && request) x70_resources_popup_row_observer(request);
    return x70_resources_tree_selection_value(request);
}
FM_HOOK_CALL(overlay_draw_selection_tree, overlay_draw_selection_value, 1, tree_popup_row);
FM_HOOK_CALL(overlay_draw_selection_tree, overlay_draw_selection_value, 2, x70_resources_tree_selection_value);
