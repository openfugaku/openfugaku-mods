/* Load a section's text and check how it is saved back, or that it is refused. */
#include <assert.h>
#include <string.h>
#include "x70_settings.h"

static void accept(struct x70_settings_file *section, const char *text, const char *saved)
{
    char output[96];
    struct x70_json_writer writer = X70_JSON_WRITER(output, sizeof output);
    assert(section->decode(text, (int)strlen(text)) == 1);
    assert(section->encode(&writer) == 0);
    assert(x70_json_finish(&writer) == (int)strlen(saved));
    assert(!strcmp(output, saved));
}

static void refuse(struct x70_settings_file *section, const char *text)
{
    assert(section->decode(text, (int)strlen(text)) == -22);
}
