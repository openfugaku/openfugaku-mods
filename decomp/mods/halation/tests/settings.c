#include <assert.h>
#include <string.h>
#include "../settings.h"

static unsigned int publications;

static void halation_chosen(void)
{
    ++publications;
}

static void load(const char *text, int result)
{
    unsigned int before = publications;
    assert(halation_settings.decode(text, (int)strlen(text)) == result);
    assert(publications == before + (result == 1));
}

static void expect_saved(const char *expected)
{
    char output[96];
    struct x70_json_writer writer = X70_JSON_WRITER(output, sizeof output);
    assert(halation_settings.encode(&writer) == 0);
    assert(x70_json_finish(&writer) >= 0);
    assert(!strcmp(output, expected));
}

int main(void)
{
    const char saved[] = "{\"strength\":\"ultra\",\"color\":\"red\",\"size\":\"large\""
#if FM_HALATION_HALF
        ",\"speed\":\"full\""
#endif
        "}";
    assert(!strcmp(halation_settings.section, "halation"));
    assert(halation_settings.buffer_size == 96);
    load(saved, 1);
    expect_saved(saved);
    load("{\"strength\":\"bad\"}", -22);
    load("{\"color\":1}", -22);
    load("{\"strength\":\"weak\",\"size\":\"bad\"}", -22);
    load("{\"speed\":\"slow\"}", -22);
    load("{\"speed\":\"fast\",\"unknown\":1}", -22);
#if FM_HALATION_HALF
    assert(halation_speed == HALATION_FULL);
#else
    load("{\"speed\":\"full\"}", -22);
    load("{\"speed\":\"fast\"}", -22);
#endif
    assert(halation_strength == X70_HALO_ULTRA);
    assert(halation_color == X70_HALO_RED);
    assert(halation_size == X70_HALO_SIZE_LARGE);
    expect_saved(saved);
    load("{}", 1);
    assert(halation_strength == X70_HALO_OFF);
    assert(halation_color == X70_HALO_WARM);
    assert(halation_size == X70_HALO_SIZE_REALISTIC);
    expect_saved("{}");
    /* A file with SOURCE and ULTRA (an X-Pro3's) is read everywhere: kept with the glow light, the nearest look with
     * lib/halation's own. */
    load("{\"strength\":\"weak\",\"color\":\"source\",\"size\":\"ultra\"}", 1);
#if FM_STILL_LIGHT_GLOW
    assert(halation_color == X70_HALO_SOURCE);
    assert(halation_size == X70_HALO_SIZE_ULTRA);
    expect_saved("{\"strength\":\"weak\",\"color\":\"source\",\"size\":\"ultra\"}");
#else
    assert(halation_color == X70_HALO_NEUTRAL);
    assert(halation_size == X70_HALO_SIZE_LARGE);
    expect_saved("{\"strength\":\"weak\",\"color\":\"neutral\",\"size\":\"large\"}");
#endif
#if FM_HALATION_HALF
    assert(halation_speed == HALATION_FAST);
    load("{\"speed\":\"full\"}", 1);
    expect_saved("{\"speed\":\"full\"}");
    load("{\"speed\":\"fast\"}", 1);
    expect_saved("{}");
#endif
#if FM_STILL_LIGHT_DISCS
    load("{\"strength\":\"red-light\"}", 1);
    assert(halation_strength == HALATION_RED_LIGHT);
    expect_saved("{\"strength\":\"red-light\"}");
#else
    load("{\"strength\":\"red-light\"}", -22);
#endif
    return 0;
}
