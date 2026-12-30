/* lib/xpp-icons canvas: the X70 overlay canvas packet on the X-T20 2.11 (README.md).
 *
 * X70 drawing code queues a 92-byte packet with overlay_draw_canvas_packet: a
 * resource ID stretched to (x, y, width, height). The X-T20 draws the same
 * thing as a type-7 OSD object (osd_line_object_draw 0x23b6fec): an art ID
 * stretched to the object's +0x10..+0x1a box. The packet becomes one object
 * copied from the stock custom-frame line object (osd_rectangle_template,
 * type 7). A stock icon ID (0xff000000 | n) passes as it is; X70_STOCK_BITMAP(0)
 * is the X-T20's 20x24 stamp too, which the stock guides stretch into lines.
 * A mod bitmap declaration (its ID is its address, X70 lib/resources) is bound
 * to an xpp-icons slot and submitted under that slot's stock icon ID.
 *
 * ov48b_palette is this library's own variable on this body: the X70 layout
 * (reuse_disabled at +0x44) is longer than the X-T20 palette at 0x216b5a8
 * (0x44 bytes), so a shared source must never reach the stock one through
 * the X70 header. reuse_disabled set during a submit binds the declaration to
 * a different slot, so an object stock may still hold under the old ID keeps
 * its old data and the new geometry gets a new ID.
 */
#include "x70mod.h"
#include "x70_bitmaps.h"
#include "xpp_icons.h"
#include "ui/render/ov48b_state.h"

enum { OBJECT_SIZE = 0x54, OBJECTS = 16, SLOTS = 8 };

struct canvas_packet {
    unsigned int type, id, value, style;
    short x, y;
    unsigned short first, second, width, height;
    unsigned int reserved[8], attribute, color, tail[6];
};
_Static_assert(sizeof(struct canvas_packet) == 92, "X70 canvas packet");

extern char osd_rectangle_template[];   /* osd_custom_frame_line_objs[0], type 7 */
extern void osd_line_object_draw(void *object);
extern const unsigned char __x70mod_region_start[], __x70mod_region_end[];
/* The target's data region (equal and 0 without one): const declarations link there. */
extern const unsigned char __x70mod_data_region_start[], __x70mod_data_region_end[];
/* Writable data of an image that reserves an extension band (decomp/tools/mod_sd_card_a7.py):
 * below the band, outside both regions. */
extern const unsigned char __xpp_extension_storage_start[] __attribute__((weak));
extern const unsigned char __xpp_extension_storage_size[] __attribute__((weak));

struct ov48b_palette_config ov48b_palette;

#define SLOT(n) XPP_ICON_SLOT(xpp_canvas_slot_##n)
SLOT(0); SLOT(1); SLOT(2); SLOT(3); SLOT(4); SLOT(5); SLOT(6); SLOT(7);
#undef SLOT
static struct xpp_icon_record *const slots[SLOTS] = {
    &xpp_canvas_slot_0, &xpp_canvas_slot_1, &xpp_canvas_slot_2, &xpp_canvas_slot_3,
    &xpp_canvas_slot_4, &xpp_canvas_slot_5, &xpp_canvas_slot_6, &xpp_canvas_slot_7,
};
static const unsigned int slot_ids[SLOTS] = {
    XPP_ICON_WORD(xpp_canvas_slot_0), XPP_ICON_WORD(xpp_canvas_slot_1),
    XPP_ICON_WORD(xpp_canvas_slot_2), XPP_ICON_WORD(xpp_canvas_slot_3),
    XPP_ICON_WORD(xpp_canvas_slot_4), XPP_ICON_WORD(xpp_canvas_slot_5),
    XPP_ICON_WORD(xpp_canvas_slot_6), XPP_ICON_WORD(xpp_canvas_slot_7),
};
static const struct x70_bitmap_resource *bound[SLOTS];
static unsigned int next_slot;
static unsigned char objects[OBJECTS][OBJECT_SIZE] __attribute__((aligned(4)));
static unsigned int next_object;

/* Test aid: packets drawn, packets refused, slot binds. */
volatile unsigned int xpp_canvas_drawn, xpp_canvas_refused, xpp_canvas_binds;

static int in_range(unsigned int address, unsigned int size, unsigned int start, unsigned int end)
{
    return address >= start && address <= end && size <= end - address;
}

