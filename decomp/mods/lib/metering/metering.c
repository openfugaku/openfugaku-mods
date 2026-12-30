#include "api.h"
#include "FM_metering_state.h"
#include "x70mod.h"
#include "x70_metering_record.h"
#include "fm_capture_crop.h"
#include "fm_exposure_frame.h"
#include "fm_event.h"
#include "gen/metering_target.generated.h"
#include "control/scene/scene_pipeline.h"
#include "settings/profile_tables.h"

extern void *interface_fill_memory(void *destination, unsigned int value, unsigned int bytes);

#define RECORD_CAPACITY 64
struct highlight_record { const void *record; unsigned int flag; };
struct highlight_record highlight_records[RECORD_CAPACITY] X70_SHARED;
unsigned int highlight_record_count X70_SHARED;
unsigned int highlight_record_overflow X70_SHARED;
unsigned int highlight_primary_trace[6] X70_SHARED;
unsigned int highlight_snapshot_trace[4] X70_SHARED;
struct highlight_meter_observation highlight_meter_observation X70_SHARED;
volatile unsigned int highlight_session_enabled X70_SHARED;
volatile unsigned int highlight_session_ae_publishes X70_SHARED;
struct highlight_session_record highlight_session_record X70_SHARED;
volatile unsigned int highlight_fast_snapshot_enabled X70_SHARED;
struct highlight_fast_snapshot highlight_fast_snapshot X70_SHARED;
unsigned int ui_setting_current_value(unsigned int);
void system_get_properties17_18(unsigned short *,unsigned short *);
/* Stock locations the fast snapshot reads; each target's own source.
 * A target without them never publishes a snapshot, so readers see none. */
extern const unsigned int metering_stock_snapshot_available;
void metering_stock_snapshot(struct highlight_fast_snapshot *snapshot);

static void fast_snapshot(void)
{
    unsigned int seq=(highlight_fast_snapshot.begin+2)&~1U,i;
    unsigned short directory=0,file=0;
    static const unsigned int keys[8]={0x280,0x1a4,0x190,0x1d9,0x2c7,0x2d0,0x173,0x1d2};
    if (!metering_stock_snapshot_available) return;
    /* Mark both ends before replacing payload. A reader can have consumed
     * the old begin before this writer starts; the old even tail must not
     * let that reader accept a partly replaced payload. */
    highlight_fast_snapshot.end=seq|1;
    highlight_fast_snapshot.begin=seq|1;
    __asm__ volatile("dmb" ::: "memory");
    highlight_fast_snapshot.publishes=highlight_session_ae_publishes;
    interface_copy_memory(&highlight_fast_snapshot.meter,&highlight_session_record,sizeof(highlight_session_record));
    interface_copy_memory(&highlight_fast_snapshot.observation,&highlight_meter_observation,sizeof(highlight_meter_observation));
    metering_stock_snapshot(&highlight_fast_snapshot);
    for(i=0;i<8;++i) highlight_fast_snapshot.codes[i]=ui_setting_current_value(keys[i]);
    system_get_properties17_18(&directory,&file);
    highlight_fast_snapshot.directory=directory;highlight_fast_snapshot.file=file;
    __asm__ volatile("dmb" ::: "memory");
    highlight_fast_snapshot.end=seq;
    highlight_fast_snapshot.begin=seq;
}

unsigned int highlight_record_flag(const void *record)
{
    unsigned int i;
    record=(const void *)((unsigned int)record&~METERING_UNCACHED_ALIAS);
    if (highlight_record_overflow) return 0;
    for (i=0; i<highlight_record_count; ++i)
        if (highlight_records[i].record==record) return highlight_records[i].flag;
    return 0;
}

static void record_flag(const void *record, unsigned int flag)
{
    unsigned int i;
    record=(const void *)((unsigned int)record&~METERING_UNCACHED_ALIAS);
    for (i=0; i<highlight_record_count; ++i) if (highlight_records[i].record==record) {
        highlight_records[i].flag=flag;
        return;
    }
    /* Ordinary stock profiles need no entry. */
    if (!flag || highlight_record_overflow) return;
    if (highlight_record_count==RECORD_CAPACITY) { highlight_record_overflow=1; return; }
    highlight_records[highlight_record_count].record=record;
    highlight_records[highlight_record_count].flag=flag;
    ++highlight_record_count;
}

