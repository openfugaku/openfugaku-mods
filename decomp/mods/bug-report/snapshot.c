/* Retained lossless display snapshot. No SD I/O, UI changes, or host rendering here. */
#include <string.h>
#include "report.h"
#include "snapshot.h"
#include "rom_lz4.h"
#include "x70_checksum.h"
#include "drivers/display/display_input_state.h"
#include "x70_compositor.h"
#include "dram_target.generated.h"

extern struct DisplaySavedBank display_saved_bank;
extern void app_copy_bytes(void *,const void *,unsigned int);
extern unsigned int graphics_allocate_locked(unsigned int,unsigned int);
extern void graphics_release_heap_address(unsigned int);

enum { SNAPSHOT_MAX_BYTES=8*1024*1024, SNAPSHOT_MAX_WIDTH=4096, SNAPSHOT_MAX_HEIGHT=2160 };
X70_SHARED struct report_snapshot_mailbox report_snapshot={REPORT_SNAPSHOT_MAGIC,2};
X70_SHARED static unsigned int snapshot_sequence,snapshot_engine,snapshot_allocation,snapshot_compress;
X70_SHARED static LZ4_stream_t snapshot_lz4;

static unsigned int word(unsigned int offset)
{return *(const unsigned int *)(report_snapshot.saved+offset);}

static void complete(int status,unsigned int phase)
{
    report_snapshot.status=status;report_snapshot.phase=phase;
    __asm__ volatile("dmb sy" ::: "memory");
    report_snapshot.completed=snapshot_sequence;
}

static void release(void)
{
    unsigned int allocation=snapshot_allocation;
    snapshot_allocation=0;report_snapshot.data=0;report_snapshot.bytes=0;
    report_snapshot.count=0;report_snapshot.capture_sequence=0;
    report_snapshot.raw_bytes=report_snapshot.blocks=report_snapshot.encoding=report_snapshot.block_bytes=0;
    if(allocation)graphics_release_heap_address(allocation);
}

static unsigned int block_count(void)
{
    unsigned int i,blocks=0;
    for(i=0;i<report_snapshot.count;i++)
        blocks+=(report_snapshot.spans[i].bytes+REPORT_SNAPSHOT_BLOCK_BYTES-1)/REPORT_SNAPSHOT_BLOCK_BYTES;
    return blocks;
}

/* Runs in the report worker, never in the display callback. Capture reserves
 * all block headers BEFORE the raw pixels. Compacting forward cannot overwrite
 * an unread block: each encoded block is no larger than its raw bytes + 16.
 * LZ4 writes into one 64 KiB scratch allocation, so source/destination never
 * overlap inside the codec. Spans continue to describe logical raw offsets. */
static void compress_snapshot(void)
{
    unsigned int i,blocks=block_count(),used=0,scratch;
    unsigned char *destination=(unsigned char *)(snapshot_allocation|DRAM_UNCACHED_ALIAS);
    unsigned int raw_address=report_snapshot.data;
    report_snapshot.phase=REPORT_SNAPSHOT_COMPRESSING;
    report_snapshot.raw_bytes=report_snapshot.bytes;
    scratch=graphics_allocate_locked(REPORT_SNAPSHOT_BLOCK_BYTES,~127U);
    if(scratch){
        unsigned char *temporary=(unsigned char *)(scratch|DRAM_UNCACHED_ALIAS);
        for(i=0;i<report_snapshot.count;i++){
            const struct report_snapshot_span *span=&report_snapshot.spans[i];
            unsigned int offset=0;
            while(offset<span->bytes){
                unsigned int bytes=span->bytes-offset,stored,codec=1,crc;
                const unsigned char *source=(const unsigned char *)
                    ((raw_address|DRAM_UNCACHED_ALIAS)+span->offset+offset);
                if(bytes>REPORT_SNAPSHOT_BLOCK_BYTES)bytes=REPORT_SNAPSHOT_BLOCK_BYTES;
                stored=LZ4_compress_fast_extState(&snapshot_lz4,(const char *)source,
                    (char *)temporary,bytes,bytes,1);
                crc=x70_crc32(source,bytes);
                if(!stored||stored>=bytes){
                    stored=bytes;codec=0;memmove(destination+used+16,source,bytes);
                }else app_copy_bytes(destination+used+16,temporary,stored);
                /* Payload lengths need not be word aligned. */
                {unsigned int words[4]={bytes,stored,codec,crc};
                 app_copy_bytes(destination+used,words,sizeof words);}
                used+=16+stored;offset+=bytes;
            }
        }
        graphics_release_heap_address(scratch);
        report_snapshot.data=snapshot_allocation&0x3fffffffU;report_snapshot.bytes=used;
        report_snapshot.blocks=blocks;report_snapshot.encoding=1;
        report_snapshot.block_bytes=REPORT_SNAPSHOT_BLOCK_BYTES;
    }
    /* If even scratch memory is unavailable, retain the raw pixels at their
     * original offset. RELEASE always owns the allocation's base address. */
    complete(0,REPORT_SNAPSHOT_READY);
}

