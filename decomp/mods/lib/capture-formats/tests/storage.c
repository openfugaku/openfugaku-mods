#include <assert.h>
#include <string.h>
#include "fm_capture_formats.h"
#include "fm_event.h"
#include "fm_picture_aspect.h"
#include "shape_aspect.h"
#include "x70_json.h"
#include "x70_settings.h"

void FM_NativeSettingsPublish(struct x70_settings_file *file) { (void)file; }
int x70_settings_start(struct x70_settings_file *file, int delay) { (void)file; (void)delay; return 0; }
int fm_feature_hidden(unsigned int feature) { (void)feature; return 0; }
struct FM_PictureAspect FM_PictureShape_effectiveAspect(struct FM_PictureAspect selected) { return selected; }

/* The section's file, which the settings engine reads and writes. */
extern struct x70_settings_file shape_settings;

static int load(const char *text)
{
    return shape_settings.decode(text, (int)strlen(text));
}

int main(void)
{
    struct x70_settings_file *file = &shape_settings;
    assert(!strcmp(file->section, "screen") && !strcmp(file->filename, "SETTINGS.JSN"));
    for (const FM_Subscriber *boot = __start_fm_ev_FM_BootSettings; boot != __stop_fm_ev_FM_BootSettings; ++boot)
        boot->handler();
    volatile int choice = FM_CAPTURE_3_2;
    unsigned short pair[2];
    char text[2048];
    FM_CaptureFormats_bindSelection(&choice);
    assert(shape_aspect_ratio_count(1) == 9);
    assert(!FM_CaptureFormats_select(9));
    for (int i = 1; i < FM_CAPTURE_CUSTOM; ++i) {
        assert(FM_CaptureFormats_aspect(i, pair));
        image_aspect_ratio_t ratio = IMAGE_ASPECT_RATIO(pair[0], pair[1]);
        if (!shape_aspect_ratio_enabled(ratio)) assert(shape_aspect_ratio_enable(ratio, 1));
        assert(FM_CaptureFormats_select(shape_aspect_ratio_index(ratio, 1)));
        assert(choice == i);
        struct x70_json_writer writer = X70_JSON_WRITER(text, sizeof text);
        assert(!file->encode(&writer));
        text[writer.length] = 0;
        assert(!strstr(text, "\"value\""));
        if (i == 2) assert(strstr(text, "\"aspect_ratio\":{\"width\":65,\"height\":24}"));
        if (i == 3 || i == 5) assert(strstr(text, "\"enabled_aspect_ratios\""));
        choice = -1;
        assert(load(text) == 1 && choice == i);
    }
    assert(load("{\"aspect_ratio\":{\"width\":130,\"height\":48}}") == 1 && choice == 2);
    assert(load("{\"value\":2}") < 0 && choice == 2);
    assert(load("{\"aspect_ratio\":{\"width\":0,\"height\":1}}") < 0 && choice == 2);
    assert(load("{\"aspect_ratio\":{\"width\":11,\"height\":7}}") < 0 && choice == 2);
    const char *custom = "{\"aspect_ratio\":{\"width\":230,\"height\":101},"
        "\"custom_aspect_ratios\":[{\"width\":8,\"height\":7},{\"width\":230,\"height\":101}]}";
    assert(load(custom) == 1 && choice == FM_CAPTURE_CUSTOM);
    assert(FM_CaptureFormats_aspect(choice, pair) && pair[0] == 230 && pair[1] == 101);
    assert(shape_aspect_ratio_count(0) == 13 && shape_aspect_ratio_count(1) == 11);
    assert(load("{\"aspect_ratio\":{\"width\":239,\"height\":100}}") < 0);
    assert(load("{\"custom_aspect_ratios\":[{\"width\":6,\"height\":4}]}") < 0);
    assert(load("{\"custom_aspect_ratios\":[{\"width\":11,\"height\":5},{\"width\":22,\"height\":10}]}") < 0);
    assert(load("{\"disabled_aspect_ratios\":[{\"width\":3,\"height\":2}]}") < 0);
    assert(choice == FM_CAPTURE_CUSTOM && shape_aspect_ratio_count(0) == 13);
    assert(!FM_CaptureFormats_canEditCustom((unsigned short[2]){150, 100}));
    assert(!FM_CaptureFormats_canEditCustom((unsigned short[2]){80, 70}));
    assert(!FM_CaptureFormats_canEditCustom((unsigned short[2]){1, 9999}));
    assert(FM_CaptureFormats_canEditCustom((unsigned short[2]){460, 202}));
    assert(FM_CaptureFormats_canEditCustom((unsigned short[2]){310, 103}));
    assert(FM_CaptureFormats_aspect(choice, pair) && pair[0] == 230 && pair[1] == 101);
    assert(!FM_CaptureFormats_editCustom((unsigned short[2]){80, 70}));
    assert(FM_CaptureFormats_editCustom((unsigned short[2]){310, 103}));
    struct x70_json_writer writer = X70_JSON_WRITER(text, sizeof text);
    assert(!file->encode(&writer));
    text[writer.length] = 0;
    assert(strstr(text, "{\"width\":8,\"height\":7}"));
    assert(load(text) == 1 && choice == FM_CAPTURE_CUSTOM);
    assert(FM_CaptureFormats_aspect(choice, pair) && pair[0] == 310 && pair[1] == 103);
    /* Editing back to the initial custom value and then choosing a
     * preset must still replace the old slot on the SD card. */
    assert(FM_CaptureFormats_editCustom((unsigned short[2]){220, 100}));
    assert(FM_CaptureFormats_select(1) && choice == 2);
    struct x70_json_writer switched = X70_JSON_WRITER(text, sizeof text);
    assert(!file->encode(&switched));
    text[switched.length] = 0;
    assert(strstr(text, "{\"width\":11,\"height\":5}"));
    assert(!strstr(text, "\"width\":310"));
    assert(load(text) == 1 && choice == 2);
    assert(FM_CaptureFormats_select(3) && choice == FM_CAPTURE_CUSTOM);
    assert(FM_CaptureFormats_aspect(choice, pair) && pair[0] == 11 && pair[1] == 5);
    assert(FM_CaptureFormats_select(9) && choice == FM_CAPTURE_CUSTOM);
    assert(FM_CaptureFormats_aspect(choice, pair) && pair[0] == 8 && pair[1] == 7);
    assert(load("{}") == 1 && choice == FM_CAPTURE_3_2);
    FM_CaptureFormats_bindSelection(NULL);
    assert(load(custom) == 1 && choice == FM_CAPTURE_3_2);
    assert(FM_CaptureFormats_aspect(FM_CAPTURE_CUSTOM, pair) && pair[0] == 230 && pair[1] == 101);
}
