/* The `matte` section between cameras: what the X-T4 writes read by the X70 and the other way round, through settings.c as
 * each of them builds it, and the reader and the writer they share. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "x70_json.h"
#include "../matte_mod.h"
#include "scaled_choice.h"

volatile int Matte_enabled, Matte_colorSetting, Matte_borderSetting = MATTE_BORDER_5_PERCENT, Matte_shrinkSetting;
volatile unsigned short Matte_ratioWidth, Matte_ratioHeight;

/* Neither camera registers its section with a card here, nor saves. */
int x70_settings_start(struct x70_settings_file *file, int period)
{
    (void)file;
    return period;
}
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket)
{
    (void)file;
    (void)ticket;
}

static size_t longest;

/* The document a camera writes into its own section's buffer. */
static const char *written(struct x70_settings_file *camera)
{
    struct x70_json_writer writer = X70_JSON_WRITER(camera->buffer, camera->buffer_size);
    size_t length;
    assert(!camera->encode(&writer) && x70_json_finish(&writer) > 0);
    length = strlen(camera->buffer);
    if (length > longest)
        longest = length;
    return camera->buffer;
}

static int load(struct x70_settings_file *camera, const char *text)
{
    return camera->decode(text, (int)strlen(text));
}

static void set_x70(int enabled, int color, int border, int shrink, int width, int height)
{
    Matte_enabled = enabled;
    Matte_colorSetting = color;
    Matte_borderSetting = border;
    Matte_shrinkSetting = shrink;
    Matte_ratioWidth = (unsigned short)width;
    Matte_ratioHeight = (unsigned short)height;
}

static int x70_is(int enabled, int color, int border, int shrink, int width, int height)
{
    return Matte_enabled == enabled && Matte_colorSetting == color && Matte_borderSetting == border &&
           Matte_shrinkSetting == shrink && Matte_ratioWidth == width && Matte_ratioHeight == height;
}

/* The X70's size for each of the X-T4's percents; 0 is OFF, whose section names no size. */
static const int x70_sizes[MATTE_BORDER_PERCENTS + 1] = {
    MATTE_BORDER_5_PERCENT, MATTE_BORDER_64_PX, MATTE_BORDER_128_PX, MATTE_BORDER_128_PX,
    MATTE_BORDER_5_PERCENT, MATTE_BORDER_5_PERCENT, MATTE_BORDER_5_PERCENT, MATTE_BORDER_5_PERCENT,
    MATTE_BORDER_10_PERCENT, MATTE_BORDER_10_PERCENT, MATTE_BORDER_10_PERCENT, MATTE_BORDER_10_PERCENT,
    MATTE_BORDER_10_PERCENT, MATTE_BORDER_10_PERCENT, MATTE_BORDER_10_PERCENT, MATTE_BORDER_10_PERCENT,
    MATTE_BORDER_10_PERCENT, MATTE_BORDER_10_PERCENT, MATTE_BORDER_25_PERCENT, MATTE_BORDER_25_PERCENT,
    MATTE_BORDER_25_PERCENT, MATTE_BORDER_25_PERCENT, MATTE_BORDER_25_PERCENT, MATTE_BORDER_25_PERCENT,
    MATTE_BORDER_25_PERCENT, MATTE_BORDER_25_PERCENT,
};

static void from_xt4_to_x70(void)
{
    static const int ratios[][2] = {{PHOTO, PHOTO}, {EQUAL, EQUAL}, {17, 6}, {65, 24}, {47, 20}, {7, 3}, {16, 9},
                                    {3, 2}, {4, 3}, {5, 4}, {7, 6}, {1, 1}, {1024, 1024}};
    for (int percent = 0; percent <= MATTE_BORDER_PERCENTS; ++percent)
        for (int color = 0; color < 3; ++color)
            for (unsigned int r = 0; r < sizeof ratios / sizeof *ratios; ++r) {
                const int width = ratios[r][0], height = ratios[r][1];
                for (int off = 0; off < 2; ++off) {
                    const struct scaled_choice choice = {percent, color, width, height, off};
                    const int untouched = !off && !percent && color == MATTE_COLOR_WHITE && width == PHOTO;
                    choose(choice);
                    set_x70(7, 7, 7, 7, 7, 7);
                    assert(load(&Matte_settings, written(&Scaled_settings)) == 1);
                    assert(x70_is(percent != 0, color, x70_sizes[percent], !off && !untouched, width == PHOTO ? 0 : width,
                                  height == PHOTO ? 0 : height));
                    /* And back on the X-T4 the section is what it was. */
                    choose((struct scaled_choice){9, 9, 9, 9});
                    assert(load(&Scaled_settings, Scaled_settings.buffer) == 1 &&
                           chosen(percent, color, width, height) && Scaled_shrinkSetting == !off);
                }
            }
}

