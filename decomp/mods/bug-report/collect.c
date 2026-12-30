#include <string.h>
#include "report.h"
#include "fm_log.h"
#include "x70_settings.h"
#include "generated/state.h"
#include "platform/osal/diagnostics_state.h"
#include "syslog.h"
#include "ui/core/debug_record_ring.h"
#include "native_state_target.h"
#include "ui/record/ui_input_settings.h"
#include "x70_spare_memory.h"
#include "link_memory.h"
extern unsigned char kernel0_task_table[],kernel1_task_table[],ui_log_buffer[];
extern unsigned int ui_log_flush_state[];
/* Held from report_collect_reserve until report_collect_release, after the
 * archive that reads these blobs is closed. */
struct report_collected {
    report_state_t state;
    struct FM_LogRecord records[FM_LOG_CAPACITY];
    char *json_scratch;
    unsigned int json_scratch_size, state_json_size, state_json_loaded;
};
X70_SHARED static struct report_collected *collected;
_Static_assert(sizeof collected->state.settings.items/sizeof collected->state.settings.items[0]==X70_SETTINGS_MAX_FILES,"state.schema.json settings maxItems");
int report_collect_reserve(void)
{
    if(collected)return -16;
    /* Stock lends it while the report runs, like the archive (report.c). */
    collected=x70_spare_memory_borrow_stock(sizeof *collected,8);
    return collected?0:-12;
}
void report_collect_release(void)
{
    if(collected)x70_spare_memory_return_stock(collected);
    collected=0;
}
static void copy_string(char *out,const char *in,unsigned int capacity)
{
    unsigned int i=0;
    while(i+1<capacity&&report_ram(in+i,1)&&in[i]){out[i]=in[i];i++;}out[i]=0;
}
static void blob(const char *name,const void *data,unsigned int size)
{
    report_add(name,report_ram(data,size)?data:0,size);
}
static int encode_state_json(void)
{
    if(!collected->json_scratch||collected->json_scratch_size<REPORT_JSON)return -1;
    return json_write_report_state(&collected->state,collected->json_scratch,
                                   (int)collected->json_scratch_size);
}

static unsigned int read_state_json(unsigned int offset,const void **out)
{
    unsigned int remaining;
    int length;
    if(!offset){
        collected->state_json_loaded=0;
        length=encode_state_json();
        if(length<0||(unsigned int)length!=collected->state_json_size)return 0;
        collected->state_json_loaded=1;
    }
    if(!collected->state_json_loaded||offset>=collected->state_json_size)return 0;
    *out=collected->json_scratch+offset;
    remaining=collected->state_json_size-offset;
    return remaining>16384?16384:remaining;
}

static void collect_settings(void *context,const struct FM_NativeSettingsDiagnostic *settings)
{
    report_state_t *state=context;
    if(state->settings.n>=sizeof state->settings.items/sizeof state->settings.items[0])return;
    report_state_settings_item_t *item=&state->settings.items[state->settings.n++];
    copy_string(item->filename,settings->document,sizeof item->filename);
    copy_string(item->section,settings->path,sizeof item->section);
    report_hex(item->requested,(unsigned int)settings->requested);
    report_hex(item->completed,(unsigned int)settings->completed);
    report_hex(item->failed,(unsigned int)settings->failed);
    item->status=settings->status;item->error=settings->error;
}

static void collect_state(void)
{
    unsigned int i,depth;int length;
    struct FM_LogState *log=FM_Log_state;
    unsigned int contexts=FM_Log_capabilities()->contexts;
    report_state_t *const state=&collected->state;
    json_defaults_report_state(state);state->shortcut_enabled=report_enabled;
    state->ui_mode=FUJIMOD_NATIVE_MODE();state->ui_state=FUJIMOD_NATIVE_PENDING_MODE();
    report_hex(state->log_cutoff,report_cutoff);
    FM_NativeSettingsVisit(collect_settings,state);
    for(i=0;i<contexts&&state->active_callbacks.n<64;i++){
        struct FM_LogScope *scope=FM_Log_activeSlot(log,i);
        for(depth=0;depth<8&&state->active_callbacks.n<64&&report_ram(scope,sizeof *scope);depth++){
            struct FM_LogScope snapshot=*scope;
            report_state_active_callbacks_item_t *item=&state->active_callbacks.items[state->active_callbacks.n++];
            item->context=snapshot.context;item->kind=snapshot.kind;item->input=snapshot.input;
            report_hex(item->owner,snapshot.owner);report_hex(item->callback,snapshot.callback);report_hex(item->invocation,snapshot.invocation);
            if(snapshot.previous==scope)break;scope=snapshot.previous;
        }
    }
    length=encode_state_json();
    if(length<0){
        collected->state_json_size=0;
        report_add("state.json",0,1);
    }else{
        collected->state_json_size=(unsigned int)length;
        report_add_reader("state.json",collected->state_json_size,read_state_json);
    }
}
/* lib/menu's redraws after a menu screen change (overlay.c settle): renders
 * composed before the change settled, and redraws posted. */
extern const unsigned int x70_menu_settle_counters[2] __attribute__((weak));

void report_collect(char *json_scratch,unsigned int json_scratch_size)
{
    unsigned int size;
    collected->json_scratch=json_scratch;
    collected->json_scratch_size=json_scratch_size;
    collected->state_json_size=0;
    collected->state_json_loaded=0;
    report_collect_recent(collected->records,FM_LOG_CAPACITY);
    collect_state();
    blob("tasks-core0.bin",kernel0_task_table,120*0x38);blob("tasks-core1.bin",kernel1_task_table,120*0x38);
    blob("ui-settings.bin",&ui_input_settings,sizeof ui_input_settings);
    blob("logs/text-control.bin",(const void *)&s4_debug_record_ring,sizeof s4_debug_record_ring);
    blob("logs/text-ring.bin",s4_debug_record_ring.buffer,0x7d000);
    size=ui_log_flush_state[0];blob("logs/ui.bin",ui_log_buffer,size<=0x40000?size:0x40000);
    {struct diagnostic_trace *trace=diagnostic_trace_storage.trace;
     size=report_ram(trace,sizeof *trace)&&trace->count<=32768?sizeof *trace+trace->count*sizeof(struct diagnostic_trace_entry):0;
     blob("logs/performance.bin",size?trace:0,size?size:1);}
    blob("logs/kernel0.bin",&g_syslog_core0,sizeof g_syslog_core0);
    blob("logs/kernel1.bin",&g_syslog_core1,sizeof g_syslog_core1);
    blob("logs/diagnostics.bin",&diagnostic_state,sizeof diagnostic_state);
    if(x70_menu_settle_counters)blob("menu-settle.bin",x70_menu_settle_counters,2*sizeof(unsigned int));
}
