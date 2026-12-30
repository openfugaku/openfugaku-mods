#include "x70mod.h"
#include "api.h"
#include <string.h>
#include "x70_screen_cache.h"
#include "fm_osd_surface.h"
#include "x70_compositor.h"
#include "fm_overlay_geometry.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "ui/render/ov48b_state.h"
#include "graphics/openvg/vglib/vglib_object.h"
#include "graphics/openvg/vglib/render_state.h"
#include "drivers/display/output_configuration_state.h"
#include "fm_display_engine.h"
#include "screen_cache_layout.generated.h"
#include "gen/screen_cache_target.generated.h"

#define CACHES 3
#define PAINTERS 2
X70_SHARED volatile unsigned int x70_screen_cache_mode = X70_SCREEN_CACHE_COPY;
static unsigned int allocate_object(unsigned int size){return (unsigned int)x70_malloc(size);}
static void release_object(unsigned int allocation){x70_free((void *)allocation);}
static unsigned int allocate_graphics(unsigned int size){return graphics_allocate_locked(size,~127u);}
const struct x70_screen_cache_storage x70_screen_cache_object_storage={allocate_object,release_object};
const struct x70_screen_cache_storage x70_screen_cache_graphics_storage={allocate_graphics,graphics_release_heap_address};
static struct x70_screen_cache *pending[CACHES], *shown[CACHES];
static unsigned int pending_count,shown_count,shown_mode;
static x70_screen_painter pending_painters[PAINTERS],shown_painters[PAINTERS];
static unsigned int pending_painter_count,shown_painter_count;
X70_SHARED unsigned int x70_screen_cache_painters_refused;   /* diagnostics */
struct publication {
    struct x70_screen_cache *cache[CACHES];
    unsigned int count,mode;
    x70_screen_painter painters[PAINTERS];
    unsigned int painter_count;
};
X70_SHARED static struct publication publications[2];
/* The display-update state and palette differ in length by body; reach their
 * fields through the checked offsets, not X70's declarations. */
#define NATIVE_FIELD(type, root, offset) (*(volatile type *)((unsigned char *)&(root) + (offset)))
X70_SHARED static volatile unsigned int publication_sequence;
static void barrier(void) { __asm__ volatile("dmb sy" ::: "memory"); }
static unsigned int *pixels(struct x70_screen_cache *cache, unsigned int bank)
{ return (unsigned int *)(cache->allocation[bank] | SCREEN_CACHE_UNCACHED_ALIAS); }

