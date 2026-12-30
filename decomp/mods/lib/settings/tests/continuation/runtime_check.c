/* Real native document/ticket progression with explicit SD card and codec
 * substitutes. JSON syntax has its own checks; this check controls exactly
 * when decoding, native completion and owner work are allowed to run. */
#include <assert.h>
#include <string.h>
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_cardio.h"
#include "fm_cardio_folder.h"
#include "fm_cardio_pace.h"
#include "fm_cardio.h"
#include "fm_cardio_pace.h"
#include "../../include/target/fm_settings_schedule.h"
#include "target/fm_critical_provider.h"

volatile unsigned char ui_mode=3,ui_capture_state,ui_capture_block,raw_backup_flag,menu_open;
static struct FM_CardioJob *active;
static unsigned int epoch=1,reads,writes,decodes,saved_events;
static FM_CardioMedium medium=1;

/* One core, no interrupts: lib/critical-sections runs over this mask. */
FM_CriticalToken FM_CriticalProvider_mask(void) { return 0; }
void FM_CriticalProvider_restore(FM_CriticalToken token) { (void)token; }
unsigned int FM_CriticalProvider_coreCount(void) { return 1; }
int x70_settings_schedule(void) { return 0; }
int FM_CardioPace_register(struct FM_CardioPacer *pacer) { (void)pacer;return 0; }
int FM_Cardio_ready(void) { return medium!=0; }
int FM_Cardio_busy(void) { return active!=0; }
int FM_Cardio_transferPending(void) { return 0; }
unsigned int FM_Cardio_mediaEpoch(void) { return epoch; }
unsigned int FM_Cardio_mediaEpochSeen(void) { return epoch; }
FM_CardioMedium FM_CardioCurrentMedium(void) { return medium; }
enum FM_CardioMediumStatus FM_CardioCheckMedium(FM_CardioMedium expected)
{
    if(!medium||!expected)return FM_CARDIO_NO_MEDIUM;
    return medium==expected?FM_CARDIO_MEDIUM_OK:FM_CARDIO_STALE_MEDIUM;
}
void FM_Cardio_watchFolder(struct FM_CardioFolder *folder,void (*read_again)(struct FM_CardioFolder *))
{ assert(read_again&&!strcmp(folder->folder,"FUJIMOD")&&!strcmp(folder->pattern,"SETTINGS.JSN")); }
static int start(struct FM_CardioJob *job,int operation,const char *folder,
                 const char *name,char *buffer,int length)
{
    assert(!active);
    memset(job,0,sizeof *job);
    job->op=operation;job->buffer=buffer;job->size=job->length=length;
    strcpy(job->folder,folder);strcpy(job->name,name);
    job->state=FM_CARDIO_BUSY;active=job;
    return 0;
}
int FM_Cardio_read(struct FM_CardioJob *job,const char *folder,const char *name,char *buffer,int size)
{ ++reads;return start(job,FM_CARDIO_READ,folder,name,buffer,size); }
int FM_Cardio_write(struct FM_CardioJob *job,FM_CardioMedium owner,const char *folder,const char *name,char *buffer,int length)
{ assert(owner==medium);++writes;return start(job,FM_CARDIO_WRITE,folder,name,buffer,length); }
/* lib/settings saves in place: one write at offset 0 per save. */
int FM_Cardio_replace(struct FM_CardioJob *job,FM_CardioMedium owner,const char *folder,const char *name,char *buffer,int length,
                      const char *previous,int previous_length)
{ (void)previous;(void)previous_length;assert(owner==medium);++writes;return start(job,FM_CARDIO_WRITE_AT,folder,name,buffer,length); }
static void complete(int failure)
{
    assert(active);
    if(!failure&&active->op==FM_CARDIO_READ){
        strcpy(active->buffer,"{}");active->length=2;
    }
    active->status=failure;active->state=failure?FM_CARDIO_FAILED:FM_CARDIO_DONE;
    active=0;
}

