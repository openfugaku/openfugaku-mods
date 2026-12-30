#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* Select the SAVE DATA owner's A7 registration before the settings header. */
#define A7_CARD_TARGET
#include "x70_lifetime.h"
#include "x70_settings.h"
#undef A7_CARD_TARGET
#include "x70_json.h"
#include "fm_cardio_pace.h"
#include "fm_cardio.h"
#include "fm_cardio_folder.h"
#include "fm_log.h"
#include "fm_critical_sections.h"
#include "../include/target/fm_settings_schedule.h"
#include "../generated/controls_dial.h"
#include "../generated/menu.generated.h"
#include "../generated/controls_function.h"
#include "../generated/controls_quick_menu.h"
#include "native_state_target.h"
#include "stock_choice_storage.h"
#include "../generated/stock_choice_limits.generated.h"
static struct FM_NativeSettingsTicket save_receipts[1024];
static unsigned int save_requests;
enum { NO_MEDIUM = -6 };
static unsigned int test_request_save(struct x70_settings_file *file)
{
    if(save_requests+1>=sizeof save_receipts/sizeof save_receipts[0])abort();
    FM_NativeSettingsRequestSave(file,&save_receipts[++save_requests]);
    return save_requests;
}
static int test_save_status(const struct x70_settings_file *file,unsigned int request)
{
    if(!request||request>save_requests||save_receipts[request].owner!=file)abort();
    const struct FM_SettingsTicketResult answer=FM_NativeSettingsAskTicket(&save_receipts[request]);
    if(answer.state==FM_SETTINGS_SAVE_PENDING)return 0;
    if(answer.state==FM_SETTINGS_SAVE_SAVED)return 1;
    if(answer.failure==FM_SETTINGS_NO_MEDIUM)return NO_MEDIUM;
    if(answer.failure==FM_SETTINGS_CAPACITY)return -28;
    if(answer.failure==FM_SETTINGS_CODEC)return -22;
    return -5;
}
/* Exercise the real SAVE DATA owner with its XPP registration declaration.
 * Its decode reads `publication` between two barriers, twice; the hook runs
 * at the barrier before the second read. */
static void save_data_barrier(void);
#define __sync_synchronize() save_data_barrier()
#define A7_CARD_TARGET
#include "../../save-data/save_data.c"
#undef A7_CARD_TARGET
#undef __sync_synchronize
static int inject_save_data_edit, save_data_barriers;
static void save_data_barrier(void)
{
    /* Deterministic task interleaving after decode published its values. */
    if (inject_save_data_edit && ++save_data_barriers == 3) {
        inject_save_data_edit = 0;
        FM_saveData_dateFoldersChanged(1);
        (void)test_request_save(&save_data_settings);
    }
    __sync_synchronize();
}
/* lib/log's host build supplies the rest of critical-sections. */
FM_CriticalToken FM_Critical_lock(FM_CriticalLock *lock)
{
    FM_CriticalToken token;
    while(!FM_Critical_tryLock(lock,&token)){}
    return token;
}
struct host_frame_policy frame_policy={3};
unsigned short ui_current_operation_status[71]={[70]=4};
volatile unsigned char ui_mode = 3, ui_capture_state, ui_capture_block, raw_backup_flag, menu_open;
/* Card files: SETTINGS.JSN, AF.JSN, MYMENU.JSN, and the .TMP copies older
 * builds left (which nothing may read, write or delete). A write in place
 * (write_at at 0) overwrites the file's first bytes and never shortens it;
 * `cut` tears the next write to `cut_file` after that many bytes (a power
 * loss: the camera stops there, the rest of the file keeps its old bytes). */
static char disk[6][8400];
static int exists[6],write_failure,writes,reads,read_failures,temp_writes,deletes,cut=-1,cut_file,stopped;
struct FM_CardioJob *volatile FM_cardioActive;
/* cardio's media epoch: one step per observed removal. */
static int sd_card_closing;
int FM_SdCardHold_active(void){return sd_card_closing;}
static int card=1,card_seen=1;static unsigned int epoch;
/* The camera sleeps, or its SD card is being compared: the medium stays. */
static int storage_closed;
int FM_Cardio_ready(void){if(card_seen&&!card)epoch++;card_seen=card;return card&&!storage_closed;}
unsigned int FM_Cardio_mediaEpoch(void){(void)FM_Cardio_ready();return epoch;}
unsigned int FM_Cardio_mediaEpochSeen(void){return epoch;}
int FM_Cardio_busy(void){return FM_cardioActive!=0;}
int FM_Cardio_transferPending(void){return 0;}
static struct FM_CardioFolder *watched;static void (*watched_again)(struct FM_CardioFolder *);
void FM_Cardio_watchFolder(struct FM_CardioFolder *folder,void (*read_again)(struct FM_CardioFolder *))
{if(!strcmp(folder->pattern,"SETTINGS.JSN")){watched=folder;watched_again=read_again;}}
FM_CardioMedium FM_CardioCurrentMedium(void){return FM_Cardio_ready()?(FM_CardioMedium)epoch+1:0;}
enum FM_CardioMediumStatus FM_CardioCheckMedium(FM_CardioMedium expected)
{
    if(!expected)return FM_CARDIO_NO_MEDIUM;
    const FM_CardioMedium current=FM_CardioCurrentMedium();
    if(expected!=(FM_CardioMedium)epoch+1)return FM_CARDIO_STALE_MEDIUM;
    return current?FM_CARDIO_MEDIUM_OK:FM_CARDIO_NO_MEDIUM;
}
int FM_CardioPace_register(struct FM_CardioPacer *p){(void)p;return 0;}
static int start(struct FM_CardioJob *j,int op,const char *name,char *buffer,int size){if(FM_Cardio_busy())return -1;j->op=op;j->buffer=buffer;j->size=size;j->length=size;strcpy(j->name,name);j->state=FM_CARDIO_BUSY;FM_cardioActive=j;return 0;}
int FM_Cardio_read(struct FM_CardioJob *j,const char *folder,const char *name,char *buffer,int size){(void)folder;return start(j,FM_CARDIO_READ,name,buffer,size);}
int FM_Cardio_delete(struct FM_CardioJob *j, FM_CardioMedium medium, const char *folder,const char *name){(void)folder;(void)medium;return start(j,FM_CARDIO_DELETE,name,0,0);}
enum { MYMENU = 4 };
static int file(const char *name)
{
    static const char *const names[] = {
        "SETTINGS.JSN", "AF.JSN", "SETTINGS.TMP", "AF.TMP", "MYMENU.JSN", "MYMENU.TMP",
    };
    for (unsigned int i = 0; i < sizeof(names) / sizeof(*names); ++i)
        if (!strcmp(name, names[i])) return (int)i;
    abort();
}
static int is_document(int index)
{
    return index < 2 || index == MYMENU;
}
/* The last write came with the file's own bytes to put back. */
static int previous_is_file;
int FM_Cardio_replace(struct FM_CardioJob *j,FM_CardioMedium medium,const char *folder,const char *name,char *buffer,int size,const char *previous,int previous_length){(void)folder;if(medium!=(FM_CardioMedium)epoch+1)abort();previous_is_file=previous&&(int)strlen(disk[file(name)])==previous_length&&!memcmp(disk[file(name)],previous,(size_t)previous_length);return start(j,FM_CARDIO_WRITE_AT,name,buffer,size);}
static void complete(void){struct FM_CardioJob *j=FM_cardioActive;int n,index,document;if(!j||stopped)return;index=file(j->name);document=is_document(index);j->status=0;
 if(j->op==FM_CARDIO_READ){reads+=document;if(document&&read_failures){read_failures--;j->status=-5;}else if(!exists[index])j->status=6;else {n=(int)strlen(disk[index]);if(n>=j->size)n=j->size-1;memcpy(j->buffer,disk[index],n);j->buffer[n]=0;j->length=n;}}
 else if(j->op==FM_CARDIO_DELETE){deletes++;exists[index]=0;}
 else{int old=exists[index]?(int)strlen(disk[index]):0;if(is_document(index))writes++;else temp_writes++;if(write_failure)j->status=-2;else{n=j->length;if(index==cut_file&&cut>=0&&cut<n){n=cut;stopped=1;}memcpy(disk[index],j->buffer,n);disk[index][n>old?n:old]=0;exists[index]=1;}}
 if(stopped)return; /* power is gone: nothing completes */
 j->state=j->status?FM_CARDIO_FAILED:FM_CARDIO_DONE;FM_cardioActive=0;
 if(x70_settings_runtime.running)(void)x70_settings_schedule();
}
static void tick(void)
{
    static int presented=1;
    if(card!=presented){presented=card;if(x70_settings_runtime.running)(void)x70_settings_schedule();}
    x70_settings_host_run();
}
#ifdef XPP_SETTINGS_SLICE
#include "../include/target/fm_settings_platform.h"
/* The one-shot timer that runs the next unit of settings work: fires on the next pump. */
static void (*slice_due)(void);
int x70_timer_start(struct x70_timer *timer,unsigned int id,unsigned int ms,void (*callback)(void))
{
    (void)timer;
    if(id!=X70_TIMER_ONESHOT||ms!=XPP_SETTINGS_SLICE_MS||slice_due)abort();
    slice_due=callback;
    return 0;
}
static int slice_waiting(void){return slice_due!=0;}
static void slice_fire(void){void (*callback)(void)=slice_due;slice_due=0;if(callback)callback();}
#else
#define slice_waiting() 0
#define slice_fire() ((void)0)
#endif
static void pump(int n){while(n--){complete();slice_fire();tick();}}
/* After a tear: the interrupted job fails, and the SD card leaves and comes
 * back, so the document loads again from what the tear left. */
