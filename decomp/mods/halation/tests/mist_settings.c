/* MIST FILTER's saved section: names, omitted defaults and refusals. */
#include <assert.h>
#include <string.h>
#include "../mist_settings.h"

static unsigned int publications;

static void mist_chosen(void)
{
    ++publications;
}

static void load(const char *text, int result)
{
    unsigned int before = publications;
    assert(mist_settings.decode(text, (int)strlen(text)) == result);
    assert(publications == before + (result == 1));
}

static void expect_saved(const char *expected)
{
    char output[48];
    struct x70_json_writer writer = X70_JSON_WRITER(output, sizeof output);
    assert(mist_settings.encode(&writer) == 0);
    assert(x70_json_finish(&writer) >= 0);
    assert(!strcmp(output, expected));
}

int main(void)
{
    assert(!strcmp(mist_settings.section, "mist"));
    assert(mist_settings.buffer_size == 48);
    load("{\"type\":\"warm\",\"grade\":\"1/4\"}", 1);
    expect_saved("{\"type\":\"warm\",\"grade\":\"1/4\"}");
    load("{\"grade\":\"1/3\"}", -22);
    load("{\"type\":\"warm\",\"unknown\":1}", -22);
    assert(mist_type == X70_MIST_WARM && mist_grade == 2);
    load("{\"grade\":\"1\"}", 1);
    expect_saved("{\"grade\":\"1\"}");
    load("{}", 1);
    expect_saved("{}");
    return 0;
}
