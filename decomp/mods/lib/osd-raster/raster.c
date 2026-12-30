/* The stock text upload is synchronous: ov48b_create_object_handle +0x98
 * calls ov48b_render_object_text before vglib_allocate_image_object copies
 * its pixels. The stock raster request supplies 0x4b000 bytes at the named
 * firmware symbol; see resource_text.c and resource_text_layout.c. */
#include "api.h"
#include "x70mod.h"
#include "x70_osd_raster.h"
#include "ui/render/ov48b_state.h"
#define OSD_RASTER_BYTES 0x4b000u
extern unsigned int ov48b_text_raster_buffer[];
static const unsigned char raster_identity=0;
int x70_osd_rasterize(struct ov48b_resource_object *object)
{
    const struct x70_osd_raster *raster;
    if (!object || object->kind!=1 || object->identifier!=(unsigned int)&raster_identity)
        return ov48b_render_object_text(object);
    raster=(const struct x70_osd_raster *)object->text;
    if (!raster || !raster->draw || !object->source_offset_x || !object->source_offset_y ||
        object->source_offset_x>OSD_RASTER_BYTES/4/object->source_offset_y ||
        object->pitch!=object->source_offset_x)
        return 0;
    raster->draw(ov48b_text_raster_buffer,object->source_offset_x,object->source_offset_y,raster->data);
    return 1;
}
FM_HOOK_CALL(ov48b_create_object_handle,ov48b_render_object_text,1,x70_osd_rasterize);
int x70_osd_raster_in_group(unsigned int group,int x,int y,const struct x70_osd_raster *raster,
                          unsigned int width,unsigned int height,unsigned int drawn_width,unsigned int drawn_height)
{
    struct ov48b_resource_object *object;
    if (!raster || !raster->draw || !width || !height || width>65535 || height>65535 ||
        width>OSD_RASTER_BYTES/4/height || !drawn_width || !drawn_height ||
        drawn_width>65535 || drawn_height>65535 || group>19)
        return -1;
    object=x70_osd_image_in_group(group,x,y,raster,width,height,width,drawn_width,drawn_height);
    if (!object) return 0;
    object->kind=1;
    object->identifier=(unsigned int)&raster_identity;
    return 1;
}