static void power_back(void){struct FM_CardioJob *j=FM_cardioActive;stopped=0;cut=-1;if(j){j->status=-5;j->state=FM_CARDIO_FAILED;FM_cardioActive=0;}card=0;pump(4);card=1;pump(12);}
static int iso=7,style=1;
static int readiness_calls;
static int ready(void){++readiness_calls;return 1;}
static int tick_inside_document(const char *text,int length){(void)text;(void)length;tick();return 1;}
static int decode_controls(const char *s,int n){settings_controls_dial_t v;if(json_parse_settings_controls_dial_with_len(s,n,&v))return -22;iso=v.exposure_compensation_dial.action;return 1;}
static int encode_controls(struct x70_json_writer *w){settings_controls_dial_t v;json_defaults_settings_controls_dial(&v);v.exposure_compensation_dial.action=iso;return json_emit_settings_controls_dial(&v,0,w);}
static int decode_menu(const char *s,int n){settings_menu_t v;if(json_parse_settings_menu_with_len(s,n,&v))return -22;style=v.style-1;return 1;}
static int decode_menu_after_busy(const char *s,int n)
{
    static int attempted;
    if(!attempted++){(void)s;(void)n;return -16;}
    return decode_menu(s,n);
}
static void capture_style(void *out){*(int *)out=style;}
static int encode_style(const void *snapshot,struct x70_json_writer *w){settings_menu_t v;json_defaults_settings_menu(&v);v.style=*(const int *)snapshot+1;return json_emit_settings_menu(&v,0,w);}
static int encode_menu(struct x70_json_writer *w){return encode_style(&style,w);}
static int queued_style,writing_style;
static const struct FM_NativeSettingsCapture style_capture={
    &queued_style,&writing_style,sizeof queued_style,capture_style,encode_style,
};
static unsigned int event_count;
static unsigned int saved_events;
static const struct x70_settings_file *event_file;
static void settings_host_event(const struct FM_SettingsChanged *event)
{
    ++event_count; event_file = event->file;
}
FM_ON(FM_SettingsChanged, settings_host_event);
static void settings_host_saved(const struct FM_SettingsSaved *event)
{
    (void)event;
    ++saved_events;
}
FM_ON(FM_SettingsSaved, settings_host_saved);
static char a[512],b[512];
static struct x70_settings_file controls=X70_SETTINGS_SECTION("controls.dial",decode_controls,encode_controls,a,sizeof a,0);
static struct x70_settings_file menu=X70_SETTINGS_SECTION("menu",decode_menu,encode_menu,b,sizeof b,0);

static char partial_strength[16]="off",partial_size[16]="realistic",partial_buf[128];
static int decode_partial(const char *s,int n)
{
    jsmntok_t tokens[9];
    struct x70_json doc;
    char value[16];
    const char *next_strength="off",*next_size="realistic";
    int keys=0,t;
    if(FM_JsonParse(&doc,s,n,tokens,9,x70_json_report)||tokens[0].type!=JSMN_OBJECT)return -22;
    if((t=x70_json_find(&doc,0,"strength"))>=0){
        if(x70_json_string(&doc,t,value,sizeof value)<0||strcmp(value,"medium"))return -22;
        next_strength="medium";++keys;
    }
    if((t=x70_json_find(&doc,0,"size"))>=0){
        if(x70_json_string(&doc,t,value,sizeof value)<0||strcmp(value,"large"))return -22;
        next_size="large";++keys;
    }
    if(keys!=tokens[0].size)return -22;
    strcpy(partial_strength,next_strength);
    strcpy(partial_size,next_size);
    return 1;
}
static int encode_partial(struct x70_json_writer *w)
{
    int first=1;
    x70_json_text(w,"{");
    if(strcmp(partial_strength,"off")){
        x70_json_text(w,"\"strength\":\"");x70_json_text(w,partial_strength);x70_json_text(w,"\"");
        first=0;
    }
    if(strcmp(partial_size,"realistic")){
        if(!first)x70_json_text(w,",");
        x70_json_text(w,"\"size\":\"");x70_json_text(w,partial_size);x70_json_text(w,"\"");
    }
    x70_json_text(w,"}");
    return w->error?-28:0;
}
static struct x70_settings_file partial_section=X70_SETTINGS_SECTION("halation",decode_partial,encode_partial,partial_buf,sizeof partial_buf,0);
static settings_controls_function_t function_values;
static settings_controls_quick_menu_t quick_values;
static int decode_function(const char *s,int n){return json_parse_settings_controls_function_with_len(s,n,&function_values)?-22:1;}
static int decode_quick(const char *s,int n){return json_parse_settings_controls_quick_menu_with_len(s,n,&quick_values)?-22:1;}
static int encode_function(struct x70_json_writer *w){return json_emit_settings_controls_function(&function_values,0,w);}
static int encode_quick(struct x70_json_writer *w){return json_emit_settings_controls_quick_menu(&quick_values,0,w);}
static char c[512],d[512];
static struct x70_settings_file functions=X70_SETTINGS_SECTION("controls.function",decode_function,encode_function,c,sizeof c,0);
static struct x70_settings_file quick=X70_SETTINGS_SECTION("controls.quick_menu",decode_quick,encode_quick,d,sizeof d,0);
static char g[1024];
static int decode_stock_choices(const char *s,int n){return stock_choice_storage_parse(s,n,0)?-22:1;}
static int encode_stock_choices(struct x70_json_writer *w){return stock_choice_storage_emit(w);}
struct x70_settings_file x70_stock_choice_settings=X70_SETTINGS_SECTION("stock_choices",decode_stock_choices,encode_stock_choices,g,sizeof g,0);
#define REQUIRE(x) do{if(!(x)){fprintf(stderr,"failed line %d: %s\n",__LINE__,#x);return 1;}}while(0)
/* Card changes: card A, then the same card, card B with its own document,
 * a card without SETTINGS.JSN or one with an invalid section. */
