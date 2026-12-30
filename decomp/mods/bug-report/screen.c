/* Snapshot the displayed LCD planes at the request; the worker only writes BMP. */
#include <string.h>
#include "report.h"
#include "screen_bmp.h"
#include "drivers/display/display_input_state.h"
#include "drivers/display/output_configuration_state.h"
#include "fm_display_engine.h"
#include "x70_compositor.h"
#include "x70_yuv_overlay_rgb565.h"
#include "fm_color.h"
#include "dram_target.generated.h"

extern struct DisplaySavedBank display_saved_bank;
extern struct DisplayInputBank display_input_bank;
extern void app_copy_bytes(void *destination,const void *source,unsigned int size);
extern unsigned int graphics_allocate_locked(unsigned int bytes,unsigned int alignment);
extern void graphics_release_heap_address(unsigned int address);
extern int kernel_timed_sleep_task(int milliseconds);

enum { SCREEN_OSD_BYTES=SCREEN_PIXELS*4,SCREEN_MAX_LAYERS=4,SCREEN_MAX_RECTANGLES=12 };
enum { SCREEN_IDLE,SCREEN_COPYING,SCREEN_CAPTURED,SCREEN_COMPOSING,SCREEN_READY,SCREEN_FAILED };
struct screen_rectangle {
    unsigned int left,top,right,bottom,thickness,inset_x,inset_y;
    unsigned int red,green,blue,opacity,corners;
};
X70_SHARED static volatile unsigned int screen_state,screen_pool_address,screen_snapshot_address;
X70_SHARED static volatile int screen_status;
X70_SHARED static unsigned char screen_header[SCREEN_HEADER_BYTES];
X70_SHARED static struct x70_yuv_overlay_layer screen_layers[SCREEN_MAX_LAYERS];
X70_SHARED static unsigned int screen_layer_count;
X70_SHARED static struct screen_rectangle screen_rectangles[SCREEN_MAX_RECTANGLES];
X70_SHARED static unsigned int screen_rectangle_count;

static unsigned int read_word(const unsigned char *p)
{
    return *(const unsigned int *)p;
}

static int capture_rectangles(const unsigned char *saved)
{
    unsigned int enabled=read_word(saved+0xe8)&0x303ffU,index;
    screen_rectangle_count=0;
    for(index=0;index<SCREEN_MAX_RECTANGLES;index++){
        unsigned int auxiliary=index>=10,ordinal=auxiliary?index-10:index;
        unsigned int bit=auxiliary?ordinal+16:index;
        unsigned int shift=auxiliary?24+ordinal*2:index*2;
        unsigned int start_offset=auxiliary?0xec+ordinal*8:0xfc+index*8;
        unsigned int start,end,color_slot,width_slot,color_word,opacity_word,mode_word;
        struct screen_rectangle *rectangle;
        if(!(enabled&(1U<<bit)))continue;
        start=read_word(saved+start_offset);end=read_word(saved+start_offset+4);
        color_slot=(read_word(saved+0x154)>>shift)&3;
        width_slot=(read_word(saved+0x168)>>shift)&3;
        color_word=read_word(saved+0x158+color_slot*4);
        opacity_word=read_word(saved+0x16c);
        mode_word=read_word(saved+0x170);
        if((start|end)&0xf000f000U)return -1;
        rectangle=&screen_rectangles[screen_rectangle_count];
        rectangle->left=(start>>16)&0xfff;rectangle->top=start&0xfff;
        rectangle->right=(end>>16)&0xfff;rectangle->bottom=end&0xfff;
        rectangle->thickness=(read_word(saved+0x14c+(width_slot/2)*4)>>(width_slot%2*16))&0xffff;
        rectangle->opacity=(opacity_word>>(((mode_word>>bit)&1)*8))&0xff;
        rectangle->corners=auxiliary;
        rectangle->inset_x=rectangle->inset_y=0;
        if(rectangle->left>rectangle->right||rectangle->top>rectangle->bottom||
           rectangle->thickness&~0x7ffU||rectangle->opacity>128||
           (!rectangle->thickness&&rectangle->opacity))return -1;
        if(auxiliary){
            unsigned int inset=read_word(saved+0x174+ordinal*4);
            if(inset&0xf800f800U)return -1;
            rectangle->inset_x=inset>>16;rectangle->inset_y=inset&0x7ff;
            if((!rectangle->inset_x||!rectangle->inset_y)&&rectangle->opacity)return -1;
            if(color_word>0xffffffU)return -1;
            {
                int y=(int)(color_word&255),cb=(signed char)(color_word>>8),cr=(signed char)(color_word>>16);
                struct fm_color_rgb8 color=fm_color_ycbcr_to_rgb601((unsigned int)y,
                    (unsigned int)(cb+128),(unsigned int)(cr+128));
                rectangle->red=color.red;rectangle->green=color.green;rectangle->blue=color.blue;
            }
        }else{
            if(color_word>255)return -1;
            rectangle->red=rectangle->green=rectangle->blue=color_word;
        }
        ++screen_rectangle_count;
    }
    return 0;
}