/* Preserve the stock factory override, including unrecognized cfg values.
 * Only the UI enum 3 is newly normalized. No stock resource consumer sees 3. */
int conversion_override_from_configuration(int value)
{
    int cfg=read_cfgdata_byte(0x6000);
    if (cfg==1) return 2;
    if (cfg==2) return 0;
    if (cfg==3) return 1;
    return value==3 || value==4 ? 0 : value;
}
FM_OVERRIDE(conversion_override_from_configuration);

int highlight_snapshot_photometry(int value, void *record)
{
    struct profile_resource_record *header=record;
    int cfg=read_cfgdata_byte(0x6000);
    ++highlight_snapshot_trace[0];highlight_snapshot_trace[1]=(unsigned int)record;
    highlight_snapshot_trace[2]=value;highlight_snapshot_trace[3]=cfg;
    unsigned int flag=(cfg<1 || cfg>3) && (value==3 || value==4) ? value-2 : 0;
    if (flag!=highlight_record_flag(record))
        header->fields98|=0x20000ULL; /* Multi -> Highlight still publishes. */
    record_flag(record,flag);
    if (cfg==1) return 2;
    if (cfg==2) return 0;
    if (cfg==3) return 1;
    return value==3 || value==4 ? 0 : value;
}

/* At both stock conversion calls r6 is the property header. Tail thunks
 * preserve the original call ABI; they are linked mod code, not RAM patches. */
__attribute__((naked)) void highlight_snapshot_thunk(void)
{
    __asm__ volatile("mov r1,r6\n b highlight_snapshot_photometry");
}
FM_HOOK_BL((unsigned int)&conversion_apply_property_snapshot+0x48c, highlight_snapshot_thunk);
FM_HOOK_BL((unsigned int)&conversion_apply_property_snapshot+0x49c, highlight_snapshot_thunk);

/* Propagate the side flag through full header copies and selected-bank
 * clones; ordinary header bytes and all stock dirty masks stay unchanged. */
void profile_copy_header_without_flags(struct profile_resource_record *destination, const void *source)
{
    unsigned int flag=highlight_record_flag(source);
    interface_copy_memory(destination,source,0xa8);
    destination->fields98=0;
    destination->fields_a0=0;
    record_flag(destination,flag);
}
FM_OVERRIDE(profile_copy_header_without_flags);

void highlight_copy_bank(void *destination, const void *source, unsigned int bytes)
{
    unsigned int flag=highlight_record_flag(source);
    interface_copy_memory(destination,source,bytes);
    record_flag(destination,flag);
}
FM_HOOK_BL((unsigned int)&lens_control_copy_selected_resource_bank+0x24,highlight_copy_bank);

/* REC settings cross a queue by value: the temporary conversion header's
 * address cannot identify the consumer's copy. Command 13's word +4 is
 * uninitialized/unused stock padding (012196d0 / 01223620). Serialize our
 * flag there, then restore the side-table association at its consumer. */
#define METERING_HEADER_TAG 0x484c4700U
void highlight_post_masked_header(short command,void *payload,unsigned int length)
{
    unsigned int flag=highlight_record_flag((unsigned char *)payload+8);
    ((unsigned int *)payload)[1]=METERING_HEADER_TAG|flag;
    s53c_dispatch_record_packet(command,payload,length);
}
FM_HOOK_CALL(s53c_post_record_masked_header,interface_copy_memory,1,highlight_copy_bank);
FM_HOOK_CALL(s53c_post_record_masked_header,s53c_dispatch_record_packet,1,highlight_post_masked_header);
void highlight_receive_masked_header(int handle,const void *source)
{
    unsigned int tag=((const unsigned int *)source)[-1];
    record_flag(source,(tag&~3U)==METERING_HEADER_TAG?(tag&3U):0);
    profile_apply_resource_header(handle,source);
}
FM_HOOK_BL((unsigned int)&s53c_complete_sibling_parameter_request+0x28,highlight_receive_masked_header);
FM_HOOK_BL((unsigned int)&s53c_apply_record_saved_resource+0x5c,highlight_receive_masked_header);
/* Full command 0 has a functional word +4; use its unused trailing word
 * +0xbc instead. Its primary consumer copies the entire saved header. */
