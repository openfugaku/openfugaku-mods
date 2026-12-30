/* The xpp/settings.c section and the plan it makes: what SETTINGS.JSN's text gives, what is
 * written back, and the plan the development provider gets. Built twice (c-tests.json): with the mod's own OFF/ON
 * row and four custom settings (X-S10 3.11, XPP_BKT_CHOICE_ROW), and without (X-T3 5.11), where the choice lives in
 * the BKT SELECT list and "on" is no key the writer knows. */
#include "../xpp/settings.c"
#include <assert.h>
#include <string.h>

static struct FM_BracketSettings published;
static unsigned int publications;

void FM_Development_setBracketSettings(struct FM_BracketSettings settings)
{
    published = settings;
    ++publications;
}

#ifdef XPP_BKT_CHOICE_ROW
#define NO_SHIFTS ",\"wb_shifts\":[null,null,null,null]}"
#define SAVED(slot2, slot3, on) "{\"slot2\":" slot2 ",\"slot3\":" slot3 ",\"on\":" on NO_SHIFTS
int FM_customSettingsBkt_captureEnabled(void) { return FM_customSettingsBkt.on; }
#else
#define NO_SHIFTS ",\"wb_shifts\":[null,null,null,null,null,null,null]}"
#define SAVED(slot2, slot3, on) "{\"slot2\":" slot2 ",\"slot3\":" slot3 NO_SHIFTS
int FM_customSettingsBkt_captureEnabled(void) { return 1; }
#endif

static void load(const char *text, int result)
{
    unsigned int before = publications;
    assert(FM_customSettingsBkt_settings.decode(text, (int)strlen(text)) == result);
    assert(publications == before + (result == 1));
}

static void expect_saved(const char *expected)
{
    char output[320];
    struct x70_json_writer writer = X70_JSON_WRITER(output, sizeof output);
    assert(FM_customSettingsBkt_settings.encode(&writer) == 0);
    assert(x70_json_finish(&writer) >= 0);
    assert(!strcmp(output, expected));
}

static void expect_plan(bool on, int frame2, int frame3)
{
    assert(published.on == on && published.count == 2);
    assert(published.later[0] == frame2 && published.later[1] == frame3);
}

int main(void)
{
    assert(!strcmp(FM_customSettingsBkt_settings.section, "custom_settings_bkt"));
    load("{\"slot2\":1,\"slot3\":2,\"on\":true}", 1);
    expect_plan(true, 0, 1);
    expect_saved(SAVED("1", "2", "true"));
    load(SAVED("1", "2", "true"), 1);
    expect_saved(SAVED("1", "2", "true"));
    /* A bad section leaves the previous values. */
    load("{\"slot2\":8}", -22);
    load("[]", -22);
#ifdef XPP_BKT_CHOICE_ROW
    load("{\"slot2\":5}", -22);
    load("{\"on\":1}", -22);
    load("{\"on\":\"true\"}", -22);
#endif
    expect_saved(SAVED("1", "2", "true"));
    /* An empty slot takes the shot's settings; without "on" the row is OFF. */
    load("{\"slot3\":4}", 1);
#ifdef XPP_BKT_CHOICE_ROW
    expect_plan(false, FM_BRACKET_SHOT_SETTINGS, 3);
#else
    expect_plan(true, FM_BRACKET_SHOT_SETTINGS, 3);
#endif
    expect_saved(SAVED("0", "4", "false"));
    return 0;
}
