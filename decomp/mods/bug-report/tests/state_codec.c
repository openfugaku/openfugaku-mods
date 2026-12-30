#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "state.h"
#include "x70_json.h"
#include "../report.h"

static report_state_t state, base;
static char output[REPORT_JSON], report[REPORT_JSON];
#define COUNT(a) (sizeof (a) / sizeof (a)[0])
static void fill(char *s, unsigned int size) { memset(s, '"', size - 1); s[size - 1] = 0; }

/* At the settings owner cap with every field at its longest and escaped,
 * the full section copies overflow state.json; without them (collect.c's
 * fallback) the state still fits. */
static void owner_cap(void)
{
    unsigned int i;
    json_defaults_report_state(&state);
    state.shortcut_enabled = 1;
    state.ui_mode = state.ui_state = INT32_MIN;
    fill(state.log_cutoff, sizeof state.log_cutoff);
    state.settings.n = COUNT(state.settings.items);
    for (i = 0; i < COUNT(state.settings.items); ++i) {
        report_state_settings_item_t *item = &state.settings.items[i];
        fill(item->filename, sizeof item->filename);
        fill(item->section, sizeof item->section);
        fill(item->requested, sizeof item->requested);
        fill(item->completed, sizeof item->completed);
        fill(item->failed, sizeof item->failed);
        item->status = item->error = INT32_MIN;
        fill(item->last_section_json, sizeof item->last_section_json);
    }
    state.active_callbacks.n = COUNT(state.active_callbacks.items);
    for (i = 0; i < COUNT(state.active_callbacks.items); ++i) {
        report_state_active_callbacks_item_t *item = &state.active_callbacks.items[i];
        item->context = item->kind = item->input = INT32_MIN;
        fill(item->owner, sizeof item->owner);
        fill(item->callback, sizeof item->callback);
        fill(item->invocation, sizeof item->invocation);
    }
    assert(json_write_report_state(&state, report, sizeof report) < 0);
    for (i = 0; i < state.settings.n; ++i) state.settings.items[i].last_section_json[0] = 0;
    assert(json_write_report_state(&state, report, sizeof report) >= 0);
}
static void emit(const report_state_t *inherited)
{
    struct x70_json_writer writer=X70_JSON_WRITER(output,sizeof output);
    assert(json_emit_report_state(&state,inherited,&writer)==0);
    assert(x70_json_finish(&writer)>=0);
    puts(output);
}

int main(void)
{
    unsigned int i;
    memset(&state,0xa5,sizeof state);
    json_defaults_report_state(&state);
    for (i=0;i<sizeof state;++i) assert(((unsigned char *)&state)[i]==0);
    emit(0);
    state.ui_mode=3;
    state.settings.n=1;
    strcpy(state.settings.items[0].filename,"MENU.TXT");
    state.settings.items[0].status=-28;
    state.active_callbacks.n=2;
    strcpy(state.active_callbacks.items[0].owner,"menu");
    emit(0);
    base=state;
    state.ui_mode=4;
    state.settings.items[0].status=0;
    emit(&base);
    state.settings.n=sizeof state.settings.items/sizeof state.settings.items[0]+1;
    struct x70_json_writer writer=X70_JSON_WRITER(output,sizeof output);
    assert(json_emit_report_state(&state,0,&writer)<0);
    owner_cap();
    return 0;
}