void x70_screen_cache_begin(void) { pending_count=0;pending_painter_count=0; }
void x70_screen_cache_paint(x70_screen_painter painter)
{
    if(!painter)return;
    if(pending_painter_count==PAINTERS){++x70_screen_cache_painters_refused;return;}
    pending_painters[pending_painter_count++]=painter;
}
void x70_screen_cache_end(void)
{
    unsigned int i,sequence=publication_sequence;
    struct publication *next=&publications[(sequence+1)&1];
    for(i=0;i<pending_count;i++)next->cache[i]=pending[i];
    next->count=pending_count;next->mode=x70_screen_cache_mode;
    for(i=0;i<pending_painter_count;i++)next->painters[i]=pending_painters[i];
    next->painter_count=pending_painter_count;
    /* Warm UILIB passes must not wait on the VGLIB render semaphore. Hand
     * off immutable cache pointers; the render task takes its own snapshot. */
    if(pending_count || publications[sequence&1].count || publications[sequence&1].mode!=next->mode ||
       pending_painter_count || publications[sequence&1].painter_count)
        NATIVE_FIELD(int,ov48b_updates,SCREEN_CACHE_UPDATE_QUEUE_QUEUED)=1;
    barrier();publication_sequence=sequence+1;
}
static void snapshot(void)
{
    struct publication candidate;
    unsigned int sequence,i,attempt;
    /* Never spin on a preempted UILIB writer. A bounded read retains the
     * preceding complete publication if both attempts race a new pass. */
    for(attempt=0;attempt<2;attempt++) {
        sequence=publication_sequence;barrier();candidate=publications[sequence&1];barrier();
        if(sequence!=publication_sequence)continue;
        for(i=0;i<candidate.count;i++)shown[i]=candidate.cache[i];
        shown_count=candidate.count;shown_mode=candidate.mode;
        for(i=0;i<candidate.painter_count;i++)shown_painters[i]=candidate.painters[i];
        shown_painter_count=candidate.painter_count;return;
    }
}
int x70_screen_cache_painter_shown(x70_screen_painter painter)
{
    unsigned int i;
    for(i=0;i<shown_painter_count;i++)if(shown_painters[i]==painter)return 1;
    return 0;
}
unsigned int x70_screen_cache_published(struct x70_screen_cache_bitmap *bitmaps, unsigned int max)
{
    unsigned int sequence,i,count,attempt;
    for(attempt=0;attempt<2;attempt++) {
        struct publication candidate;
        sequence=publication_sequence;barrier();candidate=publications[sequence&1];barrier();
        if(sequence!=publication_sequence)continue;
        if(candidate.mode==X70_SCREEN_CACHE_OFF)return 0;
        for(i=count=0;i<candidate.count && count<max;i++) {
            struct x70_screen_cache *cache=candidate.cache[i];
            if(cache->ready!=1 || !cache->width || !cache->height)continue;
            bitmaps[count++]=(struct x70_screen_cache_bitmap){pixels(cache,cache->front),cache->x,cache->y,
                cache->width,cache->height,cache->revision*2u+cache->front};
        }
        return count;
    }
    return 0;
}
static void release_objects(struct x70_screen_cache *cache)
{
    unsigned int i;
    for(i=0;i<cache->count;i++) {
        struct VglibObject *object=cache->objects[i].object;
        if(cache->objects[i].kind-4u<3) vglib_delete_shape_object(object);
        else vglib_delete_image_object(object);
    }
    cache->count=0;
}
int x70_screen_cache_release(struct x70_screen_cache *cache)
{
    unsigned int bank;
    if(!cache||!cache->storage)return -22;
    for(bank=0;bank<2;bank++)if(cache->allocation[bank]&&
        x70_compositor_bitmap_in_use(pixels(cache,bank),cache->capacity[bank]))return -16;
    vglib_lock();cache->ready=2;cache->valid=0;vglib_unlock();
    release_objects(cache);
    for(bank=0;bank<2;bank++){
        if(cache->allocation[bank])cache->storage->release(cache->allocation[bank]);
        cache->allocation[bank]=0;cache->capacity[bank]=0;
    }
    /* A render may still hold this cache in its last publication snapshot.
     * Stay unrenderable until a new present allocates both banks again. */
    cache->error=0;
    return 0;
}

/* The native state a capture sets aside around its painter. */
struct capture_state {
    struct ov48b_object_list saved[SCREEN_CACHE_OBJECT_LIST_COUNT];
    unsigned int palette[SCREEN_CACHE_PALETTE_SIZE/4];
    struct ov48b_halfword_state halfwords;
};
/* A changed overlay: draw it again and capture its native objects. Returns
 * nonzero when the overlay must not be queued. */
