/* Stock GVFF getter dispatch and admission, including film-sims coexistence.
 * The hook table and instruction evidence are in bitmaps.md. No drawing. */
#include "api.h"
#include "x70mod.h"
#include "x70_bitmaps.h"
#include "bitmap_admission_target.h"
#include "bitmap_variant_target.h"
#include "x70_resource_spill.h"
extern const unsigned char __x70mod_region_start[], __x70mod_region_end[];
/* Heap-backed bitmap declarations are admitted only when their exact id and
 * data pointer are registered by the owning alias provider. */
extern const unsigned short *x70_bitmap_data_alias(unsigned int id) __attribute__((weak));
static struct x70_bitmap_text_icon *text_icons;

/* `size` bytes at `address` lie in the mod's region or a spill range, where
 * rectangle declarations keep their GVFF storage. */
static int mod_memory(unsigned int address, unsigned int size)
{
    unsigned int lo = (unsigned int)__x70mod_region_start;
    unsigned int hi = (unsigned int)__x70mod_region_end;
    return (address >= lo && address <= hi && size <= hi - address) ||
        x70_resource_spilled(address, size);
}

const struct x70_bitmap_text_icon *x70_bitmap_text_icon(unsigned int text_id)
{
    const struct x70_bitmap_text_icon *binding;
    for (binding = text_icons; binding; binding = binding->next)
        if (binding->text_id == text_id) return binding;
    return 0;
}

int x70_bitmap_text_icon_register(struct x70_bitmap_text_icon *binding)
{
    const struct x70_bitmap_text_icon *previous;
    if (!binding || !x70_text_id(binding->text_id) ||
        (!x70_bitmap_resource(binding->bitmap_id) && ov48b_bitmap_kind(binding->bitmap_id) != 1)) return -1;
    previous = x70_bitmap_text_icon(binding->text_id);
    if (previous) return previous == binding ? 0 : -1;
    binding->next = text_icons;
    text_icons = binding;
    return 0;
}

const struct x70_bitmap_resource *x70_bitmap_resource(unsigned int id)
{
    const struct x70_bitmap_resource *resource;
    const unsigned char *data;
    unsigned int address;
    if ((id & 3) || !mod_memory(id, sizeof *resource)) return 0;
    resource = (const struct x70_bitmap_resource *)id;
    if (resource->magic != X70_BITMAP_RESOURCE_MAGIC || !resource->width || !resource->height) return 0;
    data = resource->data;
    address = (unsigned int)resource->data;
    if ((address & 3) || resource->size < 56) return 0;
    if (!mod_memory(address, resource->size)) {
        const unsigned short *alias = x70_bitmap_data_alias ? x70_bitmap_data_alias(id) : 0;
        if (!alias || (const unsigned char *)alias != data) return 0;
    }
    if (data[0] != 'G' || data[1] != 'V' || data[2] != 'F' || data[3] != 'F' ||
        data[8] != 2 || data[9] || data[10] != 1 || data[11] ||
        data[16] != 56 || data[17] || data[18] || data[19]) return 0;
    return resource;
}

/* Stock answers for ids that are not declarations; data may be aliased. */
#define BITMAP_FALLBACK_x70_bitmap_width x70_bitmap_width_stock
#define BITMAP_FALLBACK_x70_bitmap_height x70_bitmap_height_stock
#define BITMAP_FALLBACK_x70_bitmap_kind x70_bitmap_kind_stock
#define BITMAP_FALLBACK_x70_bitmap_data x70_bitmap_data_alias_or_stock

/* Replay only the verified displaced prologue, then execute the original
 * getter body. Its stock/shared-catalog range and table pointers remain intact. */
