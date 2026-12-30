#include "fm_settings_video_bitrate.h"
#include "fm_json_choices.h"
#include "x70_json.h"

/* The names of video_bitrate.schema.json and video_bitrate_4k.schema.json, in
 * choice order. lib/json's choice codec reads and writes both sections: a
 * generated parser and writer for each does not fit the X70. */
static const char *const fhd_names[] = {
    "stock", "12mbps", "16mbps", "24mbps", "50mbps", "72mbps", "100mbps",
};
static const char *const uhd_names[] = {"stock", "130mbps", "160mbps", "200mbps"};
#define CHOICE(names) {"bitrate", names, sizeof (names) / sizeof (names)[0], 0, 0}
static const struct FM_JsonChoice fhd = CHOICE(fhd_names);
static const struct FM_JsonChoice uhd = CHOICE(uhd_names);

static bool decode(const char *text, size_t length, const struct FM_JsonChoice *field, int *choice)
{
    jsmntok_t tokens[3];
    struct x70_json json;
    int saved;
    if (x70_json_parse(&json, text, (int)length, tokens, 3) ||
        FM_JsonReadChoices(&json, field, 1, &saved))
        return false;
    *choice = saved;
    return true;
}

bool FM_VideoBitrateDecode(const char *text, size_t length, int *choice)
{
    return decode(text, length, &fhd, choice);
}

int FM_VideoBitrateEncode(int choice, struct x70_json_writer *writer)
{
    return FM_JsonWriteChoices(writer, &fhd, 1, &choice);
}

bool FM_VideoBitrate4kDecode(const char *text, size_t length, int *choice)
{
    return decode(text, length, &uhd, choice);
}

int FM_VideoBitrate4kEncode(int choice, struct x70_json_writer *writer)
{
    return FM_JsonWriteChoices(writer, &uhd, 1, &choice);
}