static int __attribute__((noinline)) capture_with(struct capture_state *state,struct x70_screen_cache *cache,
    unsigned int revision,int x,int y,unsigned int width,unsigned int height,void (*draw)(void))
{
    struct ov48b_object_list *saved=state->saved;
    struct ov48b_resource_object *object,*next;
    unsigned int bank,i,size,back,previous_ready;
    int complete=1;
    /* A preceding render must finish before the inactive bitmap or
     * the captured native object set can be replaced. */
    vglib_lock();previous_ready=cache->ready;cache->ready=2;vglib_unlock();
    back=cache->front^1;size=width*height*4;
    if(cache->capacity[back]<size) {
        unsigned int allocation=cache->storage->allocate(size);
        unsigned int front=cache->front;
        if(allocation) {
            if(cache->allocation[back])cache->storage->release(cache->allocation[back]);
            cache->allocation[back]=allocation;cache->capacity[back]=size;
        } else if(cache->capacity[front]>=size &&
                  !x70_compositor_bitmap_in_use(pixels(cache,front),cache->capacity[front])) {
            /* No room for a second bank (X70's object heap after playback
             * holds stock's own 240 x 480 image). A capturing cache is not
             * presented, so once no output holds the front bank the redraw
             * goes into it: the bank moves to the back slot. */
            if(cache->allocation[back])cache->storage->release(cache->allocation[back]);
            cache->allocation[back]=cache->allocation[front];cache->capacity[back]=cache->capacity[front];
            cache->allocation[front]=0;cache->capacity[front]=0;
        } else {vglib_lock();cache->ready=previous_ready;cache->error=-12;vglib_unlock();return 1;}
    }
    /* Stock's VGLIB semaphore is not recursive. Publish PREPARING
     * under it, then invoke stock upload/delete APIs outside it. The
     * render task skips this cache until its object transfer commits. */
    release_objects(cache);
    memcpy(state->palette,&ov48b_palette,SCREEN_CACHE_PALETTE_SIZE);state->halfwords=ov48b_halfwords;
    for(bank=1;bank<SCREEN_CACHE_OBJECT_LIST_COUNT;bank++)saved[bank]=ov48b_object_lists[bank];
#if SCREEN_CACHE_PALETTE_REUSE_SWITCH
    NATIVE_FIELD(int,ov48b_palette,SCREEN_CACHE_PALETTE_REUSE_DISABLED)=1;
#endif
    draw();
    /* Transfer only this painter's handles. Detach its pool objects so
     * stock never uploads or draws them again on a warm OSD pass. */
    for(bank=1;bank<SCREEN_CACHE_OBJECT_LIST_COUNT;bank++) {
        object=saved[bank].tail ? saved[bank].tail->next : ov48b_object_lists[bank].head;
        while(object) {
            next=object->next;
            if(cache->count<128 && ov48b_create_object_handle(object)) {
                i=cache->count++;
                cache->objects[i].object=(void *)object->handle;
                cache->objects[i].kind=object->kind;cache->objects[i].group=object->bank;
                vglib_object_set_visible_api((void *)object->handle,0);
                object->handle=0;
            } else complete=0;
            ov48b_clear_resource_object(object);
            object=next;
        }
        ov48b_object_lists[bank]=saved[bank];
        if(saved[bank].tail)saved[bank].tail->next=0;
    }
    memcpy(&ov48b_palette,state->palette,SCREEN_CACHE_PALETTE_SIZE);ov48b_halfwords=state->halfwords;
    cache->revision=revision;cache->width=width;cache->height=height;cache->raster_x=x;cache->raster_y=y;
    vglib_lock();barrier();cache->valid=complete;cache->ready=complete?0:2;cache->error=complete?0:-28;vglib_unlock();
    if(!complete){release_objects(cache);return 1;}
    return 0;
}
static int __attribute__((noinline)) capture_on_stack(struct x70_screen_cache *cache,unsigned int revision,
    int x,int y,unsigned int width,unsigned int height,void (*draw)(void))
{
    struct capture_state state;
    return capture_with(&state,cache,revision,x,y,width,height,draw);
}
/* The capture state (about 250 B) is in BSS, not a local: present runs on
 * UILIB (task 0x21, 4 KiB, checked by stock's task-stack guard), from the
 * screen overlays lib/menu draws after the menu rows, with the painter's
 * own frames below it (STABILITY-AUDIT-20261106 R2). One capture at a time;
 * a nested or concurrent one (none known: painters do not present, and
 * every present is a screen-overlay draw on UILIB) takes the on-stack path,
 * so behaviour never depends on the guard. */