void highlight_post_full_header(short command,void *payload,unsigned int length)
{
    unsigned int flag=highlight_record_flag((unsigned char *)payload+8);
    *(unsigned int *)((unsigned char *)payload+0xbc)=METERING_HEADER_TAG|flag;
    s53c_dispatch_record_packet(command,payload,length);
}
FM_HOOK_BL((unsigned int)&s53c_post_record_header_configuration+0x28,highlight_copy_bank);
FM_HOOK_CALL(s53c_post_record_header_configuration,s53c_dispatch_record_packet,1,highlight_post_full_header);
void highlight_receive_full_header(int handle,const void *source)
{
    unsigned int tag=*(const unsigned int *)((const unsigned char *)source+0xb4);
    record_flag(source,(tag&~3U)==METERING_HEADER_TAG?(tag&3U):0);
    profile_copy_resource_record(handle,source);
}
FM_HOOK_BL((unsigned int)&s53c_apply_record_saved_resource+0x24,highlight_receive_full_header);

void highlight_apply_byte56(int handle, int value, const void *source)
{
    int index;
    if (profile_can_write_field(handle,0)==0) return;
    index=lens_control_get_multi_resource_bank(handle);
    record_flag(&profile_resource_records[index],highlight_record_flag(source));
    profile_header_set_byte56(&profile_resource_records[index],value==3 || value==4 ? 0 : value);
}
__attribute__((naked)) void highlight_apply_byte56_thunk(void)
{
    __asm__ volatile("mov r2,r5\n b highlight_apply_byte56");
}
FM_HOOK_BL((unsigned int)&profile_apply_resource_header+0x58c,highlight_apply_byte56_thunk);

__attribute__((section(".text.x70mod_runtime")))
unsigned int highlight_session_trace(unsigned int enable)
{
    highlight_session_enabled=enable==1;
    return 0;
}

/* Normal REC AE uses the calculation queue (3d00/3d01), not the isolated
 * 3c01 scene evaluator. All stock calculations still execute. */
#include "control/af/contrast/sample/processor_state.h"
struct s54u_auxiliary_profile_snapshot;
union s54u_primary_curve_workspace;
struct s54u_auxiliary_profile;
void s54u_build_default_profile_adjustment(int,int,const struct s54u_auxiliary_profile_snapshot *,
    const union s54u_primary_curve_workspace *,void *,struct s54u_auxiliary_profile *);
extern void s54u_forward_default_profile_adjustment(void);

void adjustment_process_profile_history(void);
int adjustment_read_bounded_profile_level(unsigned int,int);
void adjustment_clamp_profile_offset(short *);
extern void calculation_callback_anchor(void) __asm__("adjustment_process_profile_history_callback");
extern void history_callback_anchor(void) __asm__("adjustment_capture_weighted_history_callback");

/* The handle's own profile record when its field may be read, or the selected one. */
static int FM_Metering_profileRecord(int handle)
{
    return profile_can_read_field(handle, 0) ? lens_control_get_multi_resource_bank(handle) :
        lens_control_get_selected_resource_bank();
}

/* The REC 3d00 snapshot does not use the default 3c01 input builder.
 * Carry its header's side flag in the queued selection word, then remove
 * it while stock interprets that word. The calculation task serializes
 * 3d00 history completion and 3d01 consumption of that retained history. */
/* The AE calculation task's own state. Its hooks run on core 1 (recorded
 * with FM_CORE1_CODE below) and nothing else touches it: whole cache lines,
 * so core 1's copy of a line never overwrites another core's storage.
 * highlight_history_primary_thunk reads capture_enabled as the first word. */