/* A document with no stored sections: the owner decodes its defaults. */
int x70_json_section(const char *text,int length,const char *path,int *start,int *size)
{
    (void)text;
    *start=0;*size=length;
    return !path[0];
}
int x70_json_members(const char *text,int length,const char *path,int path_length,
                      int (*visit)(void *,const char *,int,int),void *context)
{
    (void)text;(void)length;(void)path;(void)path_length;(void)visit;(void)context;return 0;
}
void x70_json_error_copy(char *key,int *offset) { key[0]=0;*offset=0; }
static int decode(const char *text,int length)
{ assert(length==2&&!memcmp(text,"{}",2));++decodes;return 0; }
/* lib/settings skips a save whose text is unchanged: each request below saves a new revision. */
static unsigned int revision;
static int encode(struct x70_json_writer *writer)
{ char text[]="{\"r\":0}";text[5]=(char)('0'+revision%10u);x70_json_text(writer,text);return 0; }
static void changed(const struct FM_SettingsChanged *event) { (void)event; }
static void saved(const struct FM_SettingsSaved *event) { (void)event;++saved_events; }
static void read_done(void) {}
FM_ON(FM_SettingsChanged,changed);
FM_ON(FM_SettingsSaved,saved);
FM_ON(FM_SettingsRead,read_done);

static void completion_storm(void)
{
    int ticks=x70_settings_runtime.ticks;
    for(unsigned int i=0;i<100;++i)FM_NativeSettingsContinue();
    assert(x70_settings_runtime.ticks==ticks);
}
int main(void)
{
    char buffer[128];
    struct x70_settings_file file={.section="test",.filename="SETTINGS.JSN",
        .decode=decode,.encode=encode,.buffer=buffer,.buffer_size=sizeof buffer};
    struct FM_NativeSettingsTicket first={0},second={0},stale={0};
    struct FM_CardioJob unrelated={0};
    assert(!x70_settings_register(&file,300));
    x70_settings_boot_done();
    assert(x70_settings_runtime.running&&!FM_NativeSettingsOwnsJob(0));
    assert(!FM_NativeSettingsOwnsJob(&unrelated));
    x70_settings_run();
    assert(reads==1&&active&&FM_NativeSettingsOwnsJob(active));
    complete(-5);FM_NativeSettingsContinue();
    assert(x70_settings_load_status(&file)==-5);
    completion_storm();assert(reads==1&&!active&&!decodes);
    x70_settings_run();
    completion_storm();assert(reads==1&&!active);
    x70_settings_run();assert(reads==2&&active);
    complete(0);
    ui_capture_state=1;completion_storm();assert(!decodes);
    ui_capture_state=0;menu_open=1;completion_storm();assert(!decodes);
    menu_open=0;ui_mode=4;completion_storm();assert(!decodes);
    ui_mode=3;FM_NativeSettingsContinue();
    assert(decodes==1&&x70_settings_loaded(&file));

    ++revision;FM_NativeSettingsRequestSave(&file,&first);
    completion_storm();assert(!writes&&!active);
    x70_settings_run();assert(writes==1&&active);
    ++revision;FM_NativeSettingsRequestSave(&file,&second);
    complete(0);FM_NativeSettingsContinue();
    assert(FM_NativeSettingsAskTicket(&first).state==FM_SETTINGS_SAVE_SAVED);
    assert(FM_NativeSettingsAskTicket(&second).state==FM_SETTINGS_SAVE_PENDING);
    completion_storm();assert(writes==1&&!active);
    x70_settings_run();assert(writes==2&&active);
    complete(0);FM_NativeSettingsContinue();
    assert(FM_NativeSettingsAskTicket(&second).state==FM_SETTINGS_SAVE_SAVED);
    assert(saved_events==2);

    ++revision;FM_NativeSettingsRequestSave(&file,&stale);
    x70_settings_run();assert(writes==3&&active);
    ++epoch;++medium;
    complete(0);FM_NativeSettingsContinue();
    assert(FM_NativeSettingsAskTicket(&stale).failure==FM_SETTINGS_STALE_MEDIUM);
    completion_storm();assert(writes==3&&reads==2&&!active);
    FM_NativeSettingsReleaseTicket(&first);
    FM_NativeSettingsReleaseTicket(&second);
    FM_NativeSettingsReleaseTicket(&stale);
    return 0;
}