static struct capture_state capture_state;
static volatile int capture_busy;
X70_SHARED unsigned int x70_screen_cache_capture_reentries;   /* diagnostics */
static int capture(struct x70_screen_cache *cache,unsigned int revision,
    int x,int y,unsigned int width,unsigned int height,void (*draw)(void))
{
    int result;
    if(__sync_lock_test_and_set(&capture_busy,1)) {
        ++x70_screen_cache_capture_reentries;
        return capture_on_stack(cache,revision,x,y,width,height,draw);
    }
    result=capture_with(&capture_state,cache,revision,x,y,width,height,draw);
    __sync_lock_release(&capture_busy);
    return result;
}

void x70_screen_cache_present(struct x70_screen_cache *cache,unsigned int revision,
    int x,int y,unsigned int width,unsigned int height,void (*draw)(void))
{
    unsigned short w=width,h=height;
    float fx=x,fy=y;
    if(!cache || !draw)return;
    if(!cache->storage){cache->error=-22;return;}
    /* Readback has finished using these handles. Reclaim them through
     * stock in UILIB task context, outside the nonrecursive VGLIB lock. */
    if(cache->ready==1 && cache->count)release_objects(cache);
    if(x70_screen_cache_mode==X70_SCREEN_CACHE_OFF)return;
    if(pending_count==CACHES){cache->error=-28;return;}
    fm_overlay_transform_geometry(15,&fx,&fy,&w,&h);
    if(!w || !h || fx<0 || fy<0)return;
    x=(int)fx;y=(int)fy;width=w;height=h;
    if((!cache->valid || cache->revision!=revision || cache->width!=width || cache->height!=height) &&
       capture(cache,revision,x,y,width,height,draw))return;
    /* Moving retained pixels does not invalidate their content. */
    cache->x=x;cache->y=y;
    pending[pending_count++]=cache;
}

/* VGLIB task, selected stock surface and lock already held. Render each
 * changed overlay alone using its original native objects, then read back
 * its rectangle. The ordinary stock clear follows, on the same surface. */
static void raster(unsigned int width,unsigned int height,int surface,void *native_object)
{
    unsigned int n,i,group,back;
    for(n=0;n<shown_count;n++) {
        struct x70_screen_cache *cache=shown[n];
        back=cache->front^1;
        if(cache->ready!=0 || !cache->allocation[back] || cache->capacity[back]<cache->width*cache->height*4 ||
           cache->raster_x+cache->width>width || cache->raster_y+cache->height>height)continue;
        vgc_set_float_vector(0x1121,4,(const float *)&render_state.viewport_parameter);
        vgc_client_mask_rectangle(0,0,width,height);
        for(group=20;group--;)for(i=0;i<cache->count;i++)if(cache->objects[i].group==group) {
            struct VglibObject *object=cache->objects[i].object;
            object->operations->set_visible(object,1);
            object->operations->draw(object);
            object->operations->set_visible(object,0);
        }
        vgc_client_finish();
        /* Use the same native surface export as stock's frame renderer.
         * It resolves the accelerator's surface layout into top-down OSD
         * pixels; copy just the overlay rectangle from its ordinary target. */
        if(!egl_copy_surface_to_pixmap(render_state.egl_display,(void *)surface,native_object))continue;
        {
            const unsigned int *source=(void *)(((unsigned int *)native_object)[7]|SCREEN_CACHE_UNCACHED_ALIAS);
            unsigned int row;
            for(row=0;row<cache->height;row++)
                memcpy(pixels(cache,back)+row*cache->width,
                    source+(cache->raster_y+row)*width+cache->raster_x,cache->width*4);
        }
        barrier();cache->front=back;cache->ready=1;cache->renders++;
    }
}
int x70_screen_cache_frame(int stage,unsigned int width,unsigned int height,int surface,void *object)
{
    snapshot();
    raster(width,height,surface,object);
    return render_stage_frame(stage,width,height,surface,object);
}
FM_HOOK_CALL(vglib_update_display_surfaces,render_stage_frame,1,x70_screen_cache_frame);
FM_HOOK_CALL(vglib_update_display_surfaces,render_stage_frame,2,x70_screen_cache_frame);
FM_HOOK_CALL(vglib_update_display_surfaces,render_stage_frame,3,x70_screen_cache_frame);
FM_HOOK_CALL(vglib_update_display_surfaces,render_stage_frame,4,x70_screen_cache_frame);
FM_HOOK_CALL(vglib_update_display_surfaces,render_stage_frame,5,x70_screen_cache_frame);

