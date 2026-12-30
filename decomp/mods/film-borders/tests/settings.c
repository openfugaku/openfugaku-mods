/* The saved choices of FILM BORDERS and NEGATIVE with the real JSON parser and writer. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../settings.h"
#include "saved.h"

static int chosen;
static void borders_chosen(void) { ++chosen; }

/* No settings worker is started by this codec check. */
int x70_settings_start(struct x70_settings_file *file, int period)
{
    (void)file;
    return period == 300 ? 0 : -1;
}

static void state(int enabled, int style, int frame)
{
    assert(borders_enabled == enabled && borders_style == style && borders_frame == frame);
}

int main(void)
{
#if FM_FILM_EFFECTS_ONE_ROW
    char text[24];
    assert(!strcmp(borders_settings.section, "film_borders"));
    for (int value = 1; value <= FM_BORDER_STYLES; ++value) {
        snprintf(text, sizeof text, "{\"value\":%d}", value);
        accept(&borders_settings, text, text);
        state(1, value - 1, 0);
    }
    refuse(&borders_settings, "{\"value\":6}");
    refuse(&borders_settings, "{\"value\":-1}");
    refuse(&borders_settings, "{\"value\":\"off\"}");
    refuse(&borders_settings, "{}");
    state(1, FM_BORDER_CONVERSION, 0);
    accept(&borders_settings, "{\"value\":0}", "{\"value\":0}");
    state(0, FM_BORDER_CONVERSION, 0);
    assert(chosen == FM_BORDER_STYLES + 1);
#else
    static const char *const refused[] = {
        "{\"borders\":\"Maybe\"}", "{\"style\":\"Polaroid\"}", "{\"frame\":0}", "{\"frame\":37}",
        "{\"borders\":\"on\",\"other\":1}", "[]", "{\"borders\":\"On\"}", "{\"borders\":\"ON\"}",
        "{\"borders\":\"Off\"}", "{\"style\":\"Thin\"}", "{\"style\":\"conversion \"}",
    };
    assert(!strcmp(borders_settings.section, "film-borders"));
    accept(&borders_settings, "{\"borders\":\"on\",\"style\":\"instant\",\"frame\":7}",
           "{\"borders\":\"on\",\"style\":\"instant\",\"frame\":7}");
    state(1, FM_BORDER_INSTANT, 7);
    accept(&borders_settings, "{\"style\":\"thin\"}", "{\"style\":\"thin\"}");
    accept(&borders_settings, "{\"borders\":\"off\",\"style\":\"conversion\"}", "{\"style\":\"conversion\"}");
    state(0, FM_BORDER_CONVERSION, 0);
    accept(&borders_settings, "{\"borders\":\"on\",\"style\":\"slide\"}", "{\"borders\":\"on\",\"style\":\"slide\"}");
    for (unsigned int i = 0; i < sizeof refused / sizeof *refused; ++i)
        refuse(&borders_settings, refused[i]);
    state(1, FM_BORDER_SLIDE, 0);
    accept(&borders_settings, "{}", "{}");
    state(0, FM_BORDER_NEGATIVE, 0);
    assert(chosen == 5);
    borders_frame = 37;
    char output[96];
    struct x70_json_writer writer = X70_JSON_WRITER(output, sizeof output);
    assert(borders_settings.encode(&writer) == -1);
#endif
    return 0;
}
