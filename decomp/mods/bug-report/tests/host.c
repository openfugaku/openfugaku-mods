const char report_firmware[]="x70-110";
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../report.h"
#include "fm_log.h"
#include "fm_tasks.h"
#include "fm_memory_guard.h"
const char report_commit[41]="0123456789012345678901234567890123456789";
const int report_build_dirty=0;
volatile unsigned int report_visible,report_loading,report_loading_presented;
int kernel_timed_sleep_task(int ms){return ms;}
static FILE *output;
static int fail_write,storage_calls,screen_reads,no_clock;
static unsigned char screen_row[1440];
static unsigned char live[262145];
static char *state_scratch;
static int state_serializations;
static const char state_json[]="{\"ui_mode\":3,\"settings\":[]}";
bool FM_Tasks_wake(FM_TaskId task){return task!=0;}
int report_storage_open(void){output=fopen(report_path,"wb");return output?0:-5;}
int report_storage_write(const void *data,unsigned int size)
{
    if(!fail_write&&!storage_calls++)memset(live+16384,0x55,sizeof live-16384);
    return fail_write?-5:fwrite(data,1,size,output)==size?0:-5;
}
int report_storage_close(int failed){(void)failed;return fclose(output)?-5:0;}
void report_ui_ready(void){}
int report_ui_loading(void){if(screen_reads)abort();return 1;}
void report_ui_progress(void){}
void report_capture_time(char *out){strcpy(out,no_clock?"":"2026-10-26T13:24:35");}
void report_screen_latch(void){}
void report_screen_prepare(void){}
void report_screen_release(void){screen_reads=0;}
static unsigned int read_screen(unsigned int offset,const void **out)
{
    screen_reads++;memset(screen_row,(offset/1440)&255,sizeof screen_row);*out=screen_row;
    return offset?1440:66;
}
void report_screen_add(void)
{
    report_add("screen.bmp",screen_row,66+1440*480);
    report_files[report_file_count-1].read=read_screen;
}
/* Model the staging budget left after allowing for the collected state and
 * log in the X70 release image's contiguous spare memory. */
void *x70_spare_memory_reserve(unsigned int bytes,unsigned int alignment)
{
    (void)alignment;
    return bytes <= 160*1024 ? malloc(bytes) : 0;
}
void x70_spare_memory_release(void *storage){free(storage);}
int report_collect_reserve(void){return 0;}
void report_collect_release(void){}
void FM_MemoryGuard_check(void){}
static unsigned int read_state_json(unsigned int offset,const void **out)
{
    unsigned int remaining;
    if(!offset){memcpy(state_scratch,state_json,sizeof state_json);state_serializations++;}
    if(offset>=sizeof state_json-1)return 0;
    *out=state_scratch+offset;remaining=(unsigned int)(sizeof state_json-1)-offset;
    return remaining>7?7:remaining;
}
void report_collect(char *json_scratch,unsigned int json_scratch_size)
{
    if(json_scratch_size<sizeof state_json)abort();
    state_scratch=json_scratch;
    memcpy(state_scratch,state_json,sizeof state_json); /* Size preflight; report_run reuses this buffer. */
    report_add("logs/ui.bin","stock log",9);memset(live,0xaa,sizeof live);report_add("live.bin",live,sizeof live);
    report_add_reader("state.json",sizeof state_json-1,read_state_json);
    report_add("unavailable.bin",0,10);
}

int main(int argc,char **argv){
 if(argc<2)return 1;
 no_clock=argc>2;strcpy(report_path,argv[1]);report_worker=112;
 /* Tap: owned while held, a pair on release before the deadline. */
 if(report_hold(0,0)!=REPORT_HOLD_UP||report_hold(1,100)!=REPORT_HOLD_OWNED||
    report_hold(1,100+REPORT_HOLD_MS-1)!=REPORT_HOLD_OWNED||report_hold(0,100+REPORT_HOLD_MS-1)!=REPORT_HOLD_TAP)return 2;
 /* Hold: fires once at the deadline, then owns the contact until release.
  * The millisecond clock may wrap during the hold. */
 if(report_hold(1,0xfffffff0u)!=REPORT_HOLD_OWNED||report_hold(1,REPORT_HOLD_MS-0x11u)!=REPORT_HOLD_OWNED||
    report_hold(1,REPORT_HOLD_MS-0x10u)!=REPORT_HOLD_FIRE||report_hold(1,REPORT_HOLD_MS*4)!=REPORT_HOLD_OWNED||
    report_hold(0,REPORT_HOLD_MS*4)!=REPORT_HOLD_OWNED||report_hold(0,REPORT_HOLD_MS*5)!=REPORT_HOLD_UP)return 3;
 /* A new press times from its own start. */
 if(report_hold(1,10)!=REPORT_HOLD_OWNED||report_hold(1,9+REPORT_HOLD_MS)!=REPORT_HOLD_OWNED||
    report_hold(1,10+REPORT_HOLD_MS)!=REPORT_HOLD_FIRE||report_hold(0,11+REPORT_HOLD_MS)!=REPORT_HOLD_OWNED)return 4;
 /* The deadline passes between the last held scan and the release scan. */
 if(report_hold(1,20)!=REPORT_HOLD_OWNED||report_hold(1,19+REPORT_HOLD_MS)!=REPORT_HOLD_OWNED||
    report_hold(0,20+REPORT_HOLD_MS)!=REPORT_HOLD_FIRE||report_hold(0,30+REPORT_HOLD_MS)!=REPORT_HOLD_UP)return 7;
 report_enabled=1;report_request();report_run();if(report_phase!=REPORT_DONE||report_error||report_bytes!=report_total_bytes)return 5;
 printf("%u %u %u %d\n",report_bytes,report_total_bytes,report_write_count,state_serializations);
 strcpy(report_path,"/dev/null");fail_write=1;report_request();report_run();return report_phase==REPORT_FAILED&&report_error==-5?0:6;
}
