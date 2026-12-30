/* The "hud-layout" settings section, {"layout": "Stock" | "Phone"}: the
 * settings read and the boot copy hint (boot_copy.c) decode it alike. */
#include "fm_json.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "hud_layout.h"

volatile int hud_layout_phone = HUD_LAYOUT_PHONE;

int hud_layout_value(const char *text, int length)
{
    jsmntok_t tokens[3];
    struct x70_json json;
    char value[8];
    int phone = HUD_LAYOUT_PHONE, keys = 0, t;
    if (x70_json_parse(&json, text, length, tokens, 3) || tokens[0].type != JSMN_OBJECT)
        return -22;
    if ((t = x70_json_find(&json, 0, "layout")) >= 0) {
        if (x70_json_string(&json, t, value, sizeof value) < 0 || (phone = hud_layout_parse(value)) < 0)
            return -22;
        ++keys;
    }
    if (keys != tokens[0].size)
        return -22;
    return phone;
}

static char settings_buffer[32];

static int hud_layout_decode(const char *text, int length)
{
    int phone = hud_layout_value(text, length);
    if (phone < 0)
        return phone;
    hud_layout_phone = phone;
    return 1;
}

static int hud_layout_encode(struct x70_json_writer *w)
{
    int phone = hud_layout_phone;
    if (phone != HUD_LAYOUT_STOCK && phone != HUD_LAYOUT_PHONE)
        return -1;
    x70_json_text(w, phone == HUD_LAYOUT_PHONE ? "{}" : "{\"layout\":\"Stock\"}");
    return w->error ? -28 : 0;
}
FM_NATIVE_SETTINGS_SECTION(hud_layout_settings, WHEN_READY, "hud-layout", hud_layout_decode, hud_layout_encode,
                           settings_buffer, sizeof settings_buffer, 0);
