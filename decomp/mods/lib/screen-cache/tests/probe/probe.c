#include "x70_screen_cache.h"
#include "x70_osd_image.h"
#include "graphics/openvg/vglib/vglib_object.h"
X70_SHARED struct x70_screen_cache probe_cache={.storage=&x70_screen_cache_object_storage};
X70_SHARED unsigned int probe_paints,probe_draws,probe_visible;
static const unsigned int source[4]={(255u<<24)|255,(255u<<16)|255,(255u<<8)|255,~0u};
static void paint(void){probe_paints++;x70_osd_image(0,0,source,2,2,2);}
static void visible(struct VglibObject *object,int value){(void)object;probe_visible=value;}
static int draw(struct VglibObject *object){(void)object;probe_draws++;return 1;}
static const struct VglibObjectOps operations={.set_visible=visible,.draw=draw};
X70_SHARED struct VglibObject probe_object={.operations=&operations};
/* The harness injects this object at the stock upload boundary. */
X70_SHARED static struct VglibObject *volatile probe_harness_object=&probe_object;
__attribute__((section(".text.x70mod_runtime")))
void probe(unsigned int revision,unsigned int x,unsigned int show)
{
    (void)probe_harness_object;
    x70_screen_cache_begin();
    if(show)x70_screen_cache_present(&probe_cache,revision,x,0,2,2,paint);
    x70_screen_cache_end();
}

__attribute__((section(".text.x70mod_runtime")))
unsigned int *probe_bitmap(void){return (void *)(probe_cache.allocation[probe_cache.front]|0x40000000u);}

__attribute__((section(".text.x70mod_runtime")))
void probe_graphics(void){probe_cache.storage=&x70_screen_cache_graphics_storage;}

__attribute__((section(".text.x70mod_runtime")))
int probe_release(void){return x70_screen_cache_release(&probe_cache);}

__attribute__((section(".text.x70mod_runtime")))
void probe_shows_screen(unsigned int value){probe_cache.shows_screen=value;}