static unsigned int rectangle_contains(const struct screen_rectangle *r,
                                       unsigned int x,unsigned int y)
{
    unsigned int horizontal,vertical;
    if(x<r->left||x>r->right||y<r->top||y>r->bottom||!r->opacity)return 0;
    if(!r->corners)return x-r->left<r->thickness||r->right-x<r->thickness||
        y-r->top<r->thickness||r->bottom-y<r->thickness;
    horizontal=y-r->top<r->thickness||r->bottom-y<r->thickness;
    vertical=x-r->left<r->thickness||r->right-x<r->thickness;
    return (horizontal&&(x-r->left<r->inset_x||r->right-x<r->inset_x))||
        (vertical&&(y-r->top<r->inset_y||r->bottom-y<r->inset_y));
}

static unsigned int blend_rectangle(unsigned int foreground,unsigned int opacity,unsigned int background)
{
    return (foreground*opacity+background*(128-opacity)+64)/128;
}

static void apply_rectangles(unsigned short *pixels,unsigned int y)
{
    unsigned int x,index;
    if(!screen_rectangle_count)return;
    for(x=0;x<SCREEN_WIDTH;x++){
        unsigned int packed=pixels[x],red=((packed>>11)&31)*255/31;
        unsigned int green=((packed>>5)&63)*255/63,blue=(packed&31)*255/31;
        for(index=0;index<screen_rectangle_count;index++){
            const struct screen_rectangle *r=&screen_rectangles[index];
            if(!rectangle_contains(r,x,y))continue;
            red=blend_rectangle(r->red,r->opacity,red);
            green=blend_rectangle(r->green,r->opacity,green);
            blue=blend_rectangle(r->blue,r->opacity,blue);
        }
        pixels[x]=(unsigned short)(((red>>3)<<11)|((green>>2)<<5)|(blue>>3));
    }
}

static int capture_layer(const unsigned char *saved,const struct DisplayInputContext *input,
                         unsigned int channel,unsigned int *layer_index)
{
    unsigned int enabled=read_word(saved+0xa0),geometry,address,padding,position;
    unsigned int width,height,x,y,alpha,stride;
    struct x70_yuv_overlay_layer *layer;
    const unsigned char *pixels;
    if(!(enabled&(1U<<(channel*4))))return 0;
    geometry=read_word(saved+0xac+channel*16);
    address=read_word(saved+0xb0+channel*16);
    padding=read_word(saved+0xb4+channel*16);
    alpha=saved[0xa4+channel];
    position=input->group_values[1][channel];
    width=((geometry>>16)&0x1fff)+1;height=(geometry&0x1fff)+1;
    x=(position>>16)&0x3fff;y=position&0x3fff;
    if((geometry&0xe000e000U)||(padding&~0xfffU)||alpha>128||
       x>=SCREEN_WIDTH||y>=SCREEN_HEIGHT||width>SCREEN_WIDTH-x||height>SCREEN_HEIGHT-y||
       (address&0xc0000000U)||address<0x40000U||width>8192||height>8192)
        return -1;
    stride=(width+padding)*4;
    if(stride<width*4||height>(0x20000000U-address)/stride||
       !report_ram((void *)address,(height-1)*stride+width*4))return -1;
    pixels=(const unsigned char *)(address|DRAM_UNCACHED_ALIAS);
    layer=&screen_layers[*layer_index];
    layer->pixels=pixels;layer->stride=stride;layer->width=width;layer->height=height;
    layer->x=x;layer->y=y;layer->alpha=alpha;
    ++*layer_index;
    return 0;
}