static struct metering_calculation {
    unsigned int capture_enabled;
    unsigned int history_mode;
    unsigned int capture_cell,capture_active,capture_mode;
    unsigned int live_mode,live_report_seen;
    struct s54u_scene_report *live_report;
    unsigned int framed,frame_reference_valid,frame_weight;
    int frame_reference;
    long long frame_sum;
    struct FM_crop_rectangle frame_crop;
    unsigned short frame_column[16],frame_row[16];
    short live_grid[256];
} calculation FM_CROSS_CORE;
FM_CORE1_PRIVATE(calculation);
unsigned int highlight_primary_selection(int handle)
{
    unsigned int value=profile_get_resource_byte56(handle);
    int index=FM_Metering_profileRecord(handle);
    const void *header=&profile_resource_records[index];
    unsigned int flag=highlight_record_flag(header);
    ++highlight_primary_trace[0];highlight_primary_trace[1]=handle;
    highlight_primary_trace[2]=(unsigned int)header;
    highlight_primary_trace[3]=value;highlight_primary_trace[4]=flag;
    if(value==0 && flag)
        value|=flag<<8;
    highlight_primary_trace[5]=value;
    return value;
}
FM_HOOK_BL((unsigned int)&s54u_refresh_primary_profile_snapshot+0x44,highlight_primary_selection);

#define HISTORY_ROWS 64
static short raw_history[HISTORY_ROWS][256] X70_SHARED;
static unsigned char raw_valid[HISTORY_ROWS] X70_SHARED;
static unsigned char selected_modes[HISTORY_ROWS] X70_SHARED;
struct AdjustmentExternalBuffer;
struct AdjustmentExternalBuffer *adjustment_external_buffer_address(void);

/* The native disabled-capture branch advances the ring and copies the
 * pointed primary plane, without advancing primary_samples. Its source can
 * therefore differ from the previous cursor after several skipped frames.
 * Mirror that plane's raw row and provenance, not the new request's offset. */
static void mirror_retained_history(void)
{
    unsigned int base=(unsigned int)adjustment_external_buffer_address();
    unsigned int pointer=(unsigned int)FM_metering_primarySamples();
    unsigned int destination=FM_metering_historyCursor()&63,offset=pointer-base;
    unsigned int valid=0,source=0;
    unsigned char tag=0;
    if(pointer>=base && offset<HISTORY_ROWS*512 && !(offset&511)) {
        source=offset>>9;
        valid=raw_valid[source];
        tag=selected_modes[source];
    }
    raw_valid[destination]=0;
    selected_modes[destination]=0;
    if(valid) {
        interface_copy_memory(raw_history[destination],raw_history[source],512);
        selected_modes[destination]=tag;
        raw_valid[destination]=1;
    }
}

/* The photo's aspect-ratio crop inside the 16x16 grid. Stock already places
 * the grid on the digital teleconverter's window (its statistics window
 * follows the zoom), so the grid spans the 3:2 picture before the aspect
 * crop: the zoom is left out here, and the crop is taken in a 3:2 frame of
 * any size (FRAME_WIDTH x FRAME_HEIGHT). Each zone keeps its share
 * inside the crop at full weight; the rest of its difference from the
 * crop's average is cut to FRAME_OUTSIDE_Q8/256, so light outside the photo
 * barely moves exposure while no zone is discarded. Every photometry mode
 * reads the zones through the per-cell hook below, so all of them follow the
 * crop. The crop's average comes from the previous job's unchanged zones. */
#define FRAME_WIDTH 4896u
#define FRAME_HEIGHT 3264u
#define FRAME_OUTSIDE_Q8 26
void FM_capture_crop_current(struct FM_capture_crop *capture) __attribute__((weak));

