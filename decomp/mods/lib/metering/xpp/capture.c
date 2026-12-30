/* XPP transport: observe before both stock cell clamps, preserving stock.
 * Checked X-T20 layout and provenance: lib/exposure/xpp/added-photometry/README.md.
 * Addresses belong to the selected target, never this transport source. */
/* These observation hooks preserve the native integer-only cell boundary and
 * do not require enabling or borrowing vector state in an interrupt context. */
/* Soft-float profiles (X-Processor 4) already keep VFP out; GCC 7.3.1 lacks the pragma. */
#ifndef __SOFTFP__
#pragma GCC target ("general-regs-only")
#endif
#include "x70mod.h"
#include "fm_xpp_context.h"
#include "FM_metering_xpp.h"
#include "FM_metering_xpp_layout.h"

extern const volatile unsigned char ui_mode[];
extern unsigned char *const metering_request;
extern const volatile unsigned char metering_ring[];
extern const short *volatile metering_primary_samples;
extern unsigned char *metering_dispatch_storage(void);
extern short *metering_primary_base(void);
extern int metering_read_bounded_log_cell(unsigned short normalization, unsigned int value);
extern char metering_capture_history[];
extern char metering_capture_command[], metering_live_capture_command[];
extern int FM_metering_xpp_request_current(const struct FM_queue_tag *tag);

/* 32 KiB, written only while a mod records (FM_metering_xpp_record), which starts after the settings load. */
#if defined(FM_XT20_BULK_REGION)
#define METERING_ROWS X70_DATA_REGION_BULK(FM_metering_xpp_rows)
#elif defined(XP4_TARGET)
#define METERING_ROWS X70_DATA_REGION_LATE(metering_rows)
#else
#define METERING_ROWS
#endif
short FM_metering_xpp_rows[FM_METERING_HISTORY_ROWS][FM_METERING_HISTORY_CELLS] METERING_ROWS;
unsigned char FM_metering_xpp_valid[FM_METERING_HISTORY_ROWS];
unsigned char FM_metering_xpp_modes[FM_METERING_HISTORY_ROWS];
volatile unsigned int FM_metering_xpp_jobs_started, FM_metering_xpp_jobs_completed;
volatile unsigned int FM_metering_xpp_cells_seen, FM_metering_xpp_retained_jobs;
volatile unsigned int FM_metering_xpp_capture_tagged, FM_metering_xpp_capture_flags;
volatile unsigned int FM_metering_xpp_capture_command;
static volatile unsigned int recording, missed;
int FM_metering_xpp_observing(void) { return recording!=0; }
static struct {
    struct FM_xpp_context owner;
    volatile unsigned int active;
    unsigned int primary, cell, next, seen, bad;
    unsigned int row, mode, reset;
    short offset;
    volatile unsigned int known;
    struct FM_queue_tag tag;
} capture;

static void invalidate(void)
{
    unsigned int i;
    for(i=0;i<FM_METERING_HISTORY_ROWS;++i) FM_metering_xpp_valid[i]=0;
}

static int reserve(void)
{
    return __sync_bool_compare_and_swap(&capture.active,0,2);
}
static void release(void)
{
    __sync_synchronize();
    capture.active=0;
}
static void invalidate_missed(void)
{
    if(__sync_lock_test_and_set(&missed,0)) invalidate();
}
void FM_metering_xpp_requests_epoch(void);
int FM_metering_xpp_record(int enabled)
{
    if(ui_mode[0]!=3 || !reserve()) return 0;
    invalidate_missed();
    if(!enabled || !recording) invalidate();
    if(recording!=(unsigned int)(enabled!=0)) FM_metering_xpp_requests_epoch();
    recording=enabled!=0;
    release();
    return 1;
}

static int owns_capture(void)
{
    struct FM_xpp_context current;
    if(capture.active!=1) return 0;
    __sync_synchronize();
    return FM_xpp_context_current(&current) && FM_xpp_context_equal(&capture.owner,&current);
}

/* Internal phase entries are separate so isolated native tests can exercise
 * the real transport with declared callers, without pretending to boot AE. */