/* Whether size bytes at address lie in the mod region, its data region or the extension
 * storage: a bitmap declaration made const (the golden spirals) links into the data
 * region on a target that has one, and a writable one (framing-guideline's DYNAMIC
 * SYMMETRY) into the extension storage of an image that has it. */
static int in_region(unsigned int address, unsigned int size)
{
    const unsigned int storage = (unsigned int)__xpp_extension_storage_start;
    return in_range(address, size, (unsigned int)__x70mod_region_start, (unsigned int)__x70mod_region_end) ||
           in_range(address, size, (unsigned int)__x70mod_data_region_start,
                    (unsigned int)__x70mod_data_region_end) ||
           in_range(address, size, storage, storage + (unsigned int)__xpp_extension_storage_size);
}

/* The checks of X70 lib/resources x70_bitmap_resource(): an aligned
 * declaration in the mod region with the magic, a size and a GVFF version
 * 2/1 header of 56 bytes, its data in the region. */
static const struct x70_bitmap_resource *declaration(unsigned int id)
{
    const struct x70_bitmap_resource *resource;
    const unsigned char *data;
    if ((id & 3) || !in_region(id, sizeof *resource)) return 0;
    resource = (const struct x70_bitmap_resource *)id;
    if (resource->magic != X70_BITMAP_RESOURCE_MAGIC || !resource->width || !resource->height) return 0;
    data = resource->data;
    if (((unsigned int)data & 3) || resource->size < 56 || !in_region((unsigned int)data, resource->size))
        return 0;
    if (data[0] != 'G' || data[1] != 'V' || data[2] != 'F' || data[3] != 'F' ||
        data[8] != 2 || data[9] || data[10] != 1 || data[11] ||
        data[16] != 56 || data[17] || data[18] || data[19]) return 0;
    return resource;
}

/* The stock icon ID that draws `resource`: its slot, or the next slot. */
static unsigned int bind(const struct x70_bitmap_resource *resource)
{
    unsigned int i, previous = SLOTS;
    for (i = 0; i < SLOTS; ++i)
        if (bound[i] == resource) {
            if (!ov48b_palette.reuse_disabled) return slot_ids[i];
            previous = i;
        }
    i = next_slot++ % SLOTS;
    if (i == previous) i = next_slot++ % SLOTS;
    if (previous < SLOTS) bound[previous] = 0;
    slots[i]->width = resource->width;
    slots[i]->height = resource->height;
    slots[i]->kind = 1;
    slots[i]->data = resource->data;
    bound[i] = resource;
    ++xpp_canvas_binds;
    return slot_ids[i];
}

static void put16(unsigned char *object, unsigned int offset, int value)
{
    object[offset] = (unsigned char)value;
    object[offset + 1] = (unsigned char)(value >> 8);
}

void overlay_draw_canvas_packet(void *packet)
{
    const struct canvas_packet *p = packet;
    const struct x70_bitmap_resource *resource;
    unsigned char *object;
    unsigned int art = p->id, i;
    if (art < 0xff000000u) {
        resource = declaration(art);
        if (!resource) { ++xpp_canvas_refused; return; }
        art = bind(resource);
    }
    if (!p->width || !p->height) { ++xpp_canvas_refused; return; }
    object = objects[next_object++ % OBJECTS];
    for (i = 0; i < OBJECT_SIZE; ++i) object[i] = (unsigned char)osd_rectangle_template[i];
    object[0x0c] = 7;                   /* type 7: the art stretched to the box */
    object[0x0d] = object[0x0e] = object[0x0f] = 0;
    object[4] = (unsigned char)art;
    object[5] = (unsigned char)(art >> 8);
    object[6] = (unsigned char)(art >> 16);
    object[7] = (unsigned char)(art >> 24);
    put16(object, 0x10, p->x);
    put16(object, 0x12, p->y);
    put16(object, 0x14, p->first);   /* the drawer's screen offset (lib/stock-display/xpp/framing) */
    put16(object, 0x16, p->second);
    put16(object, 0x18, p->width);
    put16(object, 0x1a, p->height);
    /* The X70 guide packets give an opacity in `color` over primary-palette
     * black; the stock guide objects are black at an alpha percentage. */
    object[0x3c] = (unsigned char)(p->color <= 100 ? p->color : 100);
    object[0x3d] = object[0x3e] = object[0x3f] = 0;
    osd_line_object_draw(object);
    ++xpp_canvas_drawn;
}