/* Source-over for straight-alpha OSD words. Transparent pixels leave the
 * newly rendered stock OSD alone; opaque pixels need no channel arithmetic. */
static unsigned int over(unsigned int source,unsigned int destination)
{
    unsigned int a=source&255,b=destination&255,alpha=a*255+b*(255-a),out=(alpha+127)/255,shift;
    if(!a)return destination;
    if(a==255 || !b)return source;
    for(shift=8;shift<32;shift+=8) {
        unsigned int s=(source>>shift)&255,d=(destination>>shift)&255;
        out|=((s*a*255+d*b*(255-a)+alpha/2)/alpha)<<shift;
    }
    return out;
}
static void copy(struct x70_screen_cache *cache,unsigned int *destination,unsigned int pitch)
{
    unsigned int y,x;
    const unsigned int *source=pixels(cache,cache->front);
    for(y=0;y<cache->height;y++) {
        unsigned int *row=destination+(cache->y+y)*pitch+cache->x;
        for(x=0;x<cache->width;x++)row[x]=over(source[y*cache->width+x],row[x]);
    }
}
static void present(unsigned int width,unsigned int height,unsigned int engine)
{
    unsigned int i,count=0;
    struct x70_compositor_bitmap layers[CACHES];
    if(shown_mode==X70_SCREEN_CACHE_OFF){x70_compositor_present_bitmaps(engine,0,0);return;}
    for(i=0;i<shown_count;i++) {
        struct x70_screen_cache *cache=shown[i];
        if(cache->ready!=1 || cache->x+cache->width>width || cache->y+cache->height>height)continue;
        if(shown_mode==X70_SCREEN_CACHE_COMPOSITOR)layers[count++]=(struct x70_compositor_bitmap){pixels(cache,cache->front),cache->width*4,
            cache->x,cache->y,cache->width,cache->height};
    }
    x70_compositor_present_bitmaps(engine,layers,count);
}
/* Called after stock configures its fresh OSD, before its normal display
 * publication and completion wait. No second timing source or presentation. */