static void from_x70_to_xt4(void)
{
    /* The X70's sizes, and the X-T4's percent for each. */
    static const int sizes[][2] = {
        {MATTE_BORDER_8_PX, 1}, {MATTE_BORDER_64_PX, 1}, {MATTE_BORDER_128_PX, 2},
        {MATTE_BORDER_5_PERCENT, 5}, {MATTE_BORDER_10_PERCENT, 10}, {MATTE_BORDER_25_PERCENT, 25},
    };
    /* Aspect Ratio's catalog on the X70 takes any ratio. The X-T4 lays out sides up to 1024. */
    static const int ratios[][2] = {{0, 0}, {16, 9}, {3, 2}, {1, 1}, {1024, 1}, {1025, 1024}, {1, 1025}, {65535, 65535}};
    for (int enabled = 0; enabled < 2; ++enabled)
        for (int color = 0; color < 3; ++color)
            for (unsigned int s = 0; s < sizeof sizes / sizeof *sizes; ++s)
                for (int shrink = 0; shrink < 2; ++shrink)
                    for (unsigned int r = 0; r < sizeof ratios / sizeof *ratios; ++r) {
                        const int width = ratios[r][0], height = ratios[r][1], fits = width <= 1024 && height <= 1024;
                        const char *text;
                        set_x70(enabled, color, sizes[s][0], shrink, width, height);
                        text = written(&Matte_settings);
                        choose((struct scaled_choice){9, 9, 9, 9});
                        assert(load(&Scaled_settings, text) == 1 && Scaled_shrinkSetting == 1);     /* the X70 never says off */
                        if (!strcmp(text, "{}"))        /* as without a section: the X-T4's own default */
                            assert(chosen(0, MATTE_COLOR_WHITE, PHOTO, PHOTO));
                        else
                            assert(chosen(enabled ? sizes[s][1] : 0, color, fits ? width : EQUAL, fits ? height : EQUAL));
                        set_x70(7, 7, 7, 7, 7, 7);
                        assert(load(&Matte_settings, text) == 1 && x70_is(enabled, color, sizes[s][0], shrink, width, height));
                    }
}

static int read(const char *text, struct matte_stored *out)
{
    return matte_stored_read(text, (int)strlen(text), out);
}

static int same(const struct matte_stored *a, const struct matte_stored *b)
{
    return a->enabled == b->enabled && a->color == b->color && a->border == b->border && a->shrink == b->shrink &&
           a->ratio == b->ratio && a->width == b->width && a->height == b->height;
}

static const char *stored_text(const struct matte_stored *stored, int *status)
{
    static char text[128];
    struct x70_json_writer writer = X70_JSON_WRITER(text, sizeof text);
    *status = matte_stored_write(&writer, stored);
    return !*status && x70_json_finish(&writer) > 0 ? text : NULL;
}

static void every_value(void)
{
    static const int ratios[][3] = {{MATTE_RATIO_EQUAL, 0, 0}, {MATTE_RATIO_AS_PHOTO, 0, 0}, {MATTE_RATIO_FIXED, 1, 65535},
                                    {MATTE_RATIO_FIXED, 65535, 65535}, {MATTE_RATIO_FIXED, 3, 2}};
    static const int pixels[] = {MATTE_BORDER_8_PX, MATTE_BORDER_64_PX, MATTE_BORDER_128_PX};
    for (int border = 0; border < MATTE_BORDER_PERCENTS + 3; ++border)
        for (int color = 0; color < 3; ++color)
            for (int modes = 0; modes < 6; ++modes)
                for (unsigned int r = 0; r < sizeof ratios / sizeof *ratios; ++r) {
                    const struct matte_stored stored = {
                        modes & 1, color, border < 3 ? pixels[border] : MATTE_BORDER_PERCENT + border - 2, modes >> 1,
                        ratios[r][0], ratios[r][1], ratios[r][2],
                    };
                    struct matte_stored back;
                    int status;
                    const char *text = stored_text(&stored, &status);
                    memset(&back, 0x55, sizeof back);
                    assert(text && read(text, &back) == (strcmp(text, "{}") != 0) && same(&back, &stored));
                    /* Whatever is written names its ratio. */
                    assert(!strcmp(text, "{}") || strstr(text, "\"ratio\":"));
                    if (strlen(text) > longest)
                        longest = strlen(text);
                }
}

