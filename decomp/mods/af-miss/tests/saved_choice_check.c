/* AF MISS's section (../af_miss.c): the number it writes, the {"position": "before_press"} it once wrote, and values
 * that are neither, which leave the choice alone. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../af_miss.c"

/* No card here. */
int x70_settings_start(struct x70_settings_file *file, int period)
{
    (void)file;
    return period;
}
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket)
{
    (void)file;
    (void)ticket;
}

static int load(const char *text) { return af_miss_setting.decode(text, (int)strlen(text)); }

int main(void)
{
    static const struct { const char *text; int choice; } read[] = {
        {"{\"value\":0}", STOCK}, {"{\"value\":1}", BEFORE_PRESS},
        {"{\"position\":\"stock\"}", STOCK}, {"{\"position\":\"before_press\"}", BEFORE_PRESS},
    };
    static const char *const refused[] = {
        "{\"position\":\"before\"}", "{\"position\":1}", "{\"value\":2}", "{\"value\":\"before_press\"}", "{}", "",
        "{\"position\":\"before_press\",\"value\":0}",
    };
    struct x70_json_writer writer = X70_JSON_WRITER(af_miss_setting.buffer, af_miss_setting.buffer_size);
    int i;

    for (i = 0; i < (int)(sizeof read / sizeof *read); ++i) {
        FM_AfMiss_position = -1;
        assert(load(read[i].text) == 1 && FM_AfMiss_position == read[i].choice);
    }
    /* The last one was read by its old name: it is written as the number. */
    assert(!af_miss_setting.encode(&writer) && x70_json_finish(&writer) > 0);
    assert(!strcmp(af_miss_setting.buffer, "{\"value\":1}"));
    for (i = 0; i < (int)(sizeof refused / sizeof *refused); ++i)
        if (load(refused[i]) >= 0 || FM_AfMiss_position != BEFORE_PRESS) {
            fprintf(stderr, "read: %s\n", refused[i]);
            return 1;
        }
    return 0;
}