static void frame_update(void)
{
    struct FM_capture_crop capture;
    struct FM_crop_rectangle crop;
    unsigned int i;
    if(!&FM_capture_crop_current) return;
    FM_capture_crop_current(&capture);
    capture.zoom_numerator=capture.zoom_denominator=1;
    if(!FM_capture_crop_bounds(&capture,FRAME_WIDTH,FRAME_HEIGHT,&crop)) {
        calculation.framed=0;calculation.frame_reference_valid=0;
        return;
    }
    if(calculation.framed && crop.left==calculation.frame_crop.left && crop.top==calculation.frame_crop.top &&
       crop.right==calculation.frame_crop.right && crop.bottom==calculation.frame_crop.bottom) return;
    for(i=0;i<16;++i) {
        calculation.frame_column[i]=(unsigned short)FM_exposure_frame_share(i*FRAME_WIDTH/16,(i+1)*FRAME_WIDTH/16,crop.left,crop.right);
        calculation.frame_row[i]=(unsigned short)FM_exposure_frame_share(i*FRAME_HEIGHT/16,(i+1)*FRAME_HEIGHT/16,crop.top,crop.bottom);
    }
    calculation.frame_crop=crop;
    calculation.frame_reference_valid=0;
    calculation.framed=1;
}

/* Fold one zone toward the crop's average by its share outside the crop.
 * value is in the job's frame; offset converts to the retained raw frame. */
static void frame_cell(short *value,unsigned int cell,int offset)
{
    unsigned int share=calculation.frame_column[cell&15]*calculation.frame_row[cell>>4]>>8;
    if(cell==0) {calculation.frame_sum=0;calculation.frame_weight=0;}
    calculation.frame_sum+=(long long)share*(*value+offset);
    calculation.frame_weight+=share;
    if(share<256 && calculation.frame_reference_valid) {
        int reference=calculation.frame_reference-offset;
        int keep=(int)share+(int)((256u-share)*FRAME_OUTSIDE_Q8>>8);
        *value=(short)(reference+keep*(*value-reference)/256);
    }
    if(cell==255 && calculation.frame_weight) {
        calculation.frame_reference=(int)(calculation.frame_sum/calculation.frame_weight);
        calculation.frame_reference_valid=1;
    }
}

void highlight_capture_history(void)
{
    unsigned char *message=(void *)s54u_get_mode_dispatch_storage();
    union HistoryCaptureRequest *request=(void *)(message+0xc);
    unsigned int mode=request->selection_mode|metering_selection_flags();
    /* Decide once per serialized 3d00 job, never in the per-cell hooks.
     * A skipped job makes retained raw rows stale even if the ring cursor
     * later wraps back to the same slot. Refill before admitting a policy. */
    unsigned int enabled;
    frame_update();
    enabled=highlight_session_enabled || metering_needs_grid(mode) || calculation.framed;
    if(!enabled && calculation.capture_enabled)
        interface_fill_memory(raw_valid,0,sizeof(raw_valid));
    calculation.capture_enabled=enabled;
    calculation.capture_mode=mode;
    request->selection_mode=mode&~METERING_JOB_FLAGS;
    int retained=request->enabled!=1;
    adjustment_capture_weighted_history();
    if(enabled && retained) mirror_retained_history();
    request->selection_mode=mode;
    calculation.history_mode=mode&METERING_JOB_FLAGS;
}
FM_HOOK_BL((unsigned int)&history_callback_anchor+8,highlight_capture_history);
FM_CORE1_CODE(highlight_capture_history);
/* frame_update emits FM_CaptureFormatsQuery here, on core 1. The build follows the subscriber range the emitter
 * passes, so every handler of the event is checked as core-1 code. */
FM_CORE1_DISPATCH(FM_Event_dispatch);

/* Zero in an older retained packet inherits the completed 3d00 selection.
 * A newly built Multi packet must instead keep its own selection, even if
 * a previous HIGHLIGHT history job is still the most recently completed. */
#define METERING_EXPLICIT_MULTI_JOB_FLAG 0x400U

