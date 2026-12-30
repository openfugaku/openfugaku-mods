#include <assert.h>
#include <string.h>
#include "fm_look_order.h"
#include "../settings.h"

static unsigned int publications;
static void chrome_chosen(void) { ++publications; }

static void load(const char *text, int result)
{
    unsigned int before = publications;
    assert(color_chrome_settings.decode(text, (int)strlen(text)) == result);
    assert(publications == before + (result == 1));
}

static void expect_saved(const char *expected)
{
    char output[64];
    struct x70_json_writer writer = X70_JSON_WRITER(output, sizeof output);
    assert(color_chrome_settings.encode(&writer) == 0);
    assert(x70_json_finish(&writer) >= 0);
    assert(!strcmp(output, expected));
}

int main(void)
{
    assert(!strcmp(color_chrome_settings.section, "color-chrome"));
#if FM_STILL_COLOR_STOCK_EFFECT
    load("{\"blue\":\"strong\"}", 1);
    load("{\"effect\":\"weak\"}", -22);
    load("{\"effect\":\"off\",\"blue\":\"weak\"}", -22);
    expect_saved("{\"blue\":\"strong\"}");
#else
    load("{\"blue\":\"strong\",\"effect\":\"weak\"}", 1);
    load("{\"effect\":\"strong\",\"blue\":\"bad\"}", -22);
    assert(color_chrome_effect == X70_CHROME_WEAK);
    expect_saved("{\"effect\":\"weak\",\"blue\":\"strong\"}");
#endif
    load("{\"other\":\"off\"}", -22);
    load("{\"blue\":1}", -22);
    load("{\"blue\":\"bad\"}", -22);
    load("[]", -22);
    assert(color_chrome_blue == X70_CHROME_STRONG);
    load("{}", 1);
    expect_saved("{}");
    load("{\"blue\":\"weak\"}", 1);
    expect_saved("{\"blue\":\"weak\"}");
    load("{\"blue\":\"off\"}", 1);
    expect_saved("{}");
    color_chrome_blue = X70_CHROME_LEVELS;
    struct x70_json_writer writer = X70_JSON_WRITER(settings_buffer, sizeof settings_buffer);
    assert(color_chrome_settings.encode(&writer) == -1);
    assert(writer.length == 0);
    return 0;
}