static const char card_a[]="{\"controls\":{\"dial\":{\"exposure_compensation_dial\":{\"action\":\"iso\"}}},\"menu\":{\"style\":\"cupertino\"}}";
static const char card_b[]="{\"controls\":{\"dial\":{}},\"menu\":{\"style\":\"eva01\"},\"absent\":{\"kept\":true}}";
static int card_change(int which)
{
    unsigned int generation,held;char before[8192];
    strcpy(disk[0],card_a);
    REQUIRE(!x70_settings_start(&controls,300));REQUIRE(!x70_settings_start(&menu,300));pump(8);
    REQUIRE(iso==FUJIMOD_BINDING_ISO);REQUIRE(style==2);REQUIRE(x70_settings_loaded(&menu));
    if(which==18){
        /* Removal while the card read is in flight discards its text. */
        card=0;pump(4);iso=0;style=0;card=1;tick();REQUIRE(FM_Cardio_busy());
        card=0;complete();tick();REQUIRE(!x70_settings_loaded(&menu));REQUIRE(iso==0);
        strcpy(disk[0],card_b);card=1;pump(8);
        REQUIRE(style==4);REQUIRE(iso!=FUJIMOD_BINDING_ISO);REQUIRE(writes==0);return 0;
    }
    if(which==19){
        /* Removal during a write fails that write and reloads the next card. */
        style=0;generation=test_request_save(&menu);tick();REQUIRE(FM_Cardio_busy());
        card=0;write_failure=1;complete();write_failure=0;tick();
        REQUIRE(test_save_status(&menu,generation)<0);REQUIRE(!x70_settings_loaded(&menu));
        strcpy(disk[0],card_b);card=1;pump(8);REQUIRE(style==4);REQUIRE(iso!=FUJIMOD_BINDING_ISO);
        REQUIRE(!strcmp(disk[0],card_b));return 0;
    }
    /* A change for card A is still unwritten when the card leaves. */
    style=0;generation=test_request_save(&menu);
    card=0;pump(4);
    REQUIRE(!x70_settings_loaded(&menu));REQUIRE(!x70_settings_loaded(&controls));
    REQUIRE(test_save_status(&menu,generation)<0);REQUIRE(writes==0);
    if(which==16)strcpy(disk[0],card_b);
    if(which==17)exists[0]=0;
    if(which==20)strcpy(disk[0],"{\"controls\":{\"dial\":{\"exposure_compensation_dial\":{\"action\":\"iso\"}}},\"menu\":{\"style\":\"typo\"}}");
    strcpy(before,disk[0]);
    card=1;pump(8);
    REQUIRE(writes==0);REQUIRE(!strcmp(before,disk[0]));
    REQUIRE(x70_settings_loaded(&menu));REQUIRE(x70_settings_loaded(&controls));
    REQUIRE(menu.io.loads==2);
    if(which==15){REQUIRE(iso==FUJIMOD_BINDING_ISO);REQUIRE(style==2);}
    if(which==16){REQUIRE(iso!=FUJIMOD_BINDING_ISO);REQUIRE(style==4);}
    if(which==17){REQUIRE(iso!=FUJIMOD_BINDING_ISO);REQUIRE(style==5);}
    if(which==20){REQUIRE(iso==FUJIMOD_BINDING_ISO);REQUIRE(style==5);REQUIRE(menu.io.applied==-22);}
    /* The rejected request must never write to the next mounted SD card. */
    card=0;pump(2);style=3;held=test_request_save(&menu);pump(4);
    REQUIRE(test_save_status(&menu,held)==NO_MEDIUM);
    card=1;pump(12);
    REQUIRE(test_save_status(&menu,held)==NO_MEDIUM);
    REQUIRE(!writes&&!temp_writes&&!deletes);
    REQUIRE(!strcmp(disk[0],before));
    return 0;
}
/* A SETTINGS.TMP an older build left. */
static void put_temp(const char *text){strcpy(disk[2],text);exists[2]=1;}
/* An owner whose section can outgrow the document. */
static char big_text[9000]="small";
static int decode_big(const char *s,int n){(void)s;(void)n;return 1;}
static int encode_big(struct x70_json_writer *w){x70_json_text(w,"{\"v\":");x70_json_quote(w,big_text,sizeof big_text);x70_json_text(w,"}");return w->error?-28:0;}
static char e[64];
static struct x70_settings_file big=X70_SETTINGS_SECTION("big",decode_big,encode_big,e,sizeof e,0);
static struct x70_settings_file grouped=X70_SETTINGS_SECTION("grp.big",decode_big,encode_big,e,sizeof e,0);
/* The owner's value as saved in disk[0] (its "v" string), or -1. */
static int saved_length(void){const char *v=strstr(disk[0],"\"v\": \"");return v?(int)strspn(v+6,"x"):-1;}
static int dump(const char *path,int save){FILE *f=fopen(path,save?"wb":"rb");int ok;if(!f)return 0;ok=save?fwrite(disk,sizeof disk,1,f)&&fwrite(exists,sizeof exists,1,f):fread(disk,sizeof disk,1,f)&&fread(exists,sizeof exists,1,f);fclose(f);return ok;}
static int partial_round_trip(int which,const char *path)
{
    if(which==73){
        x70_settings_runtime.booted=1;
        strcpy(disk[0],"{\"mods\":{\"hidden\":[4185]},\"hide_films\":{\"hidden\":[]}}");
        exists[0]=1;
        REQUIRE(!x70_settings_start(&partial_section,300));
        pump(8);
        REQUIRE(x70_settings_loaded(&partial_section));
        strcpy(partial_size,"large");
        unsigned int req=test_request_save(&partial_section);
        pump(8);
        REQUIRE(test_save_status(&partial_section,req)==1);
        REQUIRE(strstr(disk[0],"\"size\": \"large\""));
        REQUIRE(!strstr(disk[0],"\"strength\""));
        /* X-E5 unlink leaves a 0-byte SETTINGS.TMP; reboot recovery must accept it. */
        disk[2][0]=0;exists[2]=1;
        REQUIRE(dump(path,1));
        return 0;
    }
    REQUIRE(dump(path,0));
    REQUIRE(!x70_settings_start(&partial_section,300));
    REQUIRE(!x70_settings_host_pending());
    x70_settings_boot_done();
    REQUIRE(x70_settings_host_pending());
    pump(8);
    REQUIRE(x70_settings_loaded(&partial_section));
    REQUIRE(!strcmp(partial_size,"large"));
    REQUIRE(!strcmp(partial_strength,"off"));
    puts(disk[0]);
    return 0;
}
#ifdef FM_SETTINGS_HOST_XP5
#include "fm_camera_restart.h"
#include "fm_power.h"
static FM_CameraRestartFlush restart_flush;
FM_CameraRestartFlush FM_CameraRestart_setFlush(FM_CameraRestartFlush flush){FM_CameraRestartFlush old=restart_flush;restart_flush=flush;return old;}
int FM_Cardio_prepare(void){return 0;}
FM_NOTICE_EVENT_DEFINE(FM_PowerOffStarting)
enum { POWER_OFF_POLLS = 150 };
static int sleeps, stalled;
uint32_t tx_thread_sleep(uint32_t ticks){(void)ticks;sleeps++;if(!stalled)pump(1);return 0;}
#endif
static int boot(void){REQUIRE(!x70_settings_start(&controls,300));REQUIRE(!x70_settings_start(&menu,300));pump(8);REQUIRE(x70_settings_loaded(&menu));REQUIRE(x70_settings_loaded(&controls));return 0;}
/* A saved file is plain JSON: the document, then only newlines after its closing brace. */
static int plain(const char *text){const char *t=strrchr(text,'}');if(!t||text[0]!='{')return 0;while(*++t)if(*t!='\n')return 0;return 1;}
/* Saves write the whole file in place as plain JSON. */
static int safety(int which,const char *path)
{
    unsigned int generation,held;int size;
    static const char torn[]="{\"controls\":{\"dial\":{\"exposure_compensation_dial\":{\"action\":\"iso\"}}},\"menu\":{\"style\":\"cupe";
    if(which==24){
        /* Power lost in the middle of a save: the first bytes are new, the
         * rest old. The whole sections load; the torn one ("eva" + "nage")
         * holds a value its owner rejects and loads its defaults. The next
         * save rewrites the file in place, at its size. */
        strcpy(disk[0],card_a);REQUIRE(!boot());
        style=3;generation=test_request_save(&menu);pump(8);REQUIRE(test_save_status(&menu,generation)==1);
        REQUIRE(plain(disk[0]));size=(int)strlen(disk[0]);
        style=4;(void)test_request_save(&menu);cut=(int)(strstr(disk[0],"teenage")-disk[0])+3;cut_file=0;pump(8);REQUIRE(stopped);
        REQUIRE((int)strlen(disk[0])==size);
        style=0;iso=0;power_back();
        REQUIRE(x70_settings_loaded(&menu));REQUIRE(style==5);REQUIRE(iso==FUJIMOD_BINDING_ISO);
        style=3;generation=test_request_save(&menu);pump(8);REQUIRE(test_save_status(&menu,generation)==1);
        REQUIRE(plain(disk[0]));REQUIRE((int)strlen(disk[0])==size);
        REQUIRE(!temp_writes&&!deletes);puts(disk[0]);return 0;
    }
    if(which==25){
        /* A SETTINGS.TMP an older build left is never read, written or
         * deleted. */
        strcpy(disk[0],card_b);put_temp(card_a);REQUIRE(!boot());
        REQUIRE(style==4);REQUIRE(reads==1);
        style=3;generation=test_request_save(&menu);pump(8);REQUIRE(test_save_status(&menu,generation)==1);
        REQUIRE(exists[2]&&!strcmp(disk[2],card_a));REQUIRE(!temp_writes&&!deletes);return 0;
    }
    if(which==26||which==27||which==28){
        /* A file is parsed as it is: 26 torn by hand
         * keeps its whole sections; 27 edited by hand (any spacing) loads;
         * 28 ignores a stale tail after the document. */
        if(which==28)snprintf(disk[0],sizeof disk[0],"%s\n  \"menu\": {\"style\": \"eva01\"}\n}",card_a);
        else if(which==26)strcpy(disk[0],torn);
        else strcpy(disk[0],"{ \"menu\" :\t{\"style\":\"cupertino\"},\r\n\"controls\": { \"dial\": { \"exposure_compensation_dial\": { \"action\": \"iso\" } } } }\r\n");
        REQUIRE(!boot());
        REQUIRE(iso==FUJIMOD_BINDING_ISO);REQUIRE(style==(which==26?5:2));
        REQUIRE(x70_settings_runtime.salvaged==(which!=27));
        REQUIRE(FM_NativeSettingsLoadStatus(&menu).state==(which==27?FM_SETTINGS_LOAD_APPLIED:FM_SETTINGS_LOAD_SALVAGED));
        REQUIRE(FM_NativeSettingsLoadStatus(&menu).values_from_medium==(which!=26));
       REQUIRE(writes==0);
        /* Only the torn file lost sections; the report outlives the save below. */
        const int lost=x70_settings_runtime.not_saved;REQUIRE(!lost==(which!=26));
        style=3;generation=test_request_save(&menu);pump(8);
        REQUIRE(test_save_status(&menu,generation)==1);REQUIRE(writes==1);REQUIRE(plain(disk[0]));
        /* A damaged text is never put back; the saved one is. */
        REQUIRE(previous_is_file==(which==27));REQUIRE(x70_settings_runtime.not_saved==lost);
        style=4;generation=test_request_save(&menu);pump(8);
        REQUIRE(test_save_status(&menu,generation)==1);REQUIRE(writes==2);REQUIRE(previous_is_file);
        style=3;generation=test_request_save(&menu);pump(8);REQUIRE(test_save_status(&menu,generation)==1);
        puts(disk[0]);return 0;
    }
    if(which==29){
        /* Only values that differ from the defaults are stored; a save is
         * one write of the file, with no copy and no delete. */
        REQUIRE(!boot());iso=0;style=5;
        generation=test_request_save(&menu);held=test_request_save(&controls);pump(8);
        REQUIRE(test_save_status(&menu,generation)==1);REQUIRE(test_save_status(&controls,held)==1);
        REQUIRE(writes==1);REQUIRE(!temp_writes&&!deletes);REQUIRE(plain(disk[0]));
        puts(disk[0]);return 0;
    }
    if(which==30){
        /* A section that no longer fits keeps its last saved text and fails
         * alone; the others are saved, and SETTINGS FULL is raised once. */
        strcpy(disk[0],"{\"big\":{\"v\":\"small\"},\"menu\":{\"style\":\"cupertino\"}}");
        REQUIRE(!x70_settings_start(&big,300));REQUIRE(!boot());REQUIRE(style==2);
        memset(big_text,'x',8500);big_text[8500]=0;
        style=3;generation=test_request_save(&menu);held=test_request_save(&big);pump(8);
        REQUIRE(test_save_status(&menu,generation)==1);REQUIRE(test_save_status(&big,held)==-28);
        REQUIRE(x70_settings_runtime.full==1);REQUIRE(strlen(disk[0])<8191);
        puts(disk[0]);return 0;
    }
    if(which==31){
        /* Power lost during a save: the card is saved to `path` for the
         * next boot (32). */
        strcpy(disk[0],card_a);REQUIRE(!boot());
        style=3;generation=test_request_save(&menu);pump(8);REQUIRE(test_save_status(&menu,generation)==1);
        style=4;(void)test_request_save(&menu);cut=(int)(strstr(disk[0],"teenage")-disk[0])+3;cut_file=0;pump(10);
        REQUIRE(stopped);REQUIRE(dump(path,1));return 0;
    }
    if(which==33){
        /* Nothing changed: an OK on the current value, a second request for
         * the same value, or a load followed by a save of what it loaded,
         * does not touch the SD card. */
        strcpy(disk[0],card_a);REQUIRE(!boot());
        generation=test_request_save(&menu);held=test_request_save(&controls);pump(8);
        REQUIRE(test_save_status(&menu,generation)==1);REQUIRE(test_save_status(&controls,held)==1);
        REQUIRE(writes==1);REQUIRE(plain(disk[0]));   /* the first save writes the saved form */
        generation=test_request_save(&menu);held=test_request_save(&controls);pump(8);
        REQUIRE(test_save_status(&menu,generation)==1);REQUIRE(test_save_status(&controls,held)==1);
        REQUIRE(writes==1);
        card=0;pump(4);card=1;pump(12);REQUIRE(x70_settings_loaded(&menu));REQUIRE(style==2);
        generation=test_request_save(&menu);pump(8);REQUIRE(test_save_status(&menu,generation)==1);
        REQUIRE(writes==1);
        style=3;generation=test_request_save(&menu);pump(8);REQUIRE(test_save_status(&menu,generation)==1);
        REQUIRE(writes==2);REQUIRE(!temp_writes&&!deletes&&!write_failure);return 0;
    }
    if(which==34){
        /* A power loss at any byte of a save: the menu loads either the old
         * value, the new one, or (torn: unparsed, or a value it rejects) its
         * default, never a mix. Controls was not saved, so it keeps its value.
         * A file cut short at any byte loads only values it holds, whole
         * sections at a time. */
        char old[8400];int n,old_values=0,new_values=0,defaults=0;
        strcpy(disk[0],card_a);REQUIRE(!boot());
        style=3;generation=test_request_save(&menu);pump(8);REQUIRE(test_save_status(&menu,generation)==1);
        strcpy(old,disk[0]);size=(int)strlen(old);
        for(n=0;;n++){
            int whole;
            /* Each try starts from the old file, loaded as a power-on would. */
            strcpy(disk[0],old);style=-1;iso=-1;power_back();REQUIRE(x70_settings_loaded(&menu));REQUIRE(style==3);
            style=4;(void)test_request_save(&menu);cut=n;cut_file=0;pump(8);
            whole=!stopped;
            style=-1;iso=-1;power_back();REQUIRE(x70_settings_loaded(&menu));
            REQUIRE(iso==FUJIMOD_BINDING_ISO);
            if(style==3)old_values++;
            else if(style==4)new_values++;
            else {REQUIRE(style==5);defaults++;}
            if(whole){REQUIRE(style==4);break;}
            REQUIRE(n<8400);
        }
        REQUIRE(old_values&&new_values&&defaults);
        for(n=0;n<size;n++){
            memcpy(disk[0],old,(size_t)n);disk[0][n]=0;style=-1;iso=-1;card=0;pump(4);card=1;pump(12);
            REQUIRE(x70_settings_loaded(&menu));
            REQUIRE(style==3||style==5);REQUIRE(iso!=-1);
        }
        REQUIRE(!temp_writes&&!deletes);return 0;
    }
    if(which==35){
        /* A grouped section (grp.big) grows across the cap one byte at a
         * time: each save either stores it whole (success) or fails it
         * with -28. Its group is never dropped while the owner succeeds. */
        int n,saved=0,refused=0;
        REQUIRE(!boot());REQUIRE(!x70_settings_start(&grouped,300));pump(2); /* last, so its group closes the document */
        for(n=7850;n<=8190;n++){
            memset(big_text,'x',n);big_text[n]=0;style=n&1?3:4;
            generation=test_request_save(&grouped);held=test_request_save(&menu);pump(8);
            REQUIRE(test_save_status(&menu,held)==1);REQUIRE(strstr(disk[0],n&1?"teenage":"eva01"));
            if(test_save_status(&grouped,generation)==1){REQUIRE(saved_length()==n);saved++;}
            else {REQUIRE(test_save_status(&grouped,generation)==-28);REQUIRE(saved_length()!=n);refused++;}
            REQUIRE(strlen(disk[0])<8191);
        }
        REQUIRE(saved&&refused);return 0;
    }
    /* 32: the next power-on after 31's torn save: the whole sections load,
     * the torn menu value ("eva" + "nage") is rejected, so the menu keeps its
     * boot value, and the next save rewrites the file in place. */
    REQUIRE(dump(path,0));size=(int)strlen(disk[0]);REQUIRE(!boot());
    REQUIRE(iso==FUJIMOD_BINDING_ISO);REQUIRE(style!=3&&style!=4);
    style=4;generation=test_request_save(&menu);pump(8);REQUIRE(test_save_status(&menu,generation)==1);
    REQUIRE(plain(disk[0]));REQUIRE((int)strlen(disk[0])==size);puts(disk[0]);return 0;
}
/* Owners registered during boot keep their defaults until the first safe read. */
static int boot_registration(void){
 strcpy(disk[0],card_b);put_temp(card_a);   /* a leftover copy changes nothing */
 iso=0;style=0;
 REQUIRE(!x70_settings_register(&controls,300));
 REQUIRE(!x70_settings_start(&menu,300));REQUIRE(!x70_settings_host_pending());REQUIRE(reads==0);
 REQUIRE(iso==0&&style==0);REQUIRE(!x70_settings_loaded(&menu));
 x70_settings_boot_done();REQUIRE(x70_settings_host_pending());pump(8);
 REQUIRE(iso!=FUJIMOD_BINDING_ISO);REQUIRE(x70_settings_loaded(&menu));REQUIRE(style==4);
 REQUIRE(!writes&&exists[2]&&!strcmp(disk[2],card_a));
 style=3;test_request_save(&menu);pump(20);REQUIRE(strstr(disk[0],"\"menu\""));
 return 0;
}
/* From FM_BootScreenOn on, starting an owner schedules the safe read. */
static int registration_after_screen_on(void){
 strcpy(disk[0],card_a);
 x70_settings_screen_on();iso=0;style=0;
 REQUIRE(x70_settings_register(&controls,300)==-16);REQUIRE(!controls.registered);
 REQUIRE(!x70_settings_start(&controls,300));REQUIRE(x70_settings_host_pending());REQUIRE(iso==0);REQUIRE(!x70_settings_loaded(&controls));
 REQUIRE(!x70_settings_start(&menu,300));REQUIRE(style==0);
 pump(8);REQUIRE(iso==FUJIMOD_BINDING_ISO);REQUIRE(style==2);REQUIRE(x70_settings_loaded(&menu));REQUIRE(reads==1);
 x70_settings_boot_done();pump(8);REQUIRE(reads==1);
 return 0;
}
/* More than 32 owners: one past the 32nd outgrows the document. Its failure is its own (-28), and no
 * other owner is reported as dropped: the owner bit masks hold every registered owner. */
