#include "fm_event.h"
#include "x70_bitmaps.h"
extern const struct x70_bitmap_resource bitmap_fixture_icon;
extern const unsigned char bitmap_fixture_gvff[];
void bitmap_fixture_register_heap_data(unsigned int address);
void bitmap_fixture_use_unregistered_heap_data(unsigned int address);
static volatile unsigned int keep;
static void (*volatile retain_heap_register)(unsigned int) = bitmap_fixture_register_heap_data;
static void (*volatile retain_heap_reject)(unsigned int) = bitmap_fixture_use_unregistered_heap_data;
static const unsigned char *heap_gvff;
struct x70_bitmap_resource bitmap_fixture_heap_icon;
X70_TEXT_RESOURCE(bitmap_fixture_text) = { .magic=X70_TEXT_RESOURCE_MAGIC,.text="ICON" };
static struct x70_bitmap_text_icon binding = { X70_RESOURCE_ID(bitmap_fixture_text),X70_RESOURCE_ID(bitmap_fixture_icon),49,0 };
static void fixture_init(void)
{
    (void)retain_heap_register;
    (void)retain_heap_reject;
    keep=x70_bitmap_text_icon_register(&binding);
}
void bitmap_fixture_register_heap_data(unsigned int address)
{
    heap_gvff = (const unsigned char *)address;
    bitmap_fixture_heap_icon.magic = X70_BITMAP_RESOURCE_MAGIC;
    bitmap_fixture_heap_icon.width = 36;
    bitmap_fixture_heap_icon.height = 36;
    bitmap_fixture_heap_icon.data = heap_gvff;
    bitmap_fixture_heap_icon.size = bitmap_fixture_icon.size;
}
void bitmap_fixture_use_unregistered_heap_data(unsigned int address)
{ bitmap_fixture_heap_icon.data = (const unsigned char *)address; }
const unsigned short *x70_bitmap_data_alias(unsigned int id)
{
    return id == X70_RESOURCE_ID(bitmap_fixture_heap_icon) ? (const unsigned short *)heap_gvff : 0;
}
FM_ON(FM_BootSettings, fixture_init);
