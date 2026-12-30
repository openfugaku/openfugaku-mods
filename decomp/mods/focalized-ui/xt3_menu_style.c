/* MENU STYLE on the X-Processor 4 bodies: STOCK or X100VI, kept in the "menu" section of FUJIMOD/SETTINGS.JSN on
 * the SD card ({"style": "stock" | "x100vi"}); missing or unknown reads as
 * FOCALIZED_XT3_STYLE_DEFAULT, which the menu also opens in before the settings are read. */
#include "x70mod.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_json_choices.h"
#include "xt3_menu_style.h"

static int xt3_style = FOCALIZED_XT3_STYLE_DEFAULT;
static char settings_buffer[32];
/* The saved names, by style. */
static const char *const style_names[FOCALIZED_XT3_STYLES] = {"stock", "x100vi"};
static const char *const style_labels[FOCALIZED_XT3_STYLES] = {"STOCK", "X100VI"};

static int style_decode(const char *text, int length)
{
    jsmntok_t tokens[5];
    struct x70_json json;
    if (x70_json_parse(&json, text, length, tokens, 5) || tokens[0].type != JSMN_OBJECT) return -22;
    xt3_style = FOCALIZED_XT3_STYLE_DEFAULT;
    (void)x70_json_enum(&json, "style", style_names, FOCALIZED_XT3_STYLES, &xt3_style);
    return 1;
}

static int style_encode(struct x70_json_writer *w)
{
    x70_json_text(w, "{\"style\":\"");
    x70_json_text(w, style_names[xt3_style]);
    x70_json_text(w, "\"}");
    return w->error ? -28 : 0;
}

FM_NATIVE_SETTINGS_SECTION(xt3_menu_style_settings, WHEN_READY, "menu",
                           style_decode, style_encode, settings_buffer, sizeof settings_buffer, 0);

int Focalized_xt3StyleGet(void)
{
    return xt3_style < Focalized_xt3StyleCount() ? xt3_style : FOCALIZED_XT3_STYLE_STOCK;
}

const char *Focalized_xt3StyleLabel(int style)
{
    return style_labels[style >= 0 && style < FOCALIZED_XT3_STYLES ? style : 0];
}

void Focalized_xt3StyleSet(int style)
{
    if (style < 0 || style >= Focalized_xt3StyleCount()) style = FOCALIZED_XT3_STYLE_STOCK;
    if (style == xt3_style) return;
    xt3_style = style;
    FM_NativeSettingsRequestSave(&xt3_menu_style_settings, 0);
}