static int filler_decode(const char *s,int n){(void)s;(void)n;return 1;}
static int filler_encode(struct x70_json_writer *w){x70_json_text(w,"{\"v\":1}");return w->error?-28:0;}
static char filler_buffers[X70_SETTINGS_MAX_FILES][16];
static char filler_names[X70_SETTINGS_MAX_FILES][8];
static struct x70_settings_file fillers[X70_SETTINGS_MAX_FILES];
static int many_owners(void)
{
    unsigned int generation,held,filler[34];int i;
    REQUIRE(X70_SETTINGS_MAX_FILES>36);
    REQUIRE(!boot());
    for(i=0;i<34;i++){
        snprintf(filler_names[i],sizeof filler_names[i],"f%d",i);
        fillers[i]=(struct x70_settings_file)X70_SETTINGS_SECTION(filler_names[i],filler_decode,filler_encode,filler_buffers[i],sizeof filler_buffers[i],0);
        REQUIRE(!x70_settings_start(&fillers[i],300));
    }
    REQUIRE(!x70_settings_start(&big,300));pump(4);   /* owner 36: controls, menu, f0..f33, big */
    REQUIRE(x70_settings_runtime.count==37);
    memset(big_text,'x',8500);big_text[8500]=0;
    for(i=0;i<34;i++)filler[i]=test_request_save(&fillers[i]);
    held=test_request_save(&big);generation=test_request_save(&menu);pump(12);
    REQUIRE(test_save_status(&big,held)==-28);
    REQUIRE(test_save_status(&menu,generation)==1);
    for(i=0;i<34;i++)REQUIRE(test_save_status(&fillers[i],filler[i])==1);
    REQUIRE(x70_settings_runtime.full==1);
    return 0;
}
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
enum { NAMED_CAPACITY = 8320, NAMED_SCRATCH = 12000 };
static int named_value, named_decode_busy;

static int decode_named(const char *, int, void *);
static const struct FM_NativeSettingsDocument named_document = {
    .capacity = NAMED_CAPACITY,
    .decode_workspace = NAMED_SCRATCH,
    .decode = decode_named,
};

static int decode_named(const char *text, int length, void *scratch)
{
    if ((uintptr_t)scratch % 64 || (uintptr_t)text % 64) return -22;
    memset(scratch, 0x5a, NAMED_SCRATCH);
    if (named_decode_busy) {
        --named_decode_busy;
        return -16;
    }
    if (length == 2 && !memcmp(text, "{}", 2)) {
        named_value = 0;
        return 0;
    }
    int start, size;
    if (x70_json_section(text, length, "my_menu", &start, &size) != 1) return -22;
    if (sscanf(text + start, "{\"value\":%d}", &named_value) != 1) return -22;
    return 0;
}

static int encode_named(struct x70_json_writer *w)
{
    x70_json_text(w, "{\"my_menu\":{\"value\":");
    x70_json_int(w, named_value);
    x70_json_text(w, "}}");
    return w->error ? -28 : 0;
}

static int named_scenario(int which, const char *path)
{
    struct x70_settings_file owner = {
        .section = "my_menu", .filename = "MYMENU.JSN",
        .encode = encode_named, .named_document = &named_document,
    };
    REQUIRE(!x70_settings_register(&owner, 300));
    REQUIRE(!x70_settings_register(&owner, 300));
    struct x70_settings_file duplicate = owner;
    REQUIRE(x70_settings_register(&duplicate, 300) == -17);
    REQUIRE(!x70_settings_load_status(&owner));

    if (which == 66) read_failures = 5;
    if (which == 71) {
        strcpy(disk[MYMENU], "{\"my_menu\":42}");
        exists[MYMENU] = 1;
    }
    if (which == 72) {
        REQUIRE(!x70_settings_register(&menu, 300));
        named_decode_busy = 2;
    }
    if (which == 67) {
        memset(disk[MYMENU], ' ', NAMED_CAPACITY + 10);
        exists[MYMENU] = 1;
    }
    if (which == 69) REQUIRE(dump(path, 0));
    if (which == 70) {
        strcpy(disk[MYMENU], "{\"my_menu\":{\"value\":31}}");
        exists[MYMENU] = 1;
    }
    x70_settings_boot_done();
    pump(80);
    int status = x70_settings_load_status(&owner);
    if (which == 66 || which == 67 || which == 71) {
        REQUIRE(status == (which == 66 ? -5 : which == 67 ? -27 : -22));
        unsigned int request = test_request_save(&owner);
        pump(20);
        REQUIRE(test_save_status(&owner, request) < 0);
        REQUIRE(!writes && !temp_writes);
        return 0;
    }
    REQUIRE(status == 1);
    if (which == 72) {
        REQUIRE(x70_settings_loaded(&menu));
        menu_open = 1;
        named_value = 19;
        style = 2;
        unsigned int named = test_request_save(&owner);
        unsigned int existing = test_request_save(&menu);
        pump(5);
        REQUIRE(!FM_Cardio_busy() && !writes && !temp_writes);
        menu_open = 0;
        pump(25);
        REQUIRE(test_save_status(&owner, named) == 1 && test_save_status(&menu, existing) == 1);
        REQUIRE(writes == 2 && !temp_writes && !deletes);
        puts(disk[MYMENU]);
        return 0;
    }
    if (which == 69) {
        /* The save after the first was torn past its new value, so the file
         * is already the whole new document; saving works. */
        REQUIRE(named_value == 43 && !x70_settings_runtime.salvaged);
        named_value = 42;
        unsigned int request = test_request_save(&owner);
        pump(20);
        REQUIRE(test_save_status(&owner, request) == 1);
        puts(disk[MYMENU]);
        return 0;
    }
    if (which == 70) {
        REQUIRE(named_value == 31);
        card = 0;
        pump(3);
        REQUIRE(!x70_settings_load_status(&owner));
        strcpy(disk[MYMENU], "{\"my_menu\":{\"value\":87}}");
        card = 1;
        pump(20);
        REQUIRE(x70_settings_loaded(&owner) && named_value == 87);
        return 0;
    }
    REQUIRE(named_value == 0 && !exists[MYMENU]);
    named_value = 42;
    unsigned int request = test_request_save(&owner);
    pump(20);
    REQUIRE(test_save_status(&owner, request) == 1);
    if (which == 68) {
        /* Power lost in the middle of the next save. */
        named_value = 43;
        cut_file = MYMENU;
        cut = (int)(strstr(disk[MYMENU], "42") - disk[MYMENU]) + 2; /* past the new value */
        (void)test_request_save(&owner);
        pump(20);
        REQUIRE(stopped);
        REQUIRE(dump(path, 1));
        return 0;
    }
    REQUIRE(writes == 1 && !temp_writes && !deletes);
    puts(disk[MYMENU]);
    return 0;
}