void report_screen_latch(void)
{
    unsigned int width=0,height=0,pitch=0,engine,video_address,allocation,snapshot;
    unsigned int index=1,channel,base=0,snapshot_bytes=SCREEN_OSD_BYTES,cursor;
    unsigned int *shown;
    const unsigned char *saved=0;
    const struct DisplayInputContext *input=0;
    const unsigned char *video;
    __sync_lock_test_and_set(&screen_status,-115);
    if(!__sync_bool_compare_and_swap(&screen_state,SCREEN_IDLE,SCREEN_COPYING)){
        screen_status=-16;return;
    }
    shown=x70_compositor_stock_frame(&width,&height,&pitch);
    if(!shown||width!=SCREEN_WIDTH||height!=SCREEN_HEIGHT||pitch!=SCREEN_WIDTH*4||
       !report_ram(shown,SCREEN_OSD_BYTES)){
        screen_status=-95;screen_state=SCREEN_FAILED;return;
    }
    /* Only the selected output engine is displayed: the other engine keeps
     * its last shadow (for example the LCD's after HDMI takes over). COPY
     * presentation leaves the stock surface in window 0; COMPOSITOR moves it
     * to window 3 beneath retained windows. Find the enabled window that
     * shows it. */
    engine=FM_DisplayEngine_selected();
    {
        /* The surface a window shows is not always the one stock draws into
         * next: the X-E2's flip leaves the window on the other buffer of the
         * pair while render_state.current_buffer already names the drawing one.
         * Either buffer of the shown stage is the stock surface. */
        const unsigned char *candidate=(const unsigned char *)&display_saved_bank.contexts[engine];
        unsigned int *pair[2]={shown,0},*first=x70_compositor_stock_buffer(0,0,0,0),
            *second=x70_compositor_stock_buffer(1,0,0,0);
        unsigned int which;
        pair[1]=first&&first!=shown?first:second&&second!=shown?second:0;
        for(channel=0;channel<4&&!saved;channel++){
            unsigned int window=read_word(candidate+0xb0+channel*16);
            if(!(read_word(candidate+0xa0)&(1U<<(channel*4))))continue;
            for(which=0;which<2;which++){
                if(pair[which]&&window==((unsigned int)pair[which]&0x3fffffffU)){
                    saved=candidate;input=&display_input_bank.contexts[engine];base=channel;
                    shown=pair[which];break;
                }
            }
        }
    }
    if(!saved){screen_status=-95;screen_state=SCREEN_FAILED;return;}
    if(capture_rectangles(saved)<0){screen_status=-95;screen_state=SCREEN_FAILED;return;}
    video_address=read_word(saved+0x3c);
    if(saved[0xa4+base]!=128||input->group_values[1][base]!=0||(video_address&0xc0000000U)||
       video_address<0x40000U||!report_ram((void *)video_address,SCREEN_BUFFER_BYTES)){
        screen_status=-95;screen_state=SCREEN_FAILED;return;
    }
    video=(const unsigned char *)(video_address|DRAM_UNCACHED_ALIAS);
    /* Lower-numbered windows cover higher-numbered windows, so apply them
     * after the stock window. Every plane is sampled before this call returns. */
    for(channel=base;channel>0;){
        --channel;
        if(capture_layer(saved,input,channel,&index)<0){
            screen_status=-95;screen_state=SCREEN_FAILED;return;
        }
    }
    for(channel=1;channel<index;channel++){
        unsigned int bytes=screen_layers[channel].width*screen_layers[channel].height*4;
        if(bytes>0xffffffffu-snapshot_bytes){screen_status=-95;screen_state=SCREEN_FAILED;return;}
        snapshot_bytes+=bytes;
    }
    allocation=graphics_allocate_locked(SCREEN_BUFFER_BYTES,~127u);
    if(!allocation){screen_status=-12;screen_state=SCREEN_FAILED;return;}
    screen_pool_address=allocation;
    app_copy_bytes((void *)(allocation|DRAM_UNCACHED_ALIAS),video,SCREEN_BUFFER_BYTES);
    snapshot=graphics_allocate_locked(snapshot_bytes,~127u);
    if(!snapshot){graphics_release_heap_address(allocation);screen_pool_address=0;screen_status=-12;screen_state=SCREEN_FAILED;return;}
    screen_snapshot_address=snapshot;
    cursor=snapshot|DRAM_UNCACHED_ALIAS;
    app_copy_bytes((void *)cursor,shown,SCREEN_OSD_BYTES);
    screen_layers[0].pixels=(const unsigned char *)cursor;
    screen_layers[0].stride=SCREEN_WIDTH*4;screen_layers[0].width=SCREEN_WIDTH;
    screen_layers[0].height=SCREEN_HEIGHT;screen_layers[0].x=0;screen_layers[0].y=0;
    screen_layers[0].alpha=saved[0xa4+base];
    cursor+=SCREEN_OSD_BYTES;
    for(channel=1;channel<index;channel++){
        struct x70_yuv_overlay_layer *layer=&screen_layers[channel];
        const unsigned char *pixels=layer->pixels;
        unsigned int row,row_bytes=layer->width*4;
        for(row=0;row<layer->height;row++)
            app_copy_bytes((void *)(cursor+row*row_bytes),pixels+row*layer->stride,row_bytes);
        layer->pixels=(const unsigned char *)cursor;layer->stride=row_bytes;
        cursor+=row_bytes*layer->height;
    }
    __asm__ volatile("dmb sy" ::: "memory");
    screen_layer_count=index;screen_status=0;screen_state=SCREEN_CAPTURED;
}

