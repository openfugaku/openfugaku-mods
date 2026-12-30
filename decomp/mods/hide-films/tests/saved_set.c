/* Exercise registration through the stock picker entry point, where the camera lists stock films only. */
#include "../hide_films.c"
#include "x70_json.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct x70_settings_file *owner;
static int feature_hidden;
static unsigned int starts;
static unsigned int feature_starts;

void fm_features_start(void)
{
    ++feature_starts;
}

int fm_feature_hidden(unsigned int key)
{
    assert(key == FM_FEATURE_KEY);
    return feature_hidden;
}

int x70_settings_start(struct x70_settings_file *file, int period)
{
    assert(period == 300 && !owner);
    assert(!strcmp(file->filename, "SETTINGS.JSN") && !strcmp(file->section, "hide_films"));
    owner = file;
    owner->registered = 1;
    ++starts;
    return 0;
}

static int load(const char *value)
{
    return owner->decode(value, (int)strlen(value));
}

static void check_save(const char *expected)
{
    char output[384];
    struct x70_json_writer writer = X70_JSON_WRITER(output, sizeof output);
    assert(owner->encode(&writer) == 0);
    assert(x70_json_finish(&writer) >= 0);
    assert(!strcmp(output, expected));
}

int main(void)
{
    const char *all = "{\"hidden\":[\"provia\",\"velvia\",\"astia\",\"classic_chrome\",\"reala_ace\","
        "\"pro_neg_hi\",\"pro_neg_std\",\"classic_neg\",\"nostalgic_neg\",\"eterna\","
        "\"eterna_bleach_bypass\",\"acros\",\"monochrome\",\"sepia\"]}";
    const uint32_t all_mask = (1u << 0) | (1u << 3) | (1u << 1) | (1u << 14) | (1u << 17) |
        (1u << 13) | (1u << 12) | (1u << 15) | (1u << 16) | (1u << 18) | (1u << 19) |
        (1u << 20) | (1u << 7) | (1u << 5);
    assert(starts == 0 && feature_starts == 0);
    assert(FM_StockFilmHiddenKeys() == 0);
    assert(starts == 1 && feature_starts == 1);
    assert(FM_StockFilmHiddenKeys() == 0);
    assert(starts == 1 && feature_starts == 1);
    check_save("{}");
    static const struct {
        const char *name;
        unsigned int key;
    } cases[] = {
        {"provia", 0}, {"velvia", 3}, {"astia", 1}, {"classic_chrome", 14},
        {"reala_ace", 17}, {"pro_neg_hi", 13}, {"pro_neg_std", 12}, {"classic_neg", 15},
        {"nostalgic_neg", 16}, {"eterna", 18}, {"eterna_bleach_bypass", 19},
        {"acros", 20}, {"monochrome", 7}, {"sepia", 5},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        char one[64];
        int n = snprintf(one, sizeof one, "{\"hidden\":[\"%s\"]}", cases[i].name);
        assert(n > 0 && (size_t)n < sizeof one);
        assert(load(one) >= 0);
        assert(FM_StockFilmHiddenKeys() == (1u << cases[i].key));
        check_save(one);
    }
    assert(load("{\"hidden\":[\"classic\\u005fchrome\"]}") >= 0);
    assert(FM_StockFilmHiddenKeys() == (1u << 14));
    check_save("{\"hidden\":[\"classic_chrome\"]}");

    assert(load(all) >= 0);
    assert(FM_StockFilmHiddenKeys() == all_mask);
    check_save(all);
    feature_hidden = 1;
    assert(FM_StockFilmHiddenKeys() == 0 && starts == 1);
    check_save(all);
    feature_hidden = 0;
    assert(FM_StockFilmHiddenKeys() == all_mask);

    static const char *const invalid[] = {
        "{\"hidden\":[\"acros_r\"]}", "{\"hidden\":[\"acros\",\"acros\"]}",
        "{\"hidden\":[20]}", "{\"hidden\":\"acros\"}", "{\"visible\":[]}",
    };
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        assert(load(invalid[i]) < 0);
        assert(FM_StockFilmHiddenKeys() == all_mask);
    }
    assert(load("{}") >= 0);
    assert(FM_StockFilmHiddenKeys() == 0);
    assert(load("{\"hidden\":[]}") >= 0);
    check_save("{}");
    assert(starts == 1 && feature_starts == 1);
    puts("HIDE FILMS startup, saved-set, and feature gate checks passed");
}
