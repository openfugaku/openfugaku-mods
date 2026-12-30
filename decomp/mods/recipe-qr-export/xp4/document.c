/* The document is written field by field: the schema's own emitter covers every recipe setting and costs 7 KB of the
 * code region. tests/xp4_document_check.c reads each document back through the schema's parser. */
#include "document.h"
#include "fm_recipe_codes.h"
#include "x70_json.h"

enum {
    NEEDED = RecipesXp4_FILM | RecipesXp4_DR | RecipesXp4_WB | RecipesXp4_SHIFT | RecipesXp4_COLOR |
             RecipesXp4_HIGHLIGHT_TENTHS | RecipesXp4_SHADOW_TENTHS | RecipesXp4_SHARPNESS | RecipesXp4_NR | RecipesXp4_GRAIN |
             RecipesXp4_CHROME
};

static void text(struct x70_json_writer *out, const char *key, const char *value)
{
    x70_json_text(out, key);
    x70_json_text(out, "\"");
    x70_json_text(out, value);
    x70_json_text(out, "\"");
}

static void number(struct x70_json_writer *out, const char *key, int value)
{
    x70_json_text(out, key);
    x70_json_int(out, value);
}

static void tenths(struct x70_json_writer *out, const char *key, int value)
{
    const int size = value < 0 ? -value : value;
    x70_json_text(out, key);
    if (value < 0) x70_json_text(out, "-");
    x70_json_int(out, size / 10);
    if (size % 10) {
        x70_json_text(out, ".");
        x70_json_int(out, size % 10);
    }
}

int FM_RecipeQr_document(char *out, int capacity, const RecipesXp4_Recipe *settings, const char *name)
{
    static const char *const balances[] = {
        [RecipesXp4_WB_AUTO] = "auto", [RecipesXp4_WB_DAYLIGHT] = "daylight", [RecipesXp4_WB_SHADE] = "shade",
        [RecipesXp4_WB_FLUORESCENT_1] = "fluorescent_1", [RecipesXp4_WB_FLUORESCENT_2] = "fluorescent_2",
        [RecipesXp4_WB_FLUORESCENT_3] = "fluorescent_3", [RecipesXp4_WB_INCANDESCENT] = "incandescent",
        [RecipesXp4_WB_UNDERWATER] = "underwater", [RecipesXp4_WB_CUSTOM_1] = "custom_1",
        [RecipesXp4_WB_CUSTOM_2] = "custom_2", [RecipesXp4_WB_KELVIN] = "kelvin",
        [RecipesXp4_WB_AUTO_WHITE_PRIORITY] = "auto_white_priority",
        [RecipesXp4_WB_AUTO_AMBIENCE_PRIORITY] = "auto_ambience_priority", [RecipesXp4_WB_CUSTOM_3] = "custom_3",
    };
    static const char *const strengths[] = {"off", "weak", "strong"};
    struct x70_json_writer json = X70_JSON_WRITER(out, capacity);
    const char *film = FM_RecipeCode_filmName(settings->film_key);
    int length;

    if ((settings->present & NEEDED) != NEEDED || !film || settings->wb >= sizeof balances / sizeof balances[0] ||
        settings->grain > 2 || settings->chrome > 2 ||
        (settings->wb == RecipesXp4_WB_KELVIN && !(settings->present & RecipesXp4_KELVIN))) return 0;
    x70_json_text(&json, "{\"schema_version\":2,\"name\":");
    x70_json_quote(&json, name, RECIPES_XP4_NAME_MAX + 1);
    text(&json, ",\"film_simulation\":", film);
    text(&json, ",\"dynamic_range\":", settings->dr == 100 ? "dr100" : settings->dr == 200 ? "dr200" :
                                       settings->dr == 400 ? "dr400" : "dr_auto");
    text(&json, ",\"white_balance\":{\"mode\":", balances[settings->wb]);
    if (settings->wb == RecipesXp4_WB_KELVIN) number(&json, ",\"kelvin\":", settings->kelvin);
    number(&json, ",\"shift_red\":", settings->shift_r);
    number(&json, ",\"shift_blue\":", settings->shift_b);
    x70_json_text(&json, "}");
    number(&json, ",\"color\":", settings->color);
    number(&json, ",\"sharpness\":", settings->sharpness);
    number(&json, ",\"noise_reduction\":", settings->nr);
    tenths(&json, ",\"highlight\":", settings->highlight_tenths);
    tenths(&json, ",\"shadow\":", settings->shadow_tenths);
    text(&json, ",\"grain\":{\"roughness\":", strengths[settings->grain]);
    text(&json, ",\"size\":", settings->grain_large ? "large" : "small");
    x70_json_text(&json, "}");
    text(&json, ",\"color_chrome_effect\":", strengths[settings->chrome]);
    x70_json_text(&json, "}");
    length = x70_json_finish(&json);
    return length > 0 ? length : 0;
}