#define BITMAP_GETTER(name, stock, type, expression) \
    extern type name##_stock(unsigned int id); \
    type name(unsigned int id) { \
        const struct x70_bitmap_resource *resource = x70_bitmap_resource(id); \
        return resource ? (expression) : BITMAP_FALLBACK_##name(id); \
    } \
    __asm__(".pushsection .text." #name "_stock,\"ax\"\n" \
        ".arm\n.balign 4\n.global " #name "_stock\n" \
        ".type " #name "_stock,%function\n" #name "_stock:\n" \
        "str fp,[sp,#-4]!\nb " #stock "+4\n" \
        ".size " #name "_stock,.-" #name "_stock\n.popsection\n"); \
    FM_HOOK_INSN((unsigned int)&stock, name, 0xe52db004)

BITMAP_GETTER(x70_bitmap_width, ov48b_bitmap_width, unsigned short, resource->width);
BITMAP_GETTER(x70_bitmap_height, ov48b_bitmap_height, unsigned short, resource->height);
BITMAP_GETTER(x70_bitmap_kind, ov48b_bitmap_kind, int, 1);
/* Data for stock and catalog ids may come from an alias provider: the FILM
 * ICONS packs (lib/films/icon-packs) answer the film icon ids with the
 * selected pack's blobs. Ids, sizes and kinds stay stock; stock's drawn
 * objects key on the data pointer, so the next draw uses the new artwork. */
static unsigned short *x70_bitmap_data_alias_or_stock(unsigned int id)
{
    extern unsigned short *x70_bitmap_data_stock(unsigned int id);
    const unsigned short *alias = x70_bitmap_data_alias ? x70_bitmap_data_alias(id) : 0;
    return alias ? (unsigned short *)alias : x70_bitmap_data_stock(id);
}
BITMAP_GETTER(x70_bitmap_data, ov48b_bitmap_data, unsigned short *, (unsigned short *)resource->data);

/* Each inline bitmap admission compares (id + 0x1000000) in r2 with the
 * stock bound in r3. Admit a checked declaration too; otherwise replay that
 * exact CMP, including all flags. Preserve r0-r3, ip, lr, SP and callee-saved
 * registers; stack arguments remain where the stock caller put them.
 * resources/catalog owns the preceding MOVW limit word, never this CMP. */
#define BITMAP_ADMISSION(name, stock, offset) \
    extern void name(void); \
    __asm__(".pushsection .text." #name ",\"ax\"\n.arm\n.balign 4\n" \
        ".global " #name "\n.type " #name ",%function\n" #name ":\n" \
        "push {r0-r3,ip,lr}\nsub r0,r2,#(1<<24)\n" \
        "bl x70_bitmap_resource\ncmp r0,#0\npop {r0-r3,ip,lr}\n" \
        "bne 1f\ncmp r2,r3\nb " #stock "+" #offset "+4\n" \
        "1: cmp r0,r0\nb " #stock "+" #offset "+4\n" \
        ".size " #name ",.-" #name "\n.popsection\n"); \
    FM_HOOK_INSN((unsigned int)&stock + offset, name, 0xe1520003)

#if !X70_BITMAP_ADMISSION_TARGET_HOOKS
BITMAP_ADMISSION(x70_bitmap_classify_admit, ov48b_classify_resource, 0x34);
BITMAP_ADMISSION(x70_bitmap_text_admit, ov48b_resource_text, 0x48);
#endif
#if !X70_BITMAP_VARIANT_TARGET_HOOKS
BITMAP_ADMISSION(x70_bitmap_variants_admit, ov48b_any_resource_variants, 0x38);
#endif
#if !X70_BITMAP_ADMISSION_TARGET_HOOKS
BITMAP_ADMISSION(x70_bitmap_extents_admit, ov48b_resource_extents, 0x104);
BITMAP_ADMISSION(x70_bitmap_widths_admit, ov48b_resource_variant_widths, 0xd0);
BITMAP_ADMISSION(x70_bitmap_grid_admit, overlay_draw_grid_resource_with_mode, 0x84);
BITMAP_ADMISSION(x70_bitmap_pixel_admit, overlay_draw_pixel_resource, 0x110);
BITMAP_ADMISSION(x70_bitmap_scaled_admit, overlay_draw_scaled_resource, 0x118);
BITMAP_ADMISSION(x70_bitmap_fitted_admit, overlay_draw_resource_fitted_to_grid, 0x94);
BITMAP_ADMISSION(x70_bitmap_pixels_admit, overlay_draw_resource_pixels, 0x128);
#endif