int FM_metering_xpp_begin(const unsigned char *request)
{
    struct FM_xpp_context owner;
    if(ui_mode[0]!=3 || !recording || !FM_xpp_context_current(&owner) || !reserve()) return 0;
    if(!recording) { release();return 0; }
    invalidate_missed();
    ++FM_metering_xpp_jobs_started;
    capture.owner=owner;
    capture.next=0;capture.primary=0;capture.bad=0;capture.known=0;
    capture.mode=request[XPP_METERING_CAPTURE_PHOTOMETRY];
    capture.reset=request[5]==1 && XPP_METERING_REQUEST_MEASURES(request);
    __sync_synchronize();
    capture.active=1;
    return 1;
}

int FM_metering_xpp_capture_request(struct FM_queue_tag *tag)
{
    if(ui_mode[0]!=3 || !tag || !recording || !owns_capture() || !capture.known ||
       !FM_metering_xpp_request_current(&capture.tag)) return 0;
    *tag=capture.tag;
    return 1;
}

void FM_metering_xpp_complete(int retained_source)
{
    unsigned int row, i, cell;
    unsigned int mode=ui_mode[0];
    if(!owns_capture()) return;
    if(mode!=3) {
        if(mode>=4 && mode<=6) { invalidate();release(); }
        return;
    }
    ++FM_metering_xpp_jobs_completed;
    row=metering_ring[0];
    if(row>=FM_METERING_HISTORY_ROWS || missed) { invalidate_missed();invalidate();release();return; }
    if(retained_source>=0) {
        ++FM_metering_xpp_retained_jobs;
        if((unsigned int)retained_source<FM_METERING_HISTORY_ROWS &&
           FM_metering_xpp_valid[retained_source]) {
            for(cell=0;cell<FM_METERING_HISTORY_CELLS;++cell)
                FM_metering_xpp_rows[row][cell]=FM_metering_xpp_rows[retained_source][cell];
            FM_metering_xpp_modes[row]=FM_metering_xpp_modes[retained_source];
            FM_metering_xpp_valid[row]=1;
        } else FM_metering_xpp_valid[row]=0;
    } else if(capture.bad || capture.next!=FM_METERING_HISTORY_CELLS || capture.row!=row) {
        if(capture.reset) invalidate();
        else FM_metering_xpp_valid[row]=0;
    } else {
        FM_metering_xpp_modes[row]=(unsigned char)capture.mode;
        FM_metering_xpp_valid[row]=1;
        if(capture.reset) {
            /* Native reset initializes row0, then starts measurement at row1
             * and replicates that frame through row63. Row0 keeps the seed. */
            if(row!=1) invalidate();
            else for(i=2;i<FM_METERING_HISTORY_ROWS;++i) {
                for(cell=0;cell<FM_METERING_HISTORY_CELLS;++cell)
                    FM_metering_xpp_rows[i][cell]=FM_metering_xpp_rows[1][cell];
            }
        }
    }
    release();
}

void FM_metering_xpp_capture_stock(void);
int FM_metering_xpp_capture(unsigned int *args)
{
    const unsigned char *request;
    unsigned int result, source, base, offset;
    int retained=-1;
    struct FM_queue_tag identity;
    if(ui_mode[0]!=3 || !recording) return 0;
    if(capture.active) { __sync_fetch_and_or(&missed,1);return 0; }
    request=XPP_METERING_QUEUED_REQUEST(metering_dispatch_storage());
    if(!FM_metering_xpp_begin(request)) {
        if(ui_mode[0]==3) __sync_fetch_and_or(&missed,1);
        return 0;
    }
    if(FM_metering_xpp_take_request(XPP_METERING_QUEUED_PAYLOAD(metering_dispatch_storage()),&identity) &&
       (identity.command==(unsigned int)metering_capture_command ||
        identity.command==(unsigned int)metering_live_capture_command) &&
       FM_metering_xpp_request_current(&identity)) {
        capture.tag=identity;
        __sync_synchronize();capture.known=1;
        ++FM_metering_xpp_capture_tagged;
        FM_metering_xpp_capture_flags=identity.flags;
        FM_metering_xpp_capture_command=identity.command;
    } else {
        FM_metering_xpp_capture_flags=0;
        FM_metering_xpp_capture_command=0;
    }
    if(!XPP_METERING_REQUEST_MEASURES(request)) {
        source=(unsigned int)metering_primary_samples;
        base=(unsigned int)metering_primary_base();offset=source-base;
        /* A missing source remains distinguishable from a measured frame. */
        retained=source>=base && offset<64*512 && !(offset&511) ? (int)(offset>>9):64;
    }
    result=FM_ENTRY_ARGS_STOCK(FM_metering_xpp_capture, unsigned int (void))();
    FM_metering_xpp_complete(retained);
    args[0]=result;
    return 1;
}
FM_HOOK_ENTRY_ARGS(metering_capture_history, FM_metering_xpp_capture);

