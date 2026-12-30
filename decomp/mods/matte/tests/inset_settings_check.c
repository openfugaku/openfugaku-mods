/* MATTE's section where the choice is one number (../inset_menu.c): the number it writes, the name the X-S10's first
 * MATTE wrote, and values that are neither, which leave the choice alone. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../inset_menu.c"

volatile int FM_Matte_choice;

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

static int load(const char *text) { return matte_setting.decode(text, (int)strlen(text)); }

static const char *written(void)
{
    struct x70_json_writer writer = X70_JSON_WRITER(matte_setting.buffer, matte_setting.buffer_size);
    assert(!matte_setting.encode(&writer) && x70_json_finish(&writer) > 0);
    return matte_setting.buffer;
}

int main(void)
{
    static const char *const names[] = {"off", "white-thin", "white-medium", "white-thick",
                                        "black-thin", "black-medium", "black-thick"};
    static const char *const refused[] = {
        "{\"value\":7}", "{\"value\":-1}", "{\"value\":\"white\"}", "{\"value\":\"WHITE THIN\"}", "{\"value\":\"1\"}",
        "{\"value\":\"\"}", "{\"value\":true}", "{\"value\":null}", "{\"value\":[1]}", "{\"value\":1.5}", "{}",
        "{\"choice\":1}", "{\"value\":1,\"other\":2}", "[1]", "",
    };
    char text[64];
    int choice, i;

    for (choice = 0; choice < (int)MATTE_INSET_COUNT; ++choice) {
        FM_Matte_choice = -1;
        snprintf(text, sizeof text, "{\"value\":%d}", choice);
        assert(load(text) == 1 && FM_Matte_choice == choice);
        FM_Matte_choice = -1;
        snprintf(text, sizeof text, "{\"value\": \"%s\"}", names[choice]);
        assert(load(text) == 1 && FM_Matte_choice == choice);
        /* Read by name, written as main writes it, and read back. */
        snprintf(text, sizeof text, "{\"value\":%d}", choice);
        assert(!strcmp(written(), text));
        FM_Matte_choice = -1;
        assert(load(text) == 1 && FM_Matte_choice == choice);
    }
    FM_Matte_choice = 5;
    for (i = 0; i < (int)(sizeof refused / sizeof *refused); ++i)
        if (load(refused[i]) >= 0 || FM_Matte_choice != 5) {
            fprintf(stderr, "read: %s\n", refused[i]);
            return 1;
        }
    return 0;
}
