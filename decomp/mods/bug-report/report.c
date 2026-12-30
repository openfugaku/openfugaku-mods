/* The recorder is nonblocking. This lower-priority worker owns all capture,
 * snapshotting, formatting and storage waits; scanner/render callbacks do none. */
#include <string.h>
#include "fm_features.h"
#include "report.h"
#include "fm_log.h"
#include "fm_memory_guard.h"
#include "fm_tasks.h"
#include "x70_timer_clock.h"
#include "x70_tar.h"
#include "generated/manifest.h"
#include "x70_spare_memory.h"
#ifndef XPP_TARGET
#include "link_memory.h"
#endif
#ifdef XPP_TARGET
#include "xpp/port.h"
#endif
X70_SHARED volatile unsigned int report_phase,report_enabled=1,report_serial,report_bytes,report_total_bytes,report_cutoff;
X70_SHARED volatile unsigned int report_open_probes,report_write_count;
X70_SHARED volatile int report_error,report_worker;
X70_SHARED unsigned int report_ticks,report_fine;
X70_SHARED char report_path[64],report_captured_at[20];
X70_SHARED struct report_blob report_files[REPORT_FILES];
X70_SHARED unsigned int report_file_count;
#ifndef XPP_TARGET
X70_SHARED static struct report_archive *archive;
X70_SHARED static unsigned int archive_used;
#endif
#ifdef XPP_TARGET
static char url_text[REPORT_URL_BYTES];
char *report_url=url_text;
#else
X70_SHARED char *report_url;
X70_SHARED struct report_link_memory *report_link_memory;
/* Held from the report's start until DISP/BACK dismisses its QR screen; the
 * camera keeps shooting and opening menus meanwhile. */
FM_MEMORY_PLAN(link_plan,"bug-report/link",FM_PLAN_FEATURE,FM_PLAN_ALL_PHASES,"bug-report",FM_PLAN_DEVICE,
               sizeof(struct report_link_memory),8,1);
int report_link_reserve(void)
{
    if(!report_link_memory)report_link_memory=FM_PLAN_RESERVE(link_plan,sizeof *report_link_memory);
    if(!report_link_memory)return -12;
    report_link_memory->url[0]=0;report_url=report_link_memory->url;FM_Critical_publish();
    return 0;
}
void report_link_release(void)
{
    struct report_link_memory *held=report_link_memory;
    if(!held)return;
    report_url=0;report_link_memory=0;FM_Critical_publish();
    x70_spare_memory_release(held);
}
#endif
#ifdef A7_CARD_TARGET
/* Only the report worker reads and writes this JSON encoder workspace. */
static report_manifest_t manifest X70_DATA_REGION_ZERO(report_manifest);
#else
X70_SHARED static report_manifest_t manifest;
#endif
X70_SHARED static unsigned int manifest_length;
#ifdef XPP_TARGET
extern int dispatch_delay_request(int);
#define report_sleep dispatch_delay_request
#else
extern int kernel_timed_sleep_task(int);
#define report_sleep kernel_timed_sleep_task
#endif

void report_hex(char *out,unsigned int value)
{
    unsigned int i;for(i=0;i<8;i++)out[i]="0123456789abcdef"[(value>>(28-i*4))&15];out[8]=0;
}
/* A scanner-owned long-press latch, fed the button's debounced contact and a
 * millisecond clock. Returns REPORT_HOLD_*; no work allocation or I/O here.
 * While timing, the caller keeps the press from stock; a release before the
 * deadline is a tap, and one at or after it fires. Firing owns the contact
 * until its release. */