int FM_metering_xpp_primary(unsigned int normalization, unsigned int value, unsigned int offset)
{
    int result;
    unsigned int i, cell;
    if(ui_mode[0]!=3 || !owns_capture()) return metering_read_bounded_log_cell(normalization,value);
    if(capture.primary || (offset&1) || offset/2!=capture.next || offset>=512) {
        capture.bad=1;
        return metering_read_bounded_log_cell(normalization,value);
    }
    if(offset==0) {
        capture.row=metering_ring[0];
        if(capture.row>=64) { capture.bad=1;return metering_read_bounded_log_cell(normalization,value); }
        /* Stock can adjust the bias after copying the queued request. Read the
         * effective frame here, after that preamble, rather than at enqueue. */
        capture.offset=*(const short *)(metering_request+XPP_METERING_REQUEST_BIAS);
        capture.mode=metering_request[XPP_METERING_CAPTURE_PHOTOMETRY];
        FM_metering_xpp_frame_update();
        if(capture.reset) {
            short seed=(short)(*(const short *)(metering_request+XPP_METERING_REQUEST_SEED)+capture.offset);
            for(i=0;i<FM_METERING_HISTORY_ROWS;++i) {
                for(cell=0;cell<FM_METERING_HISTORY_CELLS;++cell)
                    FM_metering_xpp_rows[i][cell]=seed;
                FM_metering_xpp_modes[i]=(unsigned char)capture.mode;
                FM_metering_xpp_valid[i]=1;
            }
        }
        FM_metering_xpp_valid[capture.row]=0;
    }
    capture.cell=offset/2;capture.seen=0;capture.primary=1;
    result=metering_read_bounded_log_cell(normalization,value);
    /* The aspect-ratio crop: fold this zone toward the crop's average so the
     * ring (stock's AE input) follows the photo's frame. */
    {
        short folded=(short)result;
        FM_metering_xpp_frame_cell(&folded,capture.cell,(int)capture.offset);
        result=folded;
    }
    capture.primary=0;
    if(capture.seen!=1) capture.bad=1;
    ++capture.next;
    return result;
}
__attribute__((naked)) void FM_metering_xpp_primary_entry(void)
{
    __asm__ volatile("mov r2,r4\n b FM_metering_xpp_primary");
}
FM_HOOK_BL((unsigned int)metering_capture_history+XPP_METERING_PRIMARY_CELL_CALL,FM_metering_xpp_primary_entry);

int FM_metering_xpp_clamp(unsigned int *args)
{
    if(ui_mode[0]==3 && capture.primary && owns_capture() &&
       args[-1]==(unsigned int)metering_read_bounded_log_cell+0x2c) {
        if(capture.seen++) capture.bad=1;
        else {
            FM_metering_xpp_rows[capture.row][capture.cell]=
                (short)(*(const short *)args[0]+capture.offset);
            ++FM_metering_xpp_cells_seen;
        }
    }
    return 0;
}
FM_HOOK_ENTRY_ARGS(metering_clamp_log_cell,FM_metering_xpp_clamp);

int FM_metering_xpp_history(short output[FM_METERING_HISTORY_CELLS],
                            short weight, int shift, unsigned int *mode)
{
    struct FM_metering_history history;
    int accepted;
    if(ui_mode[0]!=3 || !recording || !reserve()) return 0;
    if(!recording) { release();return 0; }
    invalidate_missed();
    history.rows=FM_metering_xpp_rows;history.valid=FM_metering_xpp_valid;
    history.cursor=metering_ring[0];history.count=metering_ring[1];
    history.current_weight=weight;history.shift=shift;
    accepted=FM_metering_history_average(&history,output);
    if(missed) { invalidate_missed();invalidate();accepted=0; }
    if(accepted && mode) *mode=FM_metering_xpp_modes[history.cursor];
    release();
    return accepted;
}