static int add_span(unsigned int source,unsigned int geometry,unsigned int padding,unsigned int depth)
{
    unsigned int width=(geometry>>16)+1,height=(geometry&0xffff)+1,stride,bytes;
    struct report_snapshot_span *span;
    if((geometry&0xe000e000U)||(padding&~0xfffU)||
       !width||width>SNAPSHOT_MAX_WIDTH||!height||height>SNAPSHOT_MAX_HEIGHT)return -95;
    stride=(width+padding)*depth;
    bytes=(height-1)*stride+width*depth;
    if(source&0x80000000U||!report_ram((void *)source,bytes)||
       report_snapshot.count>=REPORT_SNAPSHOT_SPANS||bytes>SNAPSHOT_MAX_BYTES-report_snapshot.bytes)return -95;
    span=&report_snapshot.spans[report_snapshot.count++];
    span->source=source&0x3fffffffU;span->offset=report_snapshot.bytes;span->bytes=bytes;
    report_snapshot.bytes+=bytes;return 0;
}

static void capture(void *unused)
{
    const unsigned char *saved=(const void *)&display_saved_bank.contexts[snapshot_engine];
    unsigned int group,channel,i;int status=0;(void)unused;
    report_snapshot.phase=REPORT_SNAPSHOT_COPYING;
    report_snapshot.bytes=report_snapshot.count=0;
    app_copy_bytes(report_snapshot.saved,saved,sizeof report_snapshot.saved);
    if(word(0)&1)status=add_span(word(0x3c),word(0x38),word(0x40),2);
    for(group=0;!status&&group<2;group++){
        unsigned int base=0x50+group*0x4c,mode=word(base),enabled=word(base+4);
        if(!enabled)continue;
        if(mode>1){status=-95;break;}
        for(channel=0;!status&&channel<4;channel++){
            unsigned int item=base+12+channel*16;
            if(enabled&(1U<<(channel*4)))
                status=add_span(word(item+8),word(item+4),word(item+12),mode?4:2);
        }
    }
    if(!status&&!report_snapshot.count)status=-61;
    if(!status){
        snapshot_allocation=graphics_allocate_locked(report_snapshot.bytes+(snapshot_compress?block_count()*16:0),~127U);
        if(!snapshot_allocation)status=-12;
    }
    if(!status){
        report_snapshot.data=(snapshot_allocation&0x3fffffffU)+(snapshot_compress?block_count()*16:0);
        for(i=0;i<report_snapshot.count;i++){
            const struct report_snapshot_span *span=&report_snapshot.spans[i];
            app_copy_bytes((void *)((report_snapshot.data|DRAM_UNCACHED_ALIAS)+span->offset),
                (const void *)(span->source|DRAM_UNCACHED_ALIAS),span->bytes);
        }
        /* Refuse a changed source/geometry/opacity selection. This does not
         * claim silicon-atomic video DMA; physical copy timing needs qualification. */
        if(memcmp(report_snapshot.saved,saved,sizeof report_snapshot.saved))status=-11;
    }
    if(status){release();complete(status,REPORT_SNAPSHOT_FAILED);return;}
    report_snapshot.capture_sequence=snapshot_sequence;
    report_snapshot.raw_bytes=report_snapshot.bytes;
    if(!snapshot_compress){complete(0,REPORT_SNAPSHOT_READY);return;}
    __asm__ volatile("dmb sy" ::: "memory");
    report_snapshot.phase=REPORT_SNAPSHOT_FROZEN;
    report_wake();
}

int report_snapshot_pending(void)
{
    return report_snapshot.phase==REPORT_SNAPSHOT_FROZEN||
        (report_snapshot.requested!=report_snapshot.completed&&
         report_snapshot.phase!=REPORT_SNAPSHOT_QUEUED&&
         report_snapshot.phase!=REPORT_SNAPSHOT_COPYING&&
         report_snapshot.phase!=REPORT_SNAPSHOT_COMPRESSING);
}

void report_snapshot_service(void)
{
    unsigned int command;int status;
    if(report_snapshot.phase==REPORT_SNAPSHOT_FROZEN){compress_snapshot();return;}
    if(!report_snapshot_pending())return;
    snapshot_sequence=report_snapshot.requested;
    command=report_snapshot.command;snapshot_engine=report_snapshot.engine;
    if(command==REPORT_SNAPSHOT_RELEASE){release();complete(0,REPORT_SNAPSHOT_IDLE);return;}
    if((command!=REPORT_SNAPSHOT_CAPTURE&&command!=REPORT_SNAPSHOT_CAPTURE_COMPRESSED)||
       snapshot_engine>1||!snapshot_sequence||snapshot_sequence>255){
        complete(-22,snapshot_allocation?REPORT_SNAPSHOT_READY:REPORT_SNAPSHOT_FAILED);return;
    }
    if(snapshot_allocation){complete(-16,REPORT_SNAPSHOT_READY);return;}
    snapshot_compress=command==REPORT_SNAPSHOT_CAPTURE_COMPRESSED;
    report_snapshot.phase=REPORT_SNAPSHOT_QUEUED;report_snapshot.status=0;
    status=x70_compositor_post_render(capture,0);
    if(status)complete(status,REPORT_SNAPSHOT_FAILED);
}