int report_hold(unsigned int held,unsigned int now_ms)
{
    static unsigned int state,started;
    if(!held){
        unsigned int previous=state;state=0;
        /* The deadline can pass between the last held scan and the release. */
        if(previous==1)return now_ms-started>=REPORT_HOLD_MS?REPORT_HOLD_FIRE:REPORT_HOLD_TAP;
        return previous?REPORT_HOLD_OWNED:REPORT_HOLD_UP;
    }
    if(!state){state=1;started=now_ms;}
    if(state==1&&now_ms-started>=REPORT_HOLD_MS){state=2;return REPORT_HOLD_FIRE;}
    return REPORT_HOLD_OWNED;
}
#ifndef XPP_TARGET
void report_request(void)
{
    if(report_worker<=0||report_phase==REPORT_REQUESTED||report_phase==REPORT_CAPTURE||report_phase==REPORT_WRITE)return;
    report_capture_time(report_captured_at);
    FM_LOG(BugReport_Request,0,0,0);report_phase=REPORT_REQUESTED;FM_Critical_publish();
    report_ui_loading();report_screen_latch();
    report_wake();
}
#endif
void report_wake(void)
{
    (void)FM_Tasks_wake((FM_TaskId)report_worker);
}
void report_add(const char *name,const void *data,unsigned int size)
{
    struct report_blob *blob;
    if(report_file_count>=REPORT_FILES)return;
    blob=&report_files[report_file_count++];blob->name=name;blob->data=data;
    blob->read=0;blob->size=data||!size?size:0;blob->status=data||!size?0:-2;
}
void report_add_reader(const char *name,unsigned int size,
                       unsigned int (*read)(unsigned int,const void **))
{
    struct report_blob *blob;
    if(report_file_count>=REPORT_FILES)return;
    blob=&report_files[report_file_count++];blob->name=name;blob->data=0;
    blob->read=read;blob->size=read?size:0;blob->status=read?0:-2;
}
#ifndef XPP_TARGET
static int archive_flush(void)
{
    int status;if(!archive_used)return 0;
    status=report_storage_write(archive->buffer,archive_used);
    if(!status){
        unsigned int written=archive_used;
        if(report_bytes<REPORT_INLINE_BYTES){unsigned int n=REPORT_INLINE_BYTES-report_bytes;if(n>written)n=written;memcpy(report_link_memory->inline_bytes+report_bytes,archive->buffer,n);}
        report_bytes+=written;archive_used=0;report_ui_progress();
        if(!report_write_count)FM_LOG(BugReport_Write_First,0,report_bytes,written);
        report_write_count++;
    }
    return status;
}
static int archive_write(mtar_t *tar,const void *data,unsigned int size)
{
    const unsigned char *in=data;unsigned int n;(void)tar;
    while(size){n=sizeof archive->buffer-archive_used;if(n>size)n=size;
        memcpy(archive->buffer+archive_used,in,n);
        archive_used+=n;in+=n;size-=n;
        if(archive_used==sizeof archive->buffer&&archive_flush())return MTAR_EWRITEFAIL;
    }return 0;
}
#else
static int archive_write(mtar_t *tar, const void *data, unsigned int size)
{
    (void)tar;
    return report_storage_write(data, size) ? MTAR_EWRITEFAIL : 0;
}
#endif
static int entry(mtar_t *tar,const char *name,const void *data,unsigned int size,unsigned int (*read)(unsigned int,const void **))
{
    if(mtar_write_file_header(tar,name,size))return -5;
    if(read){
        unsigned int offset=0;
        while(offset<size){
            const void *part;unsigned int n=read(offset,&part);
            if(!n||n>size-offset||mtar_write_data(tar,part,n))return -5;
            offset+=n;
        }
    }else if(size&&mtar_write_data(tar,data,size))return -5;
    return 0;
}
enum { TAR_BLOCK_BYTES = 512 };
static unsigned int tar_entry_size(unsigned int size)
{return TAR_BLOCK_BYTES+((size+TAR_BLOCK_BYTES-1)&~(TAR_BLOCK_BYTES-1u));}
static void wait_for_loading_frame(void)
{
    unsigned int polls=0;
    while(report_loading&&!report_loading_presented&&polls<50){
        report_sleep(10);++polls;
    }
}
static int prepare_manifest(char *text, unsigned int capacity)
{
    unsigned int i,total=1024;int length;
    json_defaults_report_manifest(&manifest);
    manifest.format_version=1;strcpy(manifest.firmware,report_firmware);strcpy(manifest.commit,report_commit);
    manifest.dirty=report_build_dirty;report_hex(manifest.ticks,report_ticks);report_hex(manifest.log_cutoff,report_cutoff);
    strcpy(manifest.captured_at,report_captured_at);
    manifest.timer_offset=report_fine;manifest.snapshot_best_effort=1;
    for(i=0;i<report_file_count;i++){
        struct report_blob *blob=&report_files[i];report_manifest_files_item_t *item=&manifest.files.items[i];
        strcpy(item->path,blob->name);item->bytes=blob->size;item->status=blob->status;manifest.files.n++;
        if(!blob->status)total+=tar_entry_size(blob->size);
    }
    length=json_write_report_manifest(&manifest,text,capacity);
    if(length<0)return -28;
    manifest_length=(unsigned int)length;total+=tar_entry_size(manifest_length);
    report_total_bytes=total;report_ui_progress();return length;
}
void report_collect_recent(struct FM_LogRecord *records, unsigned int capacity)
{
    unsigned int count = 0, after = 0, tries = 0;
    while (count < capacity && tries++ < 256) {
        int copied = FM_Log_copy(after, report_cutoff, records + count, capacity - count);
        if (copied < 0) {
            report_sleep(1);
            continue;
        }
        if (!copied) break;
        count += (unsigned int)copied;
        after = records[count - 1].sequence;
    }
    report_add("fujimod-log.bin", records, count * sizeof *records);
}