void x70_screen_cache_display(int stage,const void *dimensions,unsigned int buffer,unsigned int primary,unsigned int options)
{
    const unsigned short *size=dimensions;
    unsigned int engine,interrupts;
    /* The display timing IRQ runs on VGLIB's CPU. Its retained-window
     * staging must not overwrite stock window 0 between configuration and
     * capture of the new stock packet. This bounded transaction contains
     * only register/shadow setters: no locks, allocation, rendering or waits. */
    /* COPY is the default: hardware windows replace the OSD beneath them,
     * showing live view through menus. Its CPU blend is outside the
     * bounded display-register transaction. */
    if(shown_mode==X70_SCREEN_CACHE_COPY) {
        unsigned int i;
        for(i=0;i<shown_count;i++) {
            struct x70_screen_cache *cache=shown[i];
            if(cache->ready==1 && cache->x+cache->width<=size[0] && cache->y+cache->height<=size[1]) {
                copy(cache,(void *)(buffer|SCREEN_CACHE_UNCACHED_ALIAS),size[0]);
                /* Stock enables its OSD window only when one of its own
                 * objects drew (render_stage_frame's result). A screen the
                 * cache owns is shown even when stock drew none; ordinary
                 * overlays keep stock's choice, so a frame stock leaves
                 * empty (for example before review masks) stays hidden. */
                if(cache->shows_screen)options|=1;
            }
        }
    }
    /* A painter writes its pixels where COPY blends a cache: on this task,
     * into the finished frame's uncached view (so no line is left to clean),
     * before stock hands the buffer to the display. It paints in every
     * mode: it owns the pixels it writes and holds none to show in a window. */
    if(shown_painter_count) {
        const struct FM_OsdSurface surface={(void *)(buffer|SCREEN_CACHE_UNCACHED_ALIAS),size[0],size[1],size[0]};
        unsigned int i;
        for(i=0;i<shown_painter_count;i++)shown_painters[i](&surface);
        options|=1;
    }
    __asm__ volatile("mrs %0,cpsr\n\tcpsid if" : "=r"(interrupts) :: "memory");
    vglib_configure_display(stage,dimensions,buffer,primary,options);
    engine=FM_DisplayEngine_selected();
    present(size[0],size[1],engine);
    __asm__ volatile("dsb sy\n\tmsr cpsr_c,%0" :: "r"(interrupts) : "memory");
}
FM_HOOK_CALL(vglib_update_display_surfaces,vglib_configure_display,1,x70_screen_cache_display);
FM_HOOK_CALL(vglib_update_display_surfaces,vglib_configure_display,2,x70_screen_cache_display);
FM_HOOK_CALL(vglib_update_display_surfaces,vglib_configure_display,3,x70_screen_cache_display);
FM_HOOK_CALL(vglib_update_display_surfaces,vglib_configure_display,4,x70_screen_cache_display);
FM_HOOK_CALL(vglib_update_display_surfaces,vglib_configure_display,5,x70_screen_cache_display);

extern void fujimod_overlay_preference_changed(void) __attribute__((weak));
static const struct FM_ActionChoiceDeclaration rendering_choices[] = {
    {"COMPOSITOR", X70_SCREEN_CACHE_COMPOSITOR},
    {"COPY", X70_SCREEN_CACHE_COPY},
    {"OFF", X70_SCREEN_CACHE_OFF},
};
void ScreenCache_modeText(struct FM_Text *out)
{
    const char *text = x70_screen_cache_mode == X70_SCREEN_CACHE_COMPOSITOR ? FM_N("COMP.") :
        x70_screen_cache_mode <= X70_SCREEN_CACHE_OFF ? rendering_choices[x70_screen_cache_mode].caption : "";
    unsigned int index = 0;
    while (text[index] && index + 1 < sizeof out->utf8) {
        out->utf8[index] = text[index];
        ++index;
    }
    out->utf8[index] = 0;
    out->resource = 0;
}
int x70_screen_cache_set_mode(enum x70_screen_cache_mode mode)
{
    if((unsigned int)mode>X70_SCREEN_CACHE_OFF)return -1;
    x70_screen_cache_mode=mode;
    if(fujimod_overlay_preference_changed)fujimod_overlay_preference_changed();
    x70_menu_redraw();return 0;
}
static int rendering_read(uint32_t item)
{(void)item;return (int)x70_screen_cache_mode;}
static enum FM_Result rendering_write(uint32_t item,int value)
{
    (void)item;
    return x70_screen_cache_set_mode((enum x70_screen_cache_mode)value) == 0 ?
        FM_Result_DONE : FM_Result_REJECTED;
}
FM_ACTION(screen_overlay_rendering, .label = "OVERLAY RENDERING", .read = rendering_read,
          .write = rendering_write, FM_CHOICES(rendering_choices));
FM_MENU(screen_overlay_rendering, VALUE(screen_overlay_rendering, TEXT(ScreenCache_modeText)));
/* ORDER 4 is the row's old key on the DEVTOOLS page. */
FM_MENU_ATTACH(screen_overlay_rendering, IN(dev_tools), ORDER(4));