void report_screen_prepare(void)
{
    unsigned int row,source;
    unsigned char source_row[SCREEN_WIDTH*2];
    if(!__sync_bool_compare_and_swap(&screen_state,SCREEN_CAPTURED,SCREEN_COMPOSING))return;
    source=(screen_pool_address|DRAM_UNCACHED_ALIAS);
    for(row=0;row<SCREEN_HEIGHT;row+=8){
        unsigned int line;
        for(line=0;line<8;line++){
            unsigned int y=row+line;
            app_copy_bytes(source_row,(const void *)(source+y*SCREEN_WIDTH*2),sizeof source_row);
            x70_yuv_overlay_rgb565((unsigned short *)(source+y*SCREEN_WIDTH*2),
                source_row,SCREEN_WIDTH*2,
                (const struct x70_yuv_overlay_layer *)screen_layers,screen_layer_count,
                SCREEN_WIDTH,1,y);
            apply_rectangles((unsigned short *)(source+y*SCREEN_WIDTH*2),y);
        }
        kernel_timed_sleep_task(1);
    }
    __asm__ volatile("dmb sy" ::: "memory");
    screen_status=0;screen_state=SCREEN_READY;
}

static unsigned int screen_read(unsigned int offset,const void **out)
{
    if(screen_state!=SCREEN_READY)return 0;
    if(!offset){report_bmp_header(screen_header);*out=screen_header;return SCREEN_HEADER_BYTES;}
    if(offset<SCREEN_HEADER_BYTES||offset>=SCREEN_FILE_BYTES)return 0;
    *out=(const void *)((screen_pool_address|DRAM_UNCACHED_ALIAS)+(offset-SCREEN_HEADER_BYTES));
    return SCREEN_FILE_BYTES-offset;
}

void report_screen_add(void)
{
    struct report_blob *blob;
    if(report_file_count>=REPORT_FILES)return;
    blob=&report_files[report_file_count++];blob->name="screen.bmp";blob->data=0;
    blob->size=screen_state==SCREEN_READY?SCREEN_FILE_BYTES:0;
    blob->status=screen_state==SCREEN_READY?0:(screen_status?screen_status:-95);
    blob->read=screen_read;
}

void report_screen_release(void)
{
    unsigned int pool=screen_pool_address,snapshot=screen_snapshot_address;
    screen_pool_address=0;screen_snapshot_address=0;screen_layer_count=0;screen_rectangle_count=0;
    if(pool)graphics_release_heap_address(pool);
    if(snapshot)graphics_release_heap_address(snapshot);
    screen_status=0;screen_state=SCREEN_IDLE;
}
