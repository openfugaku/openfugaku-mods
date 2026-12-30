/* MULTIPLE EXPOSURE CONTROL, after the newer bodies (X-E4 2.01 and X100VI 1.31
 * MODE_MULTI_EXPO_SETTING_*): how stock MULTIPLE EXPOSURE combines its frames
 * (ADDITIVE, AVERAGE, BRIGHT, DARK), up to nine frames, and a counter of them
 * on the review page. NOTES.md has the evidence. */
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_exposure_blend.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "fm_multiple_exposure.h"
#include "fm_stock_display_guide.h"
#include "fm_json.h"
#include "x70_json.h"
#include "x70_resources.h"
#include "x70_settings.h"

FM_FEATURE("MULTIPLE EXPOSURE CONTROL");

enum { MAX_FRAMES = 9 };

/* ---- Settings ---------------------------------------------------------- */

static const char *const blend_names[FM_ExposureBlend_COUNT] = {"additive", "average", "bright", "dark"};
volatile int FM_multipleExposureControl_blend = FM_ExposureBlend_AVERAGE;
static char settings_buffer[32];

static int decode(const char *text, int length)
{
    jsmntok_t tokens[3];
    struct x70_json json;
    int blend = FM_ExposureBlend_AVERAGE, found;
    if (x70_json_parse(&json, text, length, tokens, 3) || tokens[0].type != JSMN_OBJECT)
        return -22;
    found = x70_json_enum(&json, "blend", blend_names, FM_ExposureBlend_COUNT, &blend);
    if (found < 0 || found != tokens[0].size) return -22;
    FM_multipleExposureControl_blend = blend;
    return 1;
}

/* AVERAGE, the stock blend, is omitted. */
static int encode(struct x70_json_writer *w)
{
    int blend = FM_multipleExposureControl_blend;
    if (blend < 0 || blend >= FM_ExposureBlend_COUNT) return -1;
    if (blend == FM_ExposureBlend_AVERAGE) {
        x70_json_text(w, "{}");
    } else {
        x70_json_text(w, "{\"blend\":\"");
        x70_json_text(w, blend_names[blend]);
        x70_json_text(w, "\"}");
    }
    return w->error ? -28 : 0;
}
FM_NATIVE_SETTINGS_SECTION(multiple_exposure_settings, WHEN_READY, "multiple_exposure_control",
                           decode, encode, settings_buffer, sizeof settings_buffer, 0);

/* ---- Frames ------------------------------------------------------------ */

static bool choose(enum FM_ExposureBlend *blend)
{
    *blend = (enum FM_ExposureBlend)FM_multipleExposureControl_blend;
    return !FM_FEATURE_HIDDEN();
}

/* The review page's counter, frames taken out of nine, as a guide label in the
 * empty cell above EXIT. The label draws with stock's NEXT, whose text a
 * scoped catalog offer replaces (as jpeg-max's Fn caption). */
unsigned short FM_multipleExposureControl_counter[4];
static unsigned int counter_label;
static unsigned short *counter_glyphs(unsigned int resource, int variant)
{
    (void)variant;
    return resource == counter_label ? FM_multipleExposureControl_counter : 0;
}

static void draw_counter(const struct FM_StockDisplayGuideCell *cell)
{
    unsigned short *(*previous)(unsigned int, int) = x70_resources_catalog_offer;
    unsigned short *text = FM_multipleExposureControl_counter;
    const int frame = FM_FEATURE_HIDDEN() ? 0 : FM_CaptureSequence_multipleExposureFrame();
    if (!frame) return;
    text[0] = (unsigned short)('0' + frame);
    text[1] = '/';
    text[2] = '0' + MAX_FRAMES;
    text[3] = 0;
    counter_label = cell->label;
    x70_resources_catalog_offer = counter_glyphs;
    FM_StockDisplay_guideLabel(cell);
    x70_resources_catalog_offer = previous;
}

static void start(void)
{
    FM_CaptureSequence_multipleExposure(choose, MAX_FRAMES);
    FM_StockDisplay_reviewGuide(draw_counter);
}
FM_ON(FM_BootScreenOn, start);

/* ---- Menu -------------------------------------------------------------- */

static const struct FM_ActionChoiceDeclaration blends[] = {
    {"ADDITIVE", FM_ExposureBlend_ADDITIVE, 0, "additive"},
    {"AVERAGE", FM_ExposureBlend_AVERAGE, 0, "average"},
    {"BRIGHT", FM_ExposureBlend_BRIGHT, 0, "bright"},
    {"DARK", FM_ExposureBlend_DARK, 0, "dark"},
};

enum FM_MenuStatus MultipleExposure_status(void)
{
    return !FM_FEATURE_HIDDEN() && FM_CaptureSequence_multipleExposureDrive() ?
        FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}
FM_ACTION(multiple_exposure_control, .label = "MULTIPLE EXPOSURE CONTROL",
          .value = &FM_multipleExposureControl_blend, FM_CHOICES(blends),
          .settings = &multiple_exposure_settings);
FM_MENU(multiple_exposure_control,
        VALUE(multiple_exposure_control, STATUS(MultipleExposure_status)));
FM_MENU_ATTACH(multiple_exposure_control, AFTER(shooting.film_simulation_bkt));
