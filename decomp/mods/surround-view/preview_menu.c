/* The values of the painted preview (overlay.c), which stand apart from the saved picture's. */
#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_capture_formats.h"
#include "fm_menu_declare.h"
#include "fm_screen_rows.h"
#include "fm_json.h"
#include "x70_json.h"

#if FM_SCREEN_PAINTS_ROWS
extern volatile int FM_Surround_aspect;
static const struct FM_ActionChoiceDeclaration preview_aspect_options[] = {
    {"OFF", FM_CAPTURE_OFF, 0, "off"},
    FM_CAPTURE_CHOICES
    {"AUTO", FM_SURROUND_AUTO_ASPECT, 0, "auto"},
};
/* Persist the option name so adding a preset cannot move AUTO or CUSTOM. */
static char preview_bytes[32];

static int decode_preview(const char *text, int length)
{
    struct x70_json doc;
    jsmntok_t tokens[3];
    if (x70_json_parse(&doc, text, length, tokens, 3) ||
        tokens[0].type != JSMN_OBJECT || tokens[0].size != 1)
        return -22;
    int value = x70_json_find(&doc, 0, "value");
    if (value < 0 || tokens[value].type != JSMN_STRING) return -22;
    for (unsigned int i = 0; i < sizeof preview_aspect_options / sizeof *preview_aspect_options; ++i) {
        const struct FM_ActionChoiceDeclaration *option = &preview_aspect_options[i];
        if (FM_JsonStringEquals(text + tokens[value].start, tokens[value].end - tokens[value].start,
                                option->name)) {
            __atomic_store_n(&FM_Surround_aspect, option->value, __ATOMIC_RELAXED);
            return 1;
        }
    }
    return -22;
}

static int encode_preview(struct x70_json_writer *writer)
{
    unsigned int value = __atomic_load_n(&FM_Surround_aspect, __ATOMIC_RELAXED);
    if (value >= sizeof preview_aspect_options / sizeof *preview_aspect_options) return -22;
    x70_json_text(writer, "{\"value\":\"");
    x70_json_text(writer, preview_aspect_options[value].name);
    x70_json_text(writer, "\"}");
    return writer->error ? -28 : 0;
}

FM_NATIVE_SETTINGS_SECTION(preview_aspect_setting, WHEN_READY, "preview_aspect", decode_preview, encode_preview,
                           preview_bytes, sizeof preview_bytes, 0);

FM_ACTION(preview_aspect, .label = "ASPECT PREVIEW",
          .value = &FM_Surround_aspect, FM_CHOICES(preview_aspect_options), .settings = &preview_aspect_setting);
FM_MENU(preview_aspect, VALUE(preview_aspect));
FM_MENU_ATTACH(preview_aspect, OPTIONAL(IN(fujimod_page)), ORDER(23));

extern volatile int FM_Surround_zoom;
static const struct FM_ActionChoiceDeclaration preview_zoom_options[] = {
    FM_CAPTURE_ZOOMS(FM_CAPTURE_ZOOM_CHOICE)
    {"AUTO", 5, 0, "auto"},
};
FM_CHOICE_SETTING(preview_zoom_setting, "preview_zoom", FM_Surround_zoom, preview_zoom_options);
FM_ACTION(preview_zoom, .label = "ZOOM PREVIEW",
          .value = &FM_Surround_zoom, FM_CHOICES(preview_zoom_options), .settings = &preview_zoom_setting);
FM_MENU(preview_zoom, VALUE(preview_zoom));
FM_MENU_ATTACH(preview_zoom, OPTIONAL(IN(fujimod_page)), ORDER(24));

extern volatile int FM_Surround_style;
static const struct FM_ActionChoiceDeclaration preview_surround_options[] = {
    {"BLACK", 0, 0, "black"},
    {"DIM", 1, 0, "dim"},
    {"LINE", 2, 0, "line"},
};
FM_CHOICE_SETTING(preview_surround_setting, "preview_surround", FM_Surround_style, preview_surround_options);
FM_ACTION(preview_surround, .label = "OUTSIDE FRAME DISPLAY",
          .value = &FM_Surround_style, FM_CHOICES(preview_surround_options), .settings = &preview_surround_setting);
FM_MENU(preview_surround, VALUE(preview_surround));
FM_MENU_ATTACH(preview_surround, OPTIONAL(IN(fujimod_page)), ORDER(25));
#endif