void highlight_build_default_profile(int handle,int alternate,
    const struct s54u_auxiliary_profile_snapshot *snapshot,
    const union s54u_primary_curve_workspace *curve,
    void *output,struct s54u_auxiliary_profile *auxiliary)
{
    s54u_build_default_profile_adjustment(handle,alternate,snapshot,curve,output,auxiliary);
    int index=FM_Metering_profileRecord(handle);
    if(*(unsigned int *)output==0) {
        unsigned int flag=highlight_record_flag(&profile_resource_records[index]);
        *(unsigned int *)output=flag?flag<<8:METERING_EXPLICIT_MULTI_JOB_FLAG;
    }
}
FM_HOOK_BL((unsigned int)&s54u_forward_default_profile_adjustment+0x2c,highlight_build_default_profile);
FM_HOOK_CALL(s54_initialize_hardware_profile_snapshot,s54u_build_default_profile_adjustment,1,highlight_build_default_profile);

/* The first plane's native bounded-level call has r6 = cell byte offset.
 * Observe the logarithm at the inner clamp, before both stock clamps. */
void highlight_history_clamp(short *value)
{
    if(calculation.capture_active) {
        union HistoryCaptureRequest *request=history_request_address();
        unsigned int row=FM_metering_historyCursor()&63,cell=calculation.capture_cell>>1,i;
        if(calculation.framed && cell<256) frame_cell(value,cell,(unsigned short)request->source_offset);
        if(cell==0) {
            raw_valid[row]=0;
            selected_modes[row]=0;
            if(request->reset==1) for(i=0;i<HISTORY_ROWS;++i) raw_valid[i]=0;
        }
        if(cell<256) raw_history[row][cell]=(short)(*value+(unsigned short)request->source_offset);
        if(cell==255) {
            raw_valid[row]=1;
            if(request->reset==1) for(i=0;i<HISTORY_ROWS;++i) {
                interface_copy_memory(raw_history[i],raw_history[row],512);
                raw_valid[i]=1;
            }
        }
    }
    adjustment_clamp_profile_offset(value);
}
FM_HOOK_BL((unsigned int)&adjustment_read_bounded_profile_level+0x34,highlight_history_clamp);
FM_CORE1_CODE(highlight_history_clamp);
int highlight_history_primary(unsigned int normalization,int value,unsigned int byte_offset)
{
    calculation.capture_cell=byte_offset;calculation.capture_active=1;
    int result=adjustment_read_bounded_profile_level(normalization,value);
    calculation.capture_active=0;
    return result;
}
__attribute__((naked)) void highlight_history_primary_thunk(void)
{
    __asm__ volatile("ldr ip,=calculation\n ldr ip,[ip]\n cmp ip,#0\n"
                     "beq adjustment_read_bounded_profile_level\n"
                     "mov r2,r6\n b highlight_history_primary");
}
FM_HOOK_CALL(adjustment_capture_weighted_history,adjustment_read_bounded_profile_level,1,highlight_history_primary_thunk);
FM_CORE1_CODE(highlight_history_primary_thunk);

int highlight_select_history(int stock)
{
    unsigned int row=FM_metering_historyCursor()&63,i;
    struct metering_result replacement;
    union HistoryCaptureRequest *request=history_request_address();
    unsigned char tag=1+((calculation.capture_mode&METERING_JOB_FLAGS)>>8);
    selected_modes[row]=0;
    if(request->reset==1) interface_fill_memory(selected_modes,0,sizeof(selected_modes));
    if(!highlight_record_overflow && metering_needs_grid(calculation.capture_mode) && raw_valid[row]) {
        struct metering_sample sample={raw_history[row],(short)request->source_offset,
            peripheral_configuration_read_threshold(2),(short)stock,calculation.capture_mode,
            METERING_SAMPLE_CAPTURE,request->reset==1,0};
        if(metering_evaluate(&sample,&replacement)) {
            request->selection_mode=1;
            selected_modes[row]=tag;
            if(request->reset==1) for(i=0;i<HISTORY_ROWS;++i) selected_modes[i]=tag;
            return replacement.value;
        }
    }
    return stock;
}
/* r4 is the stock selected mean, before both the history and exposure
 * normalization use it. Preserve the register context around the C policy.
 * The stock instruction at the site builds the processor workspace address;
 * re-executing its MOVW from the symbol's resolved low half keeps the same
 * value on every body, and the BL's link register resumes after it. */