#endif

#ifdef XPP_UI_MODE_PLAY
extern volatile int x70_settings_play_window;
/* A page open in PLAY saves there once it asks for it; a save nobody asked
 * for waits for REC. Switched on in PLAY, the document is read there, and
 * only the page's own section is applied before REC. */
static int play_window(void)
{
    x70_settings_runtime.booted = 1;
    ui_mode = XPP_UI_MODE_PLAY;
    x70_settings_play_window = 1;
    menu.play = 1;
    REQUIRE(!x70_settings_start(&controls, 300) && !x70_settings_start(&menu, 300));
    x70_settings_play_window = 0;
    pump(10);
    REQUIRE(!x70_settings_loaded(&menu));
    x70_settings_play_window = 1;
    pump(20);
    REQUIRE(x70_settings_loaded(&menu) && menu.io.loads == 1);
    REQUIRE(!x70_settings_loaded(&controls) && !controls.io.loads);
    REQUIRE(!slice_waiting()); /* a section that waits for REC is no work left */
    /* Saving in PLAY keeps the section that still waits, even one with a
     * change of its own: that change waits for REC as well. */
    style = 1;
    unsigned int early = test_request_save(&menu);
    pump(20);
    REQUIRE(test_save_status(&menu, early) == 1 && writes == 1);
    REQUIRE(!controls.io.loads);
    REQUIRE(strstr(disk[0], "\"iso\"") && strstr(disk[0], "\"keep\""));
    ui_mode = 3;
    x70_settings_play_window = 0;
    pump(20);
    REQUIRE(x70_settings_loaded(&controls) && controls.io.loads == 1);
    REQUIRE(menu.io.loads == 1);
    writes = 0;
    ui_mode = XPP_UI_MODE_PLAY;
    style = 2;
    unsigned int request = test_request_save(&menu);
    pump(10);
    REQUIRE(!test_save_status(&menu, request) && !writes);
    x70_settings_play_window = 1;
    menu_open = 1;
    pump(10);
    REQUIRE(!test_save_status(&menu, request) && !writes);
    menu_open = 0;
    pump(20);
    REQUIRE(test_save_status(&menu, request) == 1 && writes);
    /* A page over the stock menu it drives saves with that menu open. */
    writes = 0;
    style = 3;
    request = test_request_save(&menu);
    menu_open = 1;
    pump(10);
    REQUIRE(!test_save_status(&menu, request) && !writes);
    x70_settings_play_window = X70_SETTINGS_PLAY_OVER_MENU;
    pump(20);
    REQUIRE(test_save_status(&menu, request) == 1 && writes);
    menu_open = 0;
    x70_settings_play_window = 1;
    puts(disk[0]);
    return 0;
}
#endif
/* 76: a write cut off by the sleep, at every length. 77: a change made while
 * storage is closed. The same SD card is there again: nothing is read again
 * and nothing is lost. */
