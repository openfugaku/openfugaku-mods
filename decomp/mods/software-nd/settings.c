/* The saved strength, and on a camera that keeps it, the selection. Runs on menu
 * choices and at POWER off, not per frame: built for size. */
#pragma GCC optimize("Os")
#include "fm_event.h"
#include "x70_settings.h"
#include "fm_json.h"
#include "x70_json.h"
#include "../lib/settings/generated/software_nd.generated.h"
#include "control.h"
#include "strength.h"
static unsigned int loading;
static char buffer[128];
extern struct x70_settings_file software_nd_settings;
void software_nd_settings_changed(void)
{ if(!loading && !software_nd_control_closing() && software_nd_settings.registered)FM_NativeSettingsRequestSave(&software_nd_settings, 0); }
static int decode(const char *text,int length)
{
    settings_software_nd_t candidate;
    int status;
    if(json_parse_settings_software_nd_with_len(text,length,&candidate))return -22;
    /* Initial card I/O can finish after a user has already selected ND.
     * The saved startup preference must not cancel that newer request. */
    if(software_nd_control_closing() ||
       (software_nd_settings.registered==1 && software_nd_touched()))return 1;
    loading=1;
    status=software_nd_load((unsigned int)candidate.strength-1,candidate.selected);
    loading=0;
    return status ? status : 1;
}
static int encode(struct x70_json_writer *writer)
{
    settings_software_nd_t candidate;
    json_defaults_settings_software_nd(&candidate);
    candidate.selected=software_nd_control_persistent_choice()!=0;
    candidate.strength=(settings_software_nd_strength_t)(software_nd_saved_strength()+1);
    return json_emit_settings_software_nd(&candidate,0,writer);
}
FM_NATIVE_SETTINGS_SECTION(software_nd_settings, WHEN_READY, "software_nd", decode, encode, buffer, sizeof buffer, 0);