__attribute__((naked)) void highlight_select_history_thunk(void)
{
    __asm__ volatile("push {r0-r3,ip,lr}\n mov r0,r4\n bl highlight_select_history\n"
        "mov r4,r0\n pop {r0-r3,ip,lr}\n movw r3, #:lower16:processor_runtime\n"
        "bx lr");
}
FM_HOOK_INSN_CALL(adjustment_capture_weighted_history,processor_runtime,
    highlight_select_history_thunk);
FM_CORE1_CODE(highlight_select_history_thunk);

/* The time-averaged grid stock meters by, before stock clips each frame: the
 * same weights over the unclipped rows. The current row counts once as
 * itself and again with the history. A row that was not recorded refuses the
 * whole grid. */
static int history_grid(const union ProcessorRequest *request,int shift)
{
    unsigned int count=FM_metering_historyCount(),current=FM_metering_historyCursor()&63,i,cell;
    short weight=*(short *)(request->bytes+0x3a);
    int divisor=weight+(int)count;
    if(count>64 || divisor<=0 || !raw_valid[current]) return 0;
    for(i=0;i<count;++i) if(!raw_valid[(current-i)&63]) return 0;
    for(cell=0;cell<256;++cell) {
        int sum=weight*raw_history[current][cell];
        for(i=0;i<count;++i) sum+=raw_history[(current-i)&63][cell];
        calculation.live_grid[cell]=(short)(sum/divisor+shift);
    }
    return 1;
}

int highlight_history_grid(struct s54u_scene_job *job)
{
    if(!job->luma) return 0;
    return history_grid(processor_request_address(),
        (short)job->luma[0]-(short)FM_metering_primaryAverage());
}

void s54u_adjust_scene_report(struct s54u_scene_job *,struct s54u_scene_input *,struct s54u_scene_report *);
/* Registered on CPU0, read by the calculation task on core 1. */
static int (*report_filter)(int value) X70_SHARED;
int metering_register_report_filter(int (*filter)(int value))
{
    if(!filter || (report_filter && report_filter!=filter)) return 0;
    report_filter=filter;
    return 1;
}

/* Stock keeps +0x18, +0x1a and the chosen feature equal; +0x1a reaches the
 * exposure banks as the profile output offset. The unchosen feature field
 * keeps its stock value. */
static void publish_report(struct s54u_scene_job *job,struct s54u_scene_report *report,int value)
{
    report->primary=value;report->primary_copy=value;
    report->alternate_first=value;report->alternate_second=value;
    if(job->special_enabled) report->feature_secondary=value;
    else report->feature_primary=value;
    report->selected_mean=value;report->selected_before_adjustment=value;
}
void highlight_calculation_report(struct s54u_scene_job *job,struct s54u_scene_input *input,
    struct s54u_scene_report *report)
{
    struct metering_result replacement;
    unsigned int applied=0;
    /* Incomplete history after enabling a policy or recorder uses stock. */
    int captured=(highlight_session_enabled || metering_needs_grid(calculation.live_mode)) ?
        highlight_history_grid(job) : 0;
    int stock=job->special_enabled?report->feature_secondary:report->feature_primary;
    highlight_meter_observation.applied=0;
    __asm__ volatile("dmb" ::: "memory");
    highlight_meter_observation.active=!!(calculation.live_mode&METERING_JOB_FLAGS);
    highlight_meter_observation.captured=captured;
    highlight_meter_observation.delta=0;
    struct metering_sample sample={calculation.live_grid,(short)job->baseline,0,stock,calculation.live_mode,
        METERING_SAMPLE_REPORT,0,captured?
            (short)job->luma[0]-(short)FM_metering_primaryAverage():0};
    if(!highlight_record_overflow && captured) {
        sample.origin=peripheral_configuration_read_threshold(2);
        if(metering_evaluate(&sample,&replacement)) {
            int value=replacement.value;
            highlight_meter_observation.active=1;
            interface_copy_memory(highlight_meter_observation.detail,replacement.detail,sizeof(replacement.detail));
            highlight_meter_observation.result=value;
            highlight_meter_observation.stock=stock;
            highlight_meter_observation.delta=value-stock;
            publish_report(job,report,value);
            applied=1;
        }
    }
    if(report_filter) {
        int value=applied?report->primary:stock,filtered=report_filter(value);
        if(filtered!=value) publish_report(job,report,filtered);
    }
    s54u_adjust_scene_report(job,input,report);
    __asm__ volatile("dmb" ::: "memory");
    highlight_meter_observation.applied=applied;
    calculation.live_report_seen=1;calculation.live_report=report;
    if(highlight_session_enabled) {
        highlight_session_record.captured=captured;
        highlight_session_record.baseline=(short)job->baseline;
        highlight_session_record.origin=peripheral_configuration_read_threshold(2);
        if(captured) interface_copy_memory(highlight_session_record.luma,calculation.live_grid,512);
    }
}
FM_HOOK_CALL(adjustment_process_profile_history,s54u_adjust_scene_report,1,highlight_calculation_report);
FM_CORE1_CODE(highlight_calculation_report);
FM_CORE1_DISPATCH(highlight_calculation_report);  /* report_filter: interval-timer's smooth */