static void texts(void)
{
    static const struct { struct matte_stored stored; const char *text; } exact[] = {
        {MATTE_STORED_DEFAULT, "{}"},
        {{1, MATTE_COLOR_WHITE, MATTE_BORDER_5_PERCENT, 0, MATTE_RATIO_EQUAL, 0, 0},
         "{\"enabled\":\"on\",\"ratio\":{\"width\":0,\"height\":0}}"},
        {{0, MATTE_COLOR_WHITE, MATTE_BORDER_5_PERCENT, 0, MATTE_RATIO_AS_PHOTO, 0, 0}, "{\"ratio\":\"photo\"}"},
        {{1, MATTE_COLOR_GRAY_50, MATTE_BORDER_128_PX, 1, MATTE_RATIO_FIXED, 3, 2},
         "{\"enabled\":\"on\",\"color\":\"gray_50\",\"border\":\"128_px\",\"shrink\":\"on\","
         "\"ratio\":{\"width\":3,\"height\":2}}"},
    };
    /* Sections of earlier X70 builds, which leave out the equal border, and values that are written out in full. */
    static const struct { const char *text; struct matte_stored stored; } older[] = {
        {"{\"enabled\":\"on\"}", {1, MATTE_COLOR_WHITE, MATTE_BORDER_5_PERCENT, 0, MATTE_RATIO_EQUAL, 0, 0}},
        {"{\"border\":\"12_percent\",\"color\":\"black\"}", {0, MATTE_COLOR_BLACK, 1012, 0, MATTE_RATIO_EQUAL, 0, 0}},
        {" { \"ratio\" : { \"height\" : 0, \"width\" : 0 }, \"shrink\" : \"off\", \"enabled\" : \"off\","
         " \"border\" : \"5_percent\", \"color\" : \"white\" } ",
         {0, MATTE_COLOR_WHITE, MATTE_BORDER_5_PERCENT, MATTE_SHRINK_OFF, MATTE_RATIO_EQUAL, 0, 0}},
    };
    int status;
    for (unsigned int i = 0; i < sizeof exact / sizeof *exact; ++i)
        assert(!strcmp(stored_text(&exact[i].stored, &status), exact[i].text));
    for (unsigned int i = 0; i < sizeof older / sizeof *older; ++i) {
        struct matte_stored stored;
        memset(&stored, 0x55, sizeof stored);
        assert(read(older[i].text, &stored) == 1 && same(&stored, &older[i].stored));
    }
}

