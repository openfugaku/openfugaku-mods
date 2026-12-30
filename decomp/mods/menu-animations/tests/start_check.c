/* What the setting starts as, reads and saves; START_ON is what the build's target says (0 with
 * FOCAL_XT3_REDUCED_MOTION). A section names `enabled` only where it differs from the body's own start. */
#include "../settings.c"
#include "x70_json.h"
#include <assert.h>
#include <string.h>

int feature_hidden;

static int saves(int enabled, const char *text)
{
    char out[64];
    struct x70_json_writer writer = X70_JSON_PRETTY_WRITER(out, sizeof out);
    menu_animations_enabled = enabled;
    assert(encode_animations(&writer) >= 0 && x70_json_finish(&writer) >= 0);
    return text ? strstr(out, text) != 0 : strstr(out, "enabled") == 0;
}

static int reads(const char *text)
{
    menu_animations_enabled = 7;
    assert(decode_animations(text, (int)strlen(text)) == 1);
    return menu_animations_enabled;
}

int main(void)
{
    assert(menu_animations_enabled == START_ON && FM_MenuAnimations_reduceMotion() == !START_ON);
    assert(reads("{}") == START_ON);
    assert(reads("{\"enabled\": true}") == 1 && !FM_MenuAnimations_reduceMotion());
    assert(reads("{\"enabled\": false}") == 0 && FM_MenuAnimations_reduceMotion());
    assert(saves(START_ON, 0));
    assert(saves(!START_ON, START_ON ? "false" : "true"));
    /* A hidden feature leaves the body's own motion, whatever the setting says. */
    feature_hidden = 1;
    menu_animations_enabled = !START_ON;
    assert(FM_MenuAnimations_reduceMotion() == !START_ON);
    return 0;
}