static int camera_sleep(int which)
{
    REQUIRE(!x70_settings_start(&controls,300));REQUIRE(!x70_settings_start(&menu,300));pump(8);
    style=4;unsigned int request=test_request_save(&menu);pump(8);
    REQUIRE(test_save_status(&menu,request)==1);
    const int size=(int)strlen(disk[0]),read=reads;
    if(which==77){
        storage_closed=1;pump(4);
        style=3;request=test_request_save(&menu);pump(8);
        REQUIRE(test_save_status(&menu,request)==0);REQUIRE(!FM_cardioActive);
        storage_closed=0;(void)x70_settings_schedule();pump(8);
        REQUIRE(test_save_status(&menu,request)==1);REQUIRE(strstr(disk[0],"\"teenage\""));REQUIRE(reads==read);
        return 0;
    }
    for(int length=0;length<=size;length++){
        style=style==4?3:4;request=test_request_save(&menu);tick();
        struct FM_CardioJob *job=FM_cardioActive;
        REQUIRE(job&&job->op==FM_CARDIO_WRITE_AT);
        memcpy(disk[0],job->buffer,(size_t)(length<job->length?length:job->length));
        storage_closed=1;job->status=FM_CARDIO_INTERRUPTED;job->state=FM_CARDIO_FAILED;FM_cardioActive=0;
        for(int i=0;i<4;i++){(void)x70_settings_schedule();tick();}
        REQUIRE(test_save_status(&menu,request)==0);REQUIRE(!FM_cardioActive);
        storage_closed=0;(void)x70_settings_schedule();pump(8);
        REQUIRE(test_save_status(&menu,request)==1);
        REQUIRE(strstr(disk[0],style==4?"\"eva01\"":"\"teenage\""));REQUIRE(strstr(disk[0],"\"keep\""));
    }
    REQUIRE(reads==read);REQUIRE(iso==FUJIMOD_BINDING_ISO);
    return 0;
}
int main(int argc,char **argv){unsigned int generation,next;int which=argc>1?atoi(argv[1]):0;
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
 if(which>=65&&which<=72)return named_scenario(which,argc>2?argv[2]:NULL);
#endif
 exists[0]=1;strcpy(disk[0],"{\"controls\":{\"dial\":{\"exposure_compensation_dial\":{\"action\":\"iso\"}}},\"absent\":{\"answer\":\"keep\"}}");
 if(which==37)return boot_registration();
 if(which==39)return registration_after_screen_on();
#ifdef XPP_UI_MODE_PLAY
 if(which==75)return play_window();
#endif
 if(which==73||which==74)return partial_round_trip(which,argc>2?argv[2]:NULL);
 x70_settings_runtime.booted=1;
 if(which==2||which==78)strcpy(disk[0],"{\"controls\":{\"dial\":{\"exposure_compensation_dial\":{\"action\":\"iso\"}}},}");
 if(which==3)strcpy(disk[0],"{\"controls\":{\"dial\":{}},\"menu\":{\"style\":\"typo\"}}");
 if(which==5)exists[0]=0;
 if(which==10)strcpy(disk[0],"{\"controls\":null}");
 if(which==8)strcpy(disk[0],"{\"controls\":{\"dial\":{\"exposure_compensation_dial\":{\"action\":\"iso\"}},\"function\":{\"selector_up\":\"select_recipe\"},\"quick_menu\":{\"16\":\"select_recipe\"}}}");
 if(which>=15&&which<=20)return card_change(which);
 if(which==76||which==77)return camera_sleep(which);
 if(which==36){
   REQUIRE(!x70_settings_start(&controls,300));REQUIRE(!x70_settings_start(&menu,300));pump(8);
   REQUIRE(event_count==2);REQUIRE(event_file==&menu);
   event_count=0;style=3;test_request_save(&menu);
   REQUIRE(event_count==1);REQUIRE(event_file==&menu);pump(20);REQUIRE(event_count==1);
   strcpy(b,"{}");REQUIRE(x70_settings_parse(&menu,2)>=0);REQUIRE(event_count==2);REQUIRE(event_file==&menu);
   strcpy(b,"bad");REQUIRE(x70_settings_parse(&menu,3)<0);REQUIRE(event_count==2);
   style=4;FM_NativeSettingsPublish(&menu);REQUIRE(event_count==3);REQUIRE(event_file==&menu);
   return 0;
 }
 if(which==40){
   /* An idle session schedules no further run after its documents load. */
   REQUIRE(!x70_settings_start(&controls,300));REQUIRE(!x70_settings_start(&menu,300));pump(8);
   REQUIRE(x70_settings_loaded(&controls));REQUIRE(x70_settings_loaded(&menu));
   REQUIRE(!x70_settings_host_pending());x70_settings_host_reset_schedules();pump(100);
   REQUIRE(x70_settings_host_schedules()==0);REQUIRE(!x70_settings_host_pending());
   return 0;
 }
 if(which==41)return many_owners();
#ifdef FM_SETTINGS_HOST_XP5
 if(which==80){
  /* Power off: outside shooting mode a pending save is finished before the flush returns. */
  REQUIRE(!boot());FM_PowerOffStarting_emit();REQUIRE(!sleeps);
  /* C_REC has stopped by then and reads 0; a restart flush does not take that. */
  ui_current_operation_status[70]=0;
  frame_policy.field_ce08=5;style=3;(void)test_request_save(&menu);pump(8);REQUIRE(!writes);
  /* Never without the SD card. */
  storage_closed=1;FM_PowerOffStarting_emit();REQUIRE(!sleeps&&!writes);storage_closed=0;
  FM_PowerOffStarting_emit();
  REQUIRE(sleeps>0&&!FM_NativeSettingsSavePending()&&strstr(disk[0],"teenage"));
  REQUIRE(x70_settings_runtime.period_ms==300);
  return 0;
 }
 if(which==81){
  /* A save that cannot progress delays power off only up to the limit. */
  REQUIRE(!boot());frame_policy.field_ce08=5;style=3;stalled=1;(void)test_request_save(&menu);
  FM_PowerOffStarting_emit();
  REQUIRE(sleeps==POWER_OFF_POLLS&&FM_NativeSettingsSavePending()&&x70_settings_runtime.period_ms==300);
  /* The gate closed with it: the save waits as before. */
  pump(8);REQUIRE(FM_NativeSettingsSavePending()&&!writes);
  return 0;
 }
 if(which==82){
   /* The camera restart flush: outside shooting mode a save waits, and the flush lets it out. */
   FM_Event_dispatchState(__start_fm_ev_FM_BootSettings,__stop_fm_ev_FM_BootSettings);
   strcpy(disk[0],card_a);REQUIRE(!boot());
   REQUIRE(restart_flush&&restart_flush()==0);
   frame_policy.field_ce08=5;style=3;generation=test_request_save(&menu);pump(8);
   REQUIRE(test_save_status(&menu,generation)==0&&!writes);
   REQUIRE(restart_flush()>0);pump(8);
   REQUIRE(restart_flush()==0);REQUIRE(test_save_status(&menu,generation)==1&&strstr(disk[0],"teenage"));
   /* A busy camera still holds the save off, and the gate closes again by itself. */
   ui_current_operation_status[70]=1;style=4;generation=test_request_save(&menu);
   REQUIRE(restart_flush()>0);pump(30);ui_current_operation_status[70]=4;pump(8);
   REQUIRE(test_save_status(&menu,generation)==0&&writes==1);
   /* A save that fails during the flush is reported once. */
   write_failure=1;REQUIRE(restart_flush()>0);pump(8);
   /* Calling the flush again only while the save is still pending keeps its one report. */
   if(test_save_status(&menu,generation)>=0)REQUIRE(restart_flush()>0);
   pump(24);
   REQUIRE(test_save_status(&menu,generation)<0);
   REQUIRE(restart_flush()<0);REQUIRE(restart_flush()==0);
   return 0;
 }
#endif
 if(which==64){
   /* A card from a body with profile copies carries c1..c7. A body without
    * them reads its current values and leaves the other sections alone. */
   strcpy(disk[0],"{\"controls\":{\"dial\":{\"exposure_compensation_dial\":{\"action\":\"iso\"}}},\"menu\":{\"style\":\"eva01\"},\"stock_choices\":{\"current\":{\"values\":[{\"setting\":\"image_quality\",\"value\":\"ultra_fine\"}]},\"c1\":{\"values\":[{\"setting\":\"image_quality\",\"value\":\"ultra_fine_raw\"}]},\"c7\":{\"values\":[]}}}");
   REQUIRE(!x70_settings_start(&x70_stock_choice_settings,300));REQUIRE(!x70_settings_start(&controls,300));REQUIRE(!x70_settings_start(&menu,300));pump(8);
   REQUIRE(iso==FUJIMOD_BINDING_ISO);REQUIRE(style==4);REQUIRE(x70_settings_loaded(&x70_stock_choice_settings));
   REQUIRE(stock_choice_storage_count()==1);
   REQUIRE(!strcmp(stock_choice_storage_setting(0),"image_quality"));
   REQUIRE(!strcmp(stock_choice_storage_value(0),"ultra_fine"));
   generation=test_request_save(&x70_stock_choice_settings);pump(8);
   REQUIRE(test_save_status(&x70_stock_choice_settings,generation)==1);
   REQUIRE(strstr(disk[0],"\"c1\"")==0);REQUIRE(strstr(disk[0],"eva01")!=0);
   REQUIRE(strstr(disk[0],"exposure_compensation_dial")!=0);
   return 0;
 }
 if(which==83){
   /* A choice value longer than X70_STOCK_CHOICE_VALUE_MAX: its section is
    * refused, every other section loads, and a save elsewhere writes the
    * section back byte for byte. */
   char name[X70_STOCK_CHOICE_VALUE_MAX+2],section[256];
   memset(name,'v',sizeof name-1);name[sizeof name-1]=0;
   for(int excess=1;excess>=0;excess--){
     name[X70_STOCK_CHOICE_VALUE_MAX+excess]=0;
     snprintf(section,sizeof section,"{\"values\":[{\"setting\":\"image_quality\",\"value\":\"ultra_fine\"},{\"setting\":\"film_simulation_movie\",\"value\":\"%s\"}]}",name);
     if(excess){
       snprintf(disk[0],sizeof disk[0],"{\"menu\":{\"style\":\"eva01\"},\"stock_choices\":{\"current\":%s}}",section);
       REQUIRE(!x70_settings_start(&x70_stock_choice_settings,300));REQUIRE(!x70_settings_start(&controls,300));REQUIRE(!x70_settings_start(&menu,300));pump(8);
       REQUIRE(style==4&&menu.io.applied>=0);
       REQUIRE(x70_stock_choice_settings.io.applied==-22&&stock_choice_storage_count()==0);
       iso=FUJIMOD_BINDING_ISO;generation=test_request_save(&controls);pump(8);
       REQUIRE(test_save_status(&controls,generation)==1);
       REQUIRE(strstr(disk[0],section)&&strstr(disk[0],"eva01")&&strstr(disk[0],"exposure_compensation_dial"));
     }else{
       /* The longest name that fits loads beside the others. */
       char whole[300];int length=snprintf(whole,sizeof whole,"{\"current\":%s}",section);
       REQUIRE(!stock_choice_storage_parse(whole,length,0)&&stock_choice_storage_count()==2);
       REQUIRE(!strcmp(stock_choice_storage_value(0),"ultra_fine")&&!strcmp(stock_choice_storage_value(1),name));
     }
   }
   return 0;
 }
 if(which==53){
   strcpy(disk[0],card_a);REQUIRE(!boot());
   REQUIRE(style==2&&iso==FUJIMOD_BINDING_ISO);
   strcpy(disk[0],card_b);
   struct x70_settings_file *const owners[]={&menu};
   REQUIRE(FM_SettingsRequestRefresh(owners,1)==0);
   REQUIRE(FM_SettingsRefreshStatus(&menu)==0);
   style=3;generation=test_request_save(&menu);
   pump(16);
   REQUIRE(FM_SettingsRefreshStatus(&menu)==1);
   REQUIRE(style==3&&menu.io.loads==2);
   REQUIRE(iso==FUJIMOD_BINDING_ISO&&controls.io.loads==1);
   REQUIRE(test_save_status(&menu,generation)==1);
   REQUIRE(!strstr(disk[0],"exposure_compensation_dial"));
   REQUIRE(strstr(disk[0],"teenage"));
   return 0;
 }
 if(which==54){
   const char *nested="\"extra\\u002dkey\"  : [ 1, {\"brace\":\"}\"} ]";
   snprintf(disk[0],sizeof disk[0],"{\"controls\":{\"d\\u0069al\":{},%s},\"menu\":\"future\"}",nested);
   REQUIRE(!boot());
   REQUIRE(menu.io.applied<0);
   iso=FUJIMOD_BINDING_ISO;generation=test_request_save(&controls);pump(8);
   REQUIRE(test_save_status(&controls,generation)==1);
   REQUIRE(strstr(disk[0],nested));
   REQUIRE(strstr(disk[0],"\"menu\": \"future\""));
   REQUIRE(!strstr(disk[0],"d\\u0069al"));
   return 0;
 }
 if(which==55){
   const char prefix[]="{\"menu\":{\"style\":\"cupertino\"},\"unknown\":\"";
   memcpy(disk[0],prefix,sizeof prefix-1);
   memset(disk[0]+sizeof prefix-1,'x',8200);
   strcpy(disk[0]+sizeof prefix-1+8200,"\"}");
   menu.decode=decode_menu_after_busy;
   REQUIRE(!boot());REQUIRE(style==2);
   style=4;generation=test_request_save(&menu);pump(8);
   REQUIRE(test_save_status(&menu,generation)==-28);
   REQUIRE(!writes&&!temp_writes&&!deletes);
   REQUIRE(strlen(disk[0])==sizeof prefix-1+8202);
   return 0;
 }
 if(which==56||which==57){
   strcpy(disk[0],card_a);
   REQUIRE(!x70_settings_start(&controls,300));REQUIRE(!x70_settings_start(&menu,300));
   if(which==57){pump(1);REQUIRE(FM_Cardio_busy());}
   style=3;generation=test_request_save(&menu);
   pump(16);
   REQUIRE(style==3&&iso==FUJIMOD_BINDING_ISO);
   REQUIRE(x70_settings_loaded(&menu));
   REQUIRE(test_save_status(&menu,generation)==1);
   REQUIRE(strstr(disk[0],"teenage")&&strstr(disk[0],"exposure_compensation_dial"));
   return 0;
 }
 if(which==58){
   REQUIRE(!boot());style=3;
   generation=test_request_save(&menu);
   REQUIRE(x70_json_file_check("{}",2,tick_inside_document)>=0);
   REQUIRE(test_save_status(&menu,generation)==0);
   pump(8);
   REQUIRE(test_save_status(&menu,generation)==1);
   return 0;
 }
 if(which==94||which==95){
   /* Stock waits to close the SD card and the settings were never read: 94 the save is for this SD card,
    * 95 for the one before it. */
   struct FM_NativeSettingsTicket ticket={0};
   strcpy(disk[0],card_a);
   REQUIRE(!x70_settings_start(&menu,300));
   x70_settings_draining=1;
   style=3;FM_NativeSettingsRequestSave(&menu,&ticket);
   if(which==95)epoch++;
   sd_card_closing=1;
   pump(100);
   REQUIRE(!FM_NativeSettingsSavePending()&&!reads&&!writes);
   REQUIRE(FM_NativeSettingsAskTicket(&ticket).failure==(which==94?FM_SETTINGS_STORAGE:FM_SETTINGS_STALE_MEDIUM));
   FM_NativeSettingsReleaseTicket(&ticket);
   return 0;
 }
 if(which==96){
   /* C_REC has stopped at power off: a save waits for it, and the wait for the SD card's close lets it out. */
   strcpy(disk[0],card_a);REQUIRE(!boot());
   ui_current_operation_status[70]=0;
   style=3;generation=test_request_save(&menu);
   pump(30);REQUIRE(FM_NativeSettingsSavePending()&&!writes);
   sd_card_closing=1;
   pump(8);REQUIRE(!FM_NativeSettingsSavePending()&&test_save_status(&menu,generation)==1);
   return 0;
 }
 if(which==91||which==92||which==93){
   /* Stock waits to close the SD card: every save ends, whatever the SD card does. 91 its write
    * fails, 92 its file cannot be read and the retries end, 93 it cannot start at all. */
   struct FM_NativeSettingsTicket ticket={0};
   strcpy(disk[0],card_a);
   if(which==92)read_failures=1000;
   REQUIRE(!x70_settings_start(&menu,300));
   if(which!=92){pump(8);REQUIRE(x70_settings_loaded(&menu));}
   write_failure=which==91;
   if(which==93)x70_settings_draining=1;
   style=3;FM_NativeSettingsRequestSave(&menu,&ticket);
   sd_card_closing=1;
   int runs=0;
   while(FM_NativeSettingsSavePending()&&runs<2000){pump(1);++runs;}
   REQUIRE(runs<100);
   REQUIRE(FM_NativeSettingsAskTicket(&ticket).state==FM_SETTINGS_SAVE_FAILED);
   REQUIRE(FM_NativeSettingsAskTicket(&ticket).failure==(which==92?FM_SETTINGS_CODEC:FM_SETTINGS_STORAGE));
   REQUIRE(!strcmp(disk[0],card_a));
   FM_NativeSettingsReleaseTicket(&ticket);
   /* Awake again, the next save is made. */
   sd_card_closing=write_failure=read_failures=x70_settings_draining=0;
   generation=test_request_save(&menu);pump(60);
   REQUIRE(which==92||test_save_status(&menu,generation)==1);
   return 0;
 }
 if(which==90){
   /* SETTINGS.JSN fails, then AF.JSN saves well and fails: each document
    * reports its own failure once, until it saves well itself. */
   REQUIRE(!x70_settings_start(&controls,300));
   static char af_document[X70_SETTINGS_DOCUMENT_BYTES];
   menu.filename="AF.JSN";menu.document_text=af_document;menu.section="experimental";REQUIRE(!x70_settings_start(&menu,300));pump(8);
   write_failure=1;iso=0;(void)test_request_save(&controls);pump(24);
   const int shared=x70_settings_runtime.not_saved;REQUIRE(shared);
   write_failure=0;style=2;generation=test_request_save(&menu);pump(16);
   REQUIRE(test_save_status(&menu,generation)==1&&x70_settings_runtime.not_saved==shared);
   write_failure=1;style=3;(void)test_request_save(&menu);pump(24);
   const int both=x70_settings_runtime.not_saved;REQUIRE((both&shared)==shared&&both!=shared);
   FM_SettingsNotSavedShown(shared);REQUIRE(x70_settings_runtime.not_saved==(both&~shared));
   FM_SettingsNotSavedShown(both);
   iso=7;(void)test_request_save(&controls);pump(24);REQUIRE(!x70_settings_runtime.not_saved);
   write_failure=0;generation=test_request_save(&controls);pump(24);REQUIRE(test_save_status(&controls,generation)==1);
   write_failure=1;iso=0;(void)test_request_save(&controls);pump(24);REQUIRE(x70_settings_runtime.not_saved==shared);
   return 0;
 }
 if(which==59){
   struct FM_NativeSettingsTicket first={0},second={0},failed={0},retry={0};
   REQUIRE(!boot());
   style=3;FM_NativeSettingsRequestSave(&menu,&first);
   style=4;FM_NativeSettingsRequestSave(&menu,&second);
   struct FM_SettingsTicketResult first_request=FM_NativeSettingsAskTicket(&first);
   struct FM_SettingsTicketResult second_request=FM_NativeSettingsAskTicket(&second);
   REQUIRE(first_request.state==FM_SETTINGS_SAVE_PENDING);
   REQUIRE(FM_NativeSettingsSavePending());
   REQUIRE(first_request.medium==second_request.medium&&first_request.medium);
   REQUIRE(first_request.requested<second_request.requested);
   pump(16);
   struct FM_SettingsTicketResult answer=FM_NativeSettingsAskTicket(&first);
   REQUIRE(answer.state==FM_SETTINGS_SAVE_SAVED&&answer.requested==first_request.requested);
   REQUIRE(answer.saved==second_request.requested&&writes==1);
   REQUIRE(!FM_NativeSettingsSavePending());

   write_failure=1;style=3;FM_NativeSettingsRequestSave(&menu,&failed);pump(24);
   answer=FM_NativeSettingsAskTicket(&failed);
   REQUIRE(answer.state==FM_SETTINGS_SAVE_FAILED&&answer.failure==FM_SETTINGS_STORAGE);
   REQUIRE(x70_settings_runtime.not_saved==1);
   write_failure=0;FM_NativeSettingsRequestSave(&menu,&retry);pump(16);
   REQUIRE(!x70_settings_runtime.not_saved);
   answer=FM_NativeSettingsAskTicket(&failed);
   REQUIRE(answer.state==FM_SETTINGS_SAVE_SAVED&&answer.saved==FM_NativeSettingsAskTicket(&retry).saved);
   REQUIRE(FM_NativeSettingsAskTicket(&first).saved==second_request.requested);
   REQUIRE(saved_events==3);
   FM_NativeSettingsReleaseTicket(&failed);FM_NativeSettingsReleaseTicket(&second);
   FM_NativeSettingsReleaseTicket(&first);FM_NativeSettingsReleaseTicket(&retry);
   REQUIRE(!menu.tickets&&!failed.owner);
   return 0;
 }
 if(which==60){
   struct FM_NativeSettingsTicket stale={0},absent={0},saved={0};
   REQUIRE(!boot());style=3;
   FM_NativeSettingsRequestSave(&menu,&stale);
   card=0;FM_NativeSettingsRequestSave(&menu,&absent);
   REQUIRE(FM_NativeSettingsAskTicket(&absent).failure==FM_SETTINGS_NO_MEDIUM);
   REQUIRE(FM_NativeSettingsAskTicket(&stale).failure==FM_SETTINGS_STALE_MEDIUM);
   pump(4);card=1;pump(8);style=4;
   FM_NativeSettingsRequestSave(&menu,&saved);pump(16);
   REQUIRE(FM_NativeSettingsAskTicket(&saved).state==FM_SETTINGS_SAVE_SAVED);
   REQUIRE(FM_NativeSettingsAskTicket(&absent).failure==FM_SETTINGS_NO_MEDIUM);
   REQUIRE(FM_NativeSettingsAskTicket(&stale).failure==FM_SETTINGS_STALE_MEDIUM);
   REQUIRE(writes==1);
   FM_NativeSettingsReleaseTicket(&stale);FM_NativeSettingsReleaseTicket(&absent);
   FM_NativeSettingsReleaseTicket(&saved);
   return 0;
 }
 if(which==61){
   struct FM_NativeSettingsStamp initial,current;
   REQUIRE(!boot());
   REQUIRE(FM_NativeSettingsReadStamp(&menu,&initial));
   style=4;FM_NativeSettingsPublish(&menu);
   REQUIRE(!FM_NativeSettingsCheckStamp(&menu,initial));
   REQUIRE(FM_NativeSettingsReadStamp(&menu,&current));
   REQUIRE(current.medium==initial.medium&&current.revision>initial.revision);
   epoch++;pump(8);
   REQUIRE(!FM_NativeSettingsCheckStamp(&menu,current));
   REQUIRE(!FM_NativeSettingsSaveOn(&menu,current.medium));
   pump(8);REQUIRE(!writes&&!FM_NativeSettingsSavePending());
   return 0;
 }
 if(which==62||which==63){
   struct FM_NativeSettingsTicket ticket={0};
   if(which==62)menu.capture=&style_capture;
   REQUIRE(!boot());
   style=3;FM_NativeSettingsRequestSave(&menu,&ticket);
   style=4;FM_NativeSettingsPublish(&menu);
   pump(16);
   const struct FM_SettingsTicketResult answer=FM_NativeSettingsAskTicket(&ticket);
   if(which==62){
     REQUIRE(answer.state==FM_SETTINGS_SAVE_SAVED&&writes==1);
     REQUIRE(strstr(disk[0],"teenage")&&!strstr(disk[0],"eva01"));
   }else{
     REQUIRE(answer.state==FM_SETTINGS_SAVE_FAILED&&answer.failure==FM_SETTINGS_STALE_REVISION);
     REQUIRE(!writes&&!temp_writes);
   }
   REQUIRE(style==4);
   FM_NativeSettingsReleaseTicket(&ticket);
   return 0;
 }
 if(which==84){
   /* Commit OFF before the initial read can restore the default ON. */
   REQUIRE(FM_recAutoSend==1);
   strcpy(disk[0],"{\"save_data\":{\"date_folders\":true,\"raw_crop_file\":false}}");
   REQUIRE(!x70_settings_start(&save_data_settings,300));
   tick();REQUIRE(FM_Cardio_busy());
   FM_saveData_recAutoSendChanged(0);
   generation=test_request_save(&save_data_settings);
   pump(20);
   REQUIRE(test_save_status(&save_data_settings,generation)==1);
   REQUIRE(!FM_recAutoSend&&save_data_date_folders&&!save_data_raw_crop_file);
   puts(disk[0]);
   FM_saveData_recAutoSendChanged(1);
   generation=test_request_save(&save_data_settings);
   pump(20);
   REQUIRE(test_save_status(&save_data_settings,generation)==1);
   REQUIRE(FM_recAutoSend==1);
   puts(disk[0]);return 0;
 }
 if(which>=42&&which<=47){
   exists[0]=which!=44&&which!=45;
   strcpy(disk[0],"{\"save_data\":{\"date_card_name\":false,\"raw_crop_file\":false}}");
   REQUIRE(!x70_settings_start(&save_data_settings,300));
   if(which&1){tick();REQUIRE(FM_Cardio_busy());}
   save_data_date_folders=1;FM_saveData_dateFoldersChanged(1);
   generation=test_request_save(&save_data_settings);
   if(which>=46){
     save_data_date_folders=0;FM_saveData_dateFoldersChanged(0);
     generation=test_request_save(&save_data_settings);
   }
   pump(20);
   REQUIRE(x70_settings_loaded(&save_data_settings));
   REQUIRE(save_data_date_folders==(which<46));
   REQUIRE(save_data_date_card_name==(which==44||which==45));
   REQUIRE(save_data_raw_crop_file==(which==44||which==45));
   REQUIRE(test_save_status(&save_data_settings,generation)==1);
   REQUIRE(writes==1);puts(disk[0]);return 0;
 }
 if(which==48||which==49){
   REQUIRE(!x70_settings_start(&save_data_settings,300));tick();
   REQUIRE(FM_Cardio_busy());
   save_data_date_folders=1;FM_saveData_dateFoldersChanged(1);
   generation=test_request_save(&save_data_settings);
   card=0;pump(4);REQUIRE(test_save_status(&save_data_settings,generation)<0);
   strcpy(disk[0],"{\"save_data\":{\"date_card_name\":false,\"raw_crop_file\":false}}");
   if(which==49){
     FM_saveData_rawCropFileChanged(1);
     generation=test_request_save(&save_data_settings);
   }
   card=1;pump(20);
   REQUIRE(x70_settings_loaded(&save_data_settings));
   REQUIRE(save_data_date_folders==0);REQUIRE(save_data_date_card_name==0);
   REQUIRE(save_data_raw_crop_file==0);
   REQUIRE(!writes&&!temp_writes&&!deletes);
   if(which==49)
     REQUIRE(test_save_status(&save_data_settings,generation)==NO_MEDIUM);
   return 0;
 }
 if(which==50||which==51){
   strcpy(disk[0],"{\"save_data\":{\"date_card_name\":false,\"raw_crop_file\":false}}");
   REQUIRE(!x70_settings_start(&save_data_settings,300));
   if(which==50){
     /* Decoder runs between the native menu store and changed callback. */
     save_data_date_folders=1;pump(8);
     REQUIRE(save_data_date_folders==0);
     FM_saveData_dateFoldersChanged(1);
     (void)test_request_save(&save_data_settings);
   }else{
     inject_save_data_edit=1;pump(2);
     REQUIRE(!inject_save_data_edit);
     REQUIRE(!x70_settings_loaded(&save_data_settings));
     REQUIRE(save_data_settings.io.errors==0);
   }
   pump(20);
   REQUIRE(x70_settings_loaded(&save_data_settings));
   REQUIRE(save_data_date_folders==1);
   REQUIRE(save_data_date_card_name==0);REQUIRE(save_data_raw_crop_file==0);
   REQUIRE(writes==1);puts(disk[0]);return 0;
 }
 /* Only its complete sections are in RAM, so its text proves nothing after a
  * sleep: asked to, the document is read again, and a repair is seen. */
 if(which==78){REQUIRE(!x70_settings_start(&controls,300));pump(8);
  REQUIRE(iso==FUJIMOD_BINDING_ISO&&x70_settings_runtime.salvaged==1&&!watched->content);
  strcpy(disk[0],"{\"controls\":{\"dial\":{\"exposure_compensation_dial\":{\"action\":\"off\"}}}}");
  const int before=reads;pump(8);REQUIRE(reads==before);
  watched_again(watched);pump(8);REQUIRE(reads==before+1&&watched->content&&iso!=FUJIMOD_BINDING_ISO);
  pump(8);REQUIRE(reads==before+1&&!writes);return 0;}
 if(which>=24)return safety(which,argc>2?argv[2]:"");
 if(which==21||which==22){
   /* A storage failure of the boot read is reported at once, so owners never
    * wait; the document is reread with backoff. Saves wait for the reread,
    * and a change made meanwhile survives it. */
   read_failures=which==21?3:100;
   REQUIRE(!x70_settings_start(&controls,300));REQUIRE(!x70_settings_start(&menu,300));pump(3);
   REQUIRE(reads==1);REQUIRE(!x70_settings_loaded(&controls));REQUIRE(x70_settings_load_status(&controls)==-5);
   {const struct FM_SettingsLoadStatus load=FM_NativeSettingsLoadStatus(&controls);REQUIRE(load.state==FM_SETTINGS_LOAD_STORAGE&&load.first_attempt_finished&&load.retries_pending&&!load.values_from_medium);}
   REQUIRE(iso==7);REQUIRE(controls.io.last_error==-5);
   style=3;generation=test_request_save(&menu);pump(1);
   REQUIRE(test_save_status(&menu,generation)==0);REQUIRE(writes==0);
   pump(60);
   if(which==21){
     REQUIRE(reads==4);REQUIRE(x70_settings_loaded(&controls));REQUIRE(x70_settings_load_status(&menu)==1);
     REQUIRE(iso==FUJIMOD_BINDING_ISO);REQUIRE(style==3);REQUIRE(controls.io.last_error==0);
     REQUIRE(test_save_status(&menu,generation)==1);REQUIRE(writes==1);
     puts(disk[0]);return 0;
   }
   /* Bounded: one read and four rereads; then the held save fails. */
   REQUIRE(reads==5);REQUIRE(!x70_settings_loaded(&controls));REQUIRE(x70_settings_load_status(&controls)==-5);
   REQUIRE(iso==7);REQUIRE(test_save_status(&menu,generation)<0);
   pump(200);REQUIRE(reads==5);REQUIRE(writes==0);
   return 0;
 }
 if(which==23){
   /* A card swapped between two settings ticks is still a new card: the
    * media epoch moved although a card is mounted at every tick. */
   strcpy(disk[0],card_a);
   REQUIRE(!x70_settings_start(&controls,300));REQUIRE(!x70_settings_start(&menu,300));pump(8);
   REQUIRE(style==2);REQUIRE(iso==FUJIMOD_BINDING_ISO);
   style=0;generation=test_request_save(&menu);
   epoch++;strcpy(disk[0],card_b);pump(8);
   REQUIRE(test_save_status(&menu,generation)<0);
   REQUIRE(style==4);REQUIRE(iso!=FUJIMOD_BINDING_ISO);REQUIRE(writes==0);REQUIRE(!strcmp(disk[0],card_b));
   return 0;
 }
 REQUIRE(!x70_settings_start(&controls,300));
 if(which==8){REQUIRE(!x70_settings_start(&functions,300));REQUIRE(!x70_settings_start(&quick,300));}
 if(which==9){struct x70_settings_file overlap=controls;overlap.section="controls";REQUIRE(x70_settings_start(&overlap,300)==-17);overlap.section="controls.dial.extra";REQUIRE(x70_settings_start(&overlap,300)==-17);overlap.section="controls..bad";REQUIRE(x70_settings_start(&overlap,300)==-22);return 0;}
 if(which==3)REQUIRE(!x70_settings_start(&menu,300));
 if(which==6||which==12){static char af_document[X70_SETTINGS_DOCUMENT_BYTES];menu.filename="AF.JSN";menu.document_text=af_document;menu.section="experimental";REQUIRE(!x70_settings_start(&menu,300));}
 if(which==13){
   pump(1);complete(); /* Completed target read is waiting for the settings work. */
   REQUIRE(x70_json_file_check("{}",2,tick_inside_document)>=0);
   REQUIRE(iso==7);REQUIRE(controls.io.loads==0);REQUIRE(controls.io.errors==0);
   pump(2);REQUIRE(iso==FUJIMOD_BINDING_ISO);REQUIRE(controls.io.loads==1);REQUIRE(controls.io.errors==0);
   return 0;
 }
 pump(8);
 if(which==14){
   controls.ready=ready;pump(100);
   REQUIRE(readiness_calls==0);
   generation=test_request_save(&controls);pump(8);
   REQUIRE(readiness_calls>0);REQUIRE(test_save_status(&controls,generation)==1);
   return 0;
 }
 if(which==12){
   unsigned int af_generation;
   style=2;af_generation=test_request_save(&menu);x70_settings_tick(&menu);
   REQUIRE(FM_Cardio_busy());iso=0;generation=test_request_save(&controls);
   complete(); /* AF is done before the timer visits SETTINGS first. */
   tick();pump(16);
   REQUIRE(test_save_status(&menu,af_generation)==1);
   REQUIRE(test_save_status(&controls,generation)==1);
   /* Requery the cached documents through the real section decoder. */
   controls.registered=menu.registered=1;iso=7;style=0;(void)x70_settings_schedule();pump(1);
   REQUIRE(iso==0);REQUIRE(style==2);
   puts(disk[1]);puts(disk[0]);return 0;
 }
 if(which==11){unsigned int before=FM_Log_state->count;REQUIRE(before==2);pump(1000);REQUIRE(FM_Log_state->count==before);
   generation=test_request_save(&controls);pump(8);REQUIRE(test_save_status(&controls,generation)==1);
   REQUIRE(FM_Log_state->count==before+3);REQUIRE(FM_Log_record(FM_Log_state,before)->event==SettingsSave_Request);
   REQUIRE(FM_Log_record(FM_Log_state,before+1)->event==SettingsSave_Begin);REQUIRE(FM_Log_record(FM_Log_state,before+2)->event==SettingsSave_End);
   REQUIRE(FM_Log_record(FM_Log_state,before+2)->invocation==FM_Log_record(FM_Log_state,before+1)->sequence);
   before=FM_Log_state->count;pump(1000);REQUIRE(FM_Log_state->count==before);return 0;}
 if(which==10){REQUIRE(iso==7);REQUIRE(controls.io.applied==-22);return 0;}
 if(which==7){iso=0;REQUIRE(!x70_settings_start(&menu,300));pump(1);REQUIRE(iso==0);REQUIRE(style==5);return 0;}
 /* A malformed document keeps its complete sections, and saves work again. */
 if(which==2){REQUIRE(iso==FUJIMOD_BINDING_ISO);REQUIRE(x70_settings_runtime.salvaged==1);REQUIRE(writes==0);generation=test_request_save(&controls);pump(8);REQUIRE(test_save_status(&controls,generation)==1);puts(disk[0]);return 0;}
 if(which==3){REQUIRE(iso==0);REQUIRE(style==1);}
 REQUIRE((which==5)==(FM_NativeSettingsLoadStatus(&controls).state==FM_SETTINGS_LOAD_DOCUMENT_MISSING));
 if(which==5)REQUIRE(iso==0);else if(which!=3)REQUIRE(iso==FUJIMOD_BINDING_ISO);
 iso=0;generation=test_request_save(&controls);
 if(which==1)write_failure=1; /* fails three times: two retries */
 if(which==4){tick();iso=FUJIMOD_BINDING_ISO;next=test_request_save(&controls);pump(1);REQUIRE(test_save_status(&controls,next)==0);pump(16);REQUIRE(test_save_status(&controls,next)==1);}
 else pump(which==1?24:8);
 if(which==1){REQUIRE(test_save_status(&controls,generation)<0);REQUIRE(controls.io.save_request==1);write_failure=0;generation=test_request_save(&controls);pump(8);}
 REQUIRE(test_save_status(&controls,generation)==1);
 if(which==6){style=2;generation=test_request_save(&menu);pump(8);REQUIRE(test_save_status(&menu,generation)==1);puts(disk[1]);}
 puts(disk[0]);return 0;
}