void report_run(void)
{
    unsigned int i;int status=0,length,handle_open=0;mtar_t tar={0};
    report_phase=REPORT_CAPTURE;report_error=0;report_bytes=0;report_total_bytes=0;report_file_count=0;report_write_count=0;
#ifdef XPP_TARGET
    /* XPP has two source records with fixed names. Keep the formatter on
     * the worker stack and composite the first entry in its final TAR slot. */
    char manifest_text[1024], *archive_buffer;
    struct report_blob *screen = FM_ReportScreenAdd();
#else
    int loading;
    archive_used=0;
    loading=report_loading;if(!loading)loading=report_ui_loading();
    report_screen_prepare();report_screen_add();
#endif
    {struct timer_clock_sample clock;
     (void)x70_timer_clock_read(&clock);
     report_ticks=clock.raw.tick;
     report_fine=clock.raw.reload>=clock.raw.count?clock.raw.reload-clock.raw.count:0;}
    /* The free-memory canary's state as the report starts, inside its log. */
    FM_MemoryGuard_check();
    report_cutoff=FM_LOG(BugReport_Begin,0,report_ticks,report_fine);
    if(!report_cutoff){FM_Critical_publish();if(FM_Log_state)report_cutoff=*(volatile unsigned int *)&FM_Log_state->next_sequence;}
#ifndef XPP_TARGET
    if(report_link_reserve()){status=-12;goto done;}
    /* Stock lends the archive while the report runs (x70_spare_memory_borrow_stock): it is no planned buffer. */
    archive=x70_spare_memory_borrow_stock(sizeof *archive,8);
    if(!archive){status=-12;goto done;}
#endif
    if(report_collect_reserve()){status=-12;goto done;}
#ifdef XPP_TARGET
    report_collect(manifest_text,sizeof manifest_text);
#else
    report_collect(archive->manifest_text,sizeof archive->manifest_text);
#endif
    {unsigned int source_bytes=0;for(i=0;i<report_file_count;i++)source_bytes+=report_files[i].size;
     FM_LOG(BugReport_Collect_Done,0,report_file_count,source_bytes);}
#ifdef XPP_TARGET
    length = prepare_manifest(manifest_text, sizeof manifest_text);
    if (length < 0) { status = length; goto done; }
    status = FM_ReportReserveArchive(&archive_buffer);
    if (status == FM_REPORT_NO_MEMORY && !screen->status) {
        /* Preserve the log and explain the missing screen in the manifest. */
        screen->status = status;
        screen->size = 0;
        length = prepare_manifest(manifest_text, sizeof manifest_text);
        if (length < 0) { status = length; goto done; }
        status = FM_ReportReserveArchive(&archive_buffer);
    }
    if (status) goto done;
    if (!screen->status) FM_ReportCaptureScreen(screen, archive_buffer + TAR_BLOCK_BYTES);
    report_ui_loading();
    wait_for_loading_frame();
#endif
    status=report_storage_open();FM_LOG(BugReport_Storage_Open_Done,0,status,report_open_probes);
    if(status)goto done;handle_open=1;
    report_phase=REPORT_WRITE;tar.write=archive_write;
#ifndef XPP_TARGET
    length=prepare_manifest(archive->manifest_text,sizeof archive->manifest_text);
    if(length<0){status=length;goto done;}
#endif
    for(i=0;i<report_file_count;i++){
        struct report_blob *blob=&report_files[i];
        if(!blob->status&&(status=entry(&tar,blob->name,blob->data,blob->size,blob->read)))goto done;
#ifndef XPP_TARGET
        if(i==0){
            report_screen_release();
            if(!loading){loading=report_ui_loading();report_ui_progress();}
            wait_for_loading_frame();
        }
#endif
    }
#ifdef XPP_TARGET
    if((status=entry(&tar,"manifest.json",manifest_text,length,0)))goto done;
    if(mtar_finalize(&tar)){status=-5;goto done;}
    report_bytes=report_total_bytes;
    report_write_count=1;
    FM_LOG(BugReport_Write_First,0,report_bytes,report_bytes);
#else
    length=json_write_report_manifest(&manifest,archive->manifest_text,sizeof archive->manifest_text);
    if(length<0||(unsigned int)length!=manifest_length){status=-28;goto done;}
    if((status=entry(&tar,"manifest.json",archive->manifest_text,length,0)))goto done;
    if(mtar_finalize(&tar)||(status=archive_flush())){status=-5;goto done;}
#endif
    FM_LOG(BugReport_Write_Last,0,report_bytes,report_write_count);
 done:
#ifndef XPP_TARGET
    report_screen_release();
#endif
    if(handle_open){int close_status=report_storage_close(status);if(!status)status=close_status;FM_LOG(BugReport_Storage_Close_Done,0,close_status,report_bytes);}
    report_collect_release();
#ifdef XPP_TARGET
    FM_ReportReleaseArchive();
#else
    if(archive)x70_spare_memory_return_stock(archive);
    archive=0;
#endif
    report_error=status;report_phase=status?REPORT_FAILED:REPORT_DONE;
    FM_LOG(BugReport_End,0,status,report_bytes);
    report_ui_ready();
}

FM_FEATURE("BUG REPORT");
