#include "fm_settings_sunset_flash.h"
#include "fm_json_choices.h"
#include "x70_json.h"

/* The names of sunset_flash.schema.json, in its order. */
static const char *const on_names[] = {"off", "on"};
static const char *const level_names[FM_SUNSET_FLASH_LEVELS] = {"+2/3", "+1/3", "auto", "-1/3", "-2/3", "-1"};
static const struct FM_JsonChoice fields[] = {
    {"sunset_flash", on_names, 2, 0, 0},
    {"background", level_names, FM_SUNSET_FLASH_LEVELS, FM_SUNSET_FLASH_LEVEL_DEFAULT, 0},
};
enum { FIELDS = sizeof fields / sizeof fields[0] };

bool FM_SunsetFlashDecode(const char *text, size_t length, struct FM_SunsetFlashSettings *settings)
{
    jsmntok_t tokens[1 + 2 * FIELDS];
    struct x70_json json;
    int values[FIELDS];
    if (x70_json_parse(&json, text, (int)length, tokens, sizeof tokens / sizeof tokens[0]) ||
        FM_JsonReadChoices(&json, fields, FIELDS, values))
        return false;
    settings->on = values[0];
    settings->level = values[1];
    return true;
}

int FM_SunsetFlashEncode(const struct FM_SunsetFlashSettings *settings, struct x70_json_writer *writer)
{
    const int values[FIELDS] = {settings->on, settings->level};
    return FM_JsonWriteChoices(writer, fields, FIELDS, values);
}
