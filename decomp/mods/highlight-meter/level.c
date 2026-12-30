/* HIGHLIGHT METERING: where HIGHLIGHT places the brightest region, on the
 * bodies that offer the choice (X-Pro3 2.00 first). LOW (the default) is the
 * GR III placement, 2 EV above middle gray, just under clipping; HIGH places it
 * at middle gray, as a spot meter on it would (gr.c). Saved as
 * {"level": "high"} in section "highlight_meter". */
#include "meter.h"
#if FM_PHOTOMETRY_CHOICES_LEVEL
#include "fm_action_declare.h"
#include "fm_json.h"
#include "fm_menu_declare.h"
#include "x70_json.h"
#include "x70_settings.h"

volatile int highlight_gr_level = HIGHLIGHT_GR_LEVEL_LOW;

static const struct FM_ActionChoiceDeclaration level_choices[] = {
    {"LOW", HIGHLIGHT_GR_LEVEL_LOW, 0, "low"},
    {"HIGH", HIGHLIGHT_GR_LEVEL_HIGH, 0, "high"},
};

/* An absent or empty section keeps LOW. */
static int level_decode(const char *text, int length)
{
    struct x70_json json;
    jsmntok_t tokens[4];
    int at, size;
    const char *word;
    if (length <= 0) return 1;
    if (x70_json_parse(&json, text, length, tokens, 4) < 0 || tokens[0].type != JSMN_OBJECT) return -22;
    if ((at = x70_json_find(&json, 0, "level")) < 0) return 1;
    if (tokens[at].type != JSMN_STRING) return -22;
    word = text + tokens[at].start;
    size = tokens[at].end - tokens[at].start;
    if (size == 4 && word[0] == 'h' && word[1] == 'i' && word[2] == 'g' && word[3] == 'h')
        highlight_gr_level = HIGHLIGHT_GR_LEVEL_HIGH;
    else if (size == 3 && word[0] == 'l' && word[1] == 'o' && word[2] == 'w')
        highlight_gr_level = HIGHLIGHT_GR_LEVEL_LOW;
    else return -22;
    return 1;
}

static int level_encode(struct x70_json_writer *writer)
{
    x70_json_text(writer, highlight_gr_level == HIGHLIGHT_GR_LEVEL_HIGH ?
                  "{\"level\":\"high\"}" : "{\"level\":\"low\"}");
    return writer->error ? -22 : 0;
}

static char level_buffer[48];
FM_NATIVE_SETTINGS_SECTION(highlight_level_settings, WHEN_READY, "highlight_meter",
                           level_decode, level_encode, level_buffer, sizeof level_buffer, 0);

FM_ACTION(highlight_level, .label = "HIGHLIGHT METERING", .value = &highlight_gr_level,
          FM_CHOICES(level_choices), .settings = &highlight_level_settings);
FM_MENU(highlight_level, VALUE(highlight_level));
FM_MENU_ATTACH(highlight_level, IN(shooting));
#endif