void highlight_process_calculation(void)
{
    unsigned char *message=(void *)s54u_get_mode_dispatch_storage();
    union ProcessorRequest *request=*(void **)(message+0xc);
    /* Match stock adjustment_profile_has_override before reading a packet
     * that stock otherwise ignores. */
    int uses_packet=request->copy_mode==1 || request->forced==1 ||
        request->bytes[0xf6]==1 || request->bytes[0x101]==2;
    struct s54u_scene_job *job=uses_packet?(void *)request->input_packet:0;
    unsigned int packet_mode=job?job->mode:0;
    unsigned int mode=packet_mode;
    if(mode==0) mode|=calculation.history_mode;
    if(mode==METERING_EXPLICIT_MULTI_JOB_FLAG) mode=0;
    calculation.live_mode=mode;calculation.live_report_seen=0;calculation.live_report=0;
    /* byte56 is also the snapshot's +0x88 derive_level, independently of
     * the scene packet's mode. Nonzero selects the metered history mean for
     * live exposure normalization; zero uses Multi's second weighted mean
     * and cancels a changed sensor exposure with live digital gain. */
    int derive_level=request->derive_level;
    /* Selection owns the AE path. Grid availability and row acceptance are
     * data quality, not permission to switch a selected policy back to Multi.
     * Keep stock smoothing while the scalar ring fills after a mode change;
     * a missing raw row only postpones the later grid/report replacement.
     * In particular a sensor-saturated grid remains a metering measurement.
     * selected_modes records provenance for diagnostics, never routing. */
    int selected_policy=(mode&METERING_JOB_FLAGS) && metering_needs_grid(mode);
    if(selected_policy) request->derive_level=1;
    if(job && (packet_mode&(METERING_JOB_FLAGS|METERING_EXPLICIT_MULTI_JOB_FLAG)))
        job->mode=selected_policy?1:0;
    if(highlight_session_enabled) {
        highlight_session_record.sequence=(highlight_session_record.sequence+1)|1;
        __asm__ volatile("dmb" ::: "memory");
        highlight_session_record.version=2;
        highlight_session_record.mode=mode;
        highlight_session_record.captured=0;
    }
    adjustment_process_profile_history();
    request->derive_level=derive_level;
    if(job) job->mode=packet_mode;
    if(highlight_session_enabled) {
        if(calculation.live_report_seen) interface_copy_memory(highlight_session_record.report,calculation.live_report,sizeof(highlight_session_record.report));
        else interface_fill_memory(highlight_session_record.report,0,sizeof(highlight_session_record.report));
        __asm__ volatile("dmb" ::: "memory");
        if(calculation.live_report_seen) ++highlight_session_ae_publishes;
        ++highlight_session_record.sequence;
        if(calculation.live_report_seen && highlight_fast_snapshot_enabled) fast_snapshot();
    }
    calculation.live_mode=0;
}
FM_HOOK_BL((unsigned int)&calculation_callback_anchor+8,highlight_process_calculation);
FM_CORE1_CODE(highlight_process_calculation);
