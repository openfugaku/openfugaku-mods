/* hud_layout_boot_copy over SD boot copies of SETTINGS.JSN, with the real
 * settings JSON helpers. FM_FEATURE_HIDDEN_DEFAULT comes from the manifest. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "x70_json.h"
#include "x70_settings.h"
#include "hud_layout.h"

static const char *copy;

const char *FM_bootFile(const char *path, uint32_t *length)
{
    assert(!strcmp(path, "FUJIMOD/SETTINGS.JSN"));
    if (!copy)
        return 0;
    *length = (uint32_t)strlen(copy);
    return copy;
}

/* The section starts at screen-on; these checks call its codec directly. */
int x70_settings_start(struct x70_settings_file *file, int delay_ms)
{
    (void)file;
    (void)delay_ms;
    return 0;
}

static int boot(const char *text, int phone)
{
    copy = text;
    hud_layout_phone = phone;
    return hud_layout_boot_copy();
}

/* Anything the hint cannot trust leaves the layout alone for the hold. */
static void refused(const char *text)
{
    assert(boot(text, 1) < 0 && hud_layout_phone == 1);
    assert(boot(text, 0) < 0 && hud_layout_phone == 0);
}

static void check_layout(const char *text, int expected, const char *saved)
{
    char buffer[32] = {0};
    struct x70_json_writer writer = X70_JSON_WRITER(buffer, sizeof buffer);
    assert(hud_layout_settings.decode(text, (int)strlen(text)) == 1);
    assert(hud_layout_phone == expected);
    assert(hud_layout_settings.encode(&writer) == 0);
    assert(!strcmp(buffer, saved));
}

/* Every saved menu choice must round-trip through the actual codec. */
static void check_menu_choices(void)
{
#define HUD_LAYOUT_CHOICE(value, caption, saved, help) {saved, value},
    static const struct { const char *saved; int value; } choices[] = {
        FM_HUD_LAYOUT_CHOICES(HUD_LAYOUT_CHOICE)
    };
#undef HUD_LAYOUT_CHOICE
    char input[32];
    unsigned i;
    assert(HUD_LAYOUT_STOCK == 0 && HUD_LAYOUT_PHONE == 1 && HUD_LAYOUTS == 2);
    for (i = 0; i < sizeof choices / sizeof *choices; ++i) {
        snprintf(input, sizeof input, "{\"layout\":\"%s\"}", choices[i].saved);
        check_layout(input, choices[i].value,
                     choices[i].value == HUD_LAYOUT_PHONE ? "{}" : "{\"layout\":\"Stock\"}");
    }
    assert(hud_layout_parse("StOcK") == HUD_LAYOUT_STOCK);
    assert(hud_layout_parse("pHoNe") == HUD_LAYOUT_PHONE);
    assert(hud_layout_parse("STANDARD") == -1);
    assert(hud_layout_parse("COMPACT") == -1);
    assert(hud_layout_parse("stock extra") == -1);
    assert(hud_layout_parse("") == -1);
}

int main(void)
{
    static char many[8192];
    int n;
    assert(!strcmp(hud_layout_settings.section, "hud-layout"));
    assert(hud_layout_phone == HUD_LAYOUT_PHONE);
    check_menu_choices();
    check_layout("{\"layout\":\"stock\"}", HUD_LAYOUT_STOCK, "{\"layout\":\"Stock\"}");
    const char invalid[] = "{\"layout\":\"COMPACT\"}";
    assert(hud_layout_settings.decode(invalid, sizeof invalid - 1) == -22);
    assert(hud_layout_phone == HUD_LAYOUT_STOCK);
    check_layout("{}", HUD_LAYOUT_PHONE, "{}");
    check_layout("{\"layout\":\"Phone\"}", HUD_LAYOUT_PHONE, "{}");
    /* Decoded STOCK and PHONE, among other sections, with HUD LAYOUT shown. */
    assert(!boot("{\"grain\":{\"size\":\"large\"},\"mods\":{\"hidden\":[]},\"hud-layout\":{\"layout\":\"Stock\"}}", 1) &&
           hud_layout_phone == 0);
    assert(!boot("{\"hud-layout\":{\"layout\":\"Phone\"},\"mods\":{\"hidden\":[33]}}", 0) && hud_layout_phone == 1);
    /* A missing section is PHONE, the default the settings read loads. */
    assert(!boot("{\"mods\":{\"hidden\":[]}}", 0) && hud_layout_phone == 1);
    /* Listed in mods.hidden: stock draws its own layout, the value is left. */
    assert(!boot(" {\"mods\": {\"hidden\": [ 33, 160 ]}, \"hud-layout\": {\"layout\": \"Stock\"}}\n", 1) &&
           hud_layout_phone == 1);
    /* Without mods.hidden the build's default decides. */
    assert(!boot("{\"hud-layout\":{\"layout\":\"Stock\"}}", 1));
    assert(hud_layout_phone == (FM_FEATURE_HIDDEN_DEFAULT ? 1 : 0));
    /* Absent, or oversize or unreadable: stage 3 records an error and
     * FM_bootFile has no copy (lib/boot-files load_check). */
    assert(boot(0, 1) == -2 && hud_layout_phone == 1);
    /* Malformed documents and sections. */
    refused("");
    refused("[]");
    refused("{\"hud-layout\":{\"layout\":\"Stock\"}");
    refused("{\"hud-layout\":{\"layout\":\"Stock\"}} x");
    refused("{\"hud-layout\":{\"layout\":\"Wide\"}}");
    refused("{\"hud-layout\":{\"layout\":\"Stock\",\"size\":1}}");
    refused("{\"hud-layout\":\"Stock\"}");
    refused("{\"mods\":[160]}");
    refused("{\"mods\":{\"hidden\":160}}");
    refused("{\"mods\":{\"hidden\":[\"160\"]}}");
    refused("{\"mods\":{\"hidden\":[1.5]}}");
    refused("{\"mods\":{\"hidden\":[[160]]}}");
    refused("{\"mods\":{\"hidden\":[1234567]}}");
    /* More tokens than the settings parser holds. */
    n = snprintf(many, sizeof many, "{\"films\":{\"hidden\":[0");
    while (n < (int)sizeof many - 64)
        n += snprintf(many + n, sizeof many - (size_t)n, ",0");
    snprintf(many + n, sizeof many - (size_t)n, "]},\"hud-layout\":{\"layout\":\"Stock\"}}");
    refused(many);
    return 0;
}