static void refusals(void)
{
    static const char *const refused[] = {
        "", "[]", "5", "{", "{\"unknown\":\"on\"}", "{\"enabled\":\"on\",\"unknown\":1}", "{\"enabled\":\"on\",\"enabled\":\"on\"}",
        "{\"enabled\":1}", "{\"enabled\":true}", "{\"enabled\":\"yes\"}", "{\"shrink\":1}", "{\"shrink\":\"ON\"}",
        "{\"color\":\"red\"}", "{\"color\":0}", "{\"border\":5}", "{\"border\":\"\"}", "{\"border\":\"0_percent\"}",
        "{\"border\":\"26_percent\"}", "{\"border\":\"100_percent\"}", "{\"border\":\"99999999999_percent\"}",
        "{\"border\":\"5percent\"}", "{\"border\":\"05_percent\"}", "{\"border\":\"-5_percent\"}", "{\"border\":\"_percent\"}",
        "{\"border\":\"5_percents\"}", "{\"border\":\"5\"}", "{\"border\":\"16_px\"}", "{\"border\":\"8\"}",
        "{\"ratio\":\"3:2\"}", "{\"ratio\":\"\"}", "{\"ratio\":1}", "{\"ratio\":null}", "{\"ratio\":[3,2]}", "{\"ratio\":{}}",
        "{\"ratio\":{\"width\":3}}", "{\"ratio\":{\"height\":2}}", "{\"ratio\":{\"width\":3,\"height\":0}}",
        "{\"ratio\":{\"width\":0,\"height\":2}}", "{\"ratio\":{\"width\":-1,\"height\":-1}}",
        "{\"ratio\":{\"width\":65536,\"height\":1}}", "{\"ratio\":{\"width\":\"3\",\"height\":\"2\"}}",
        "{\"ratio\":{\"width\":1.5,\"height\":1}}", "{\"ratio\":{\"width\":3,\"height\":2,\"depth\":1}}",
    };
    static const struct matte_stored bad[] = {
        {2, 0, 1005, 0, 0, 0, 0}, {-1, 0, 1005, 0, 0, 0, 0}, {0, 3, 1005, 0, 0, 0, 0}, {0, -1, 1005, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0, 0}, {0, 0, 9, 0, 0, 0, 0}, {0, 0, 1000, 0, 0, 0, 0}, {0, 0, 1026, 0, 0, 0, 0},
        {0, 0, 1005, 3, 0, 0, 0}, {0, 0, 1005, -1, 0, 0, 0}, {0, 0, 1005, 0, 3, 1, 1}, {0, 0, 1005, 0, MATTE_RATIO_FIXED, 0, 1},
        {0, 0, 1005, 0, MATTE_RATIO_FIXED, 1, 65536},
    };
    const struct matte_stored before = {1, MATTE_COLOR_BLACK, 1007, 1, MATTE_RATIO_FIXED, 5, 4};
    int status;
    set_x70(1, MATTE_COLOR_BLACK, MATTE_BORDER_64_PX, 1, 5, 4);
    choose((struct scaled_choice){7, MATTE_COLOR_BLACK, 5, 4});
    for (unsigned int i = 0; i < sizeof refused / sizeof *refused; ++i) {
        struct matte_stored stored = before;
        assert(read(refused[i], &stored) == -22 && same(&stored, &before));
        assert(load(&Matte_settings, refused[i]) == -22 && x70_is(1, MATTE_COLOR_BLACK, MATTE_BORDER_64_PX, 1, 5, 4));
        assert(load(&Scaled_settings, refused[i]) == -22 && chosen(7, MATTE_COLOR_BLACK, 5, 4));
    }
    for (unsigned int i = 0; i < sizeof bad / sizeof *bad; ++i)
        assert(!stored_text(&bad[i], &status) && status == -1);
}

static void nearest(void)
{
    static const int two[] = {MATTE_BORDER_10_PERCENT, MATTE_BORDER_PERCENT + 6}, even[] = {1010, 1004};
    assert(matte_stored_nearest(1007, two, 2) == 1006 && matte_stored_nearest(1009, two, 2) == 1010);
    assert(matte_stored_nearest(1008, two, 2) == 1006 && matte_stored_nearest(1007, even, 2) == 1004);
    assert(matte_stored_nearest(MATTE_BORDER_8_PX, even, 1) == 1010);
}

int main(void)
{
    char small[110];
    struct x70_json_writer writer = X70_JSON_WRITER(small, sizeof small);
    const struct matte_stored widest = {1, MATTE_COLOR_GRAY_50, MATTE_BORDER_25_PERCENT, MATTE_SHRINK_OFF, MATTE_RATIO_FIXED, 65535, 65535};
    from_xt4_to_x70();
    from_x70_to_xt4();
    every_value();
    texts();
    refusals();
    nearest();
    /* The longest section and its final zero fit both cameras' buffers; one byte less than it needs is an error. */
    printf("longest %zu\n", longest);
    assert(longest == sizeof small && longest < (size_t)Matte_settings.buffer_size &&
           longest < (size_t)Scaled_settings.buffer_size);
    assert(matte_stored_write(&writer, &widest) == -28);
    puts("ok");
    return 0;
}
