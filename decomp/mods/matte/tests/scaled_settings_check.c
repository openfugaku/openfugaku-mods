/* The section the X-T4's MATTE keeps in SETTINGS.JSN, with the firmware's menu and SD card left out. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "x70_json.h"
#include "scaled_settings.c"
#include "scaled_choice.h"

/* The section is not registered with a card here. */
int x70_settings_start(struct x70_settings_file *file, int period)
{
    (void)file;
    return period;
}

static int read(const char *text)
{
    return decode(text, (int)strlen(text));
}

static const char *written(void)
{
    static char text[128];
    struct x70_json_writer writer = X70_JSON_WRITER(text, sizeof text);
    assert(encode(&writer) == 0 && x70_json_finish(&writer) > 0);
    return text;
}

int main(void)
{
    /* No section and an empty one: OFF in the photo's own proportions, which writes nothing. */
    assert(chosen(0, MATTE_COLOR_WHITE, PHOTO, PHOTO) && !strcmp(written(), "{}"));
    assert(read("{}") == 1 && chosen(0, MATTE_COLOR_WHITE, PHOTO, PHOTO));

    /* SHRINK TO FIT: ON unless a section says off, and off is written even when everything else is as it came. */
    assert(Scaled_shrinkSetting == 1);
    assert(read("{\"enabled\":\"on\",\"shrink\":\"off\"}") == 1 && chosen(5, MATTE_COLOR_WHITE, EQUAL, EQUAL) && !Scaled_shrinkSetting);
    assert(read("{\"enabled\":\"on\"}") == 1 && Scaled_shrinkSetting == 1);
    choose((struct scaled_choice){0, MATTE_COLOR_WHITE, PHOTO, PHOTO, .off = 1});
    assert(!strcmp(written(), "{\"shrink\":\"off\",\"ratio\":\"photo\"}"));
    assert(read("{}") == 1 && Scaled_shrinkSetting == 1);

    /* Every choice comes back as it was, and fits the section's buffer. */
    static const int ratios[][2] = {{PHOTO, PHOTO}, {EQUAL, EQUAL}, {65, 24}, {1, 1}, {3, 2}};
    for (int percent = 0; percent <= 2 * MATTE_BORDER_PERCENTS + 1; ++percent)
        for (int color = 0; color < 3; ++color)
            for (unsigned int r = 0; r < sizeof ratios / sizeof *ratios; ++r) {
                char text[128];
                const int size = percent % (MATTE_BORDER_PERCENTS + 1), off = percent > MATTE_BORDER_PERCENTS;
                choose((struct scaled_choice){size, color, ratios[r][0], ratios[r][1], off});
                strcpy(text, written());
                assert(strlen(text) < sizeof settings_buffer);
                choose((struct scaled_choice){9, 9, 9, 9, !off});
                assert(read(text) == 1 && chosen(size, color, ratios[r][0], ratios[r][1]) && Scaled_shrinkSetting == !off);
            }

    /* Whatever is written names the ratio and the shrinking; a section without a ratio is one of the equal border. */
    choose((struct scaled_choice){5, MATTE_COLOR_WHITE, PHOTO, PHOTO});
    assert(!strcmp(written(), "{\"enabled\":\"on\",\"shrink\":\"on\",\"ratio\":\"photo\"}"));
    choose((struct scaled_choice){5, MATTE_COLOR_WHITE, EQUAL, EQUAL});
    assert(!strcmp(written(), "{\"enabled\":\"on\",\"shrink\":\"on\",\"ratio\":{\"width\":0,\"height\":0}}"));
    choose((struct scaled_choice){5, MATTE_COLOR_WHITE, EQUAL, EQUAL, .off = 1});
    assert(!strcmp(written(), "{\"enabled\":\"on\",\"shrink\":\"off\",\"ratio\":{\"width\":0,\"height\":0}}"));
    choose((struct scaled_choice){0, MATTE_COLOR_WHITE, EQUAL, EQUAL});
    assert(!strcmp(written(), "{\"shrink\":\"on\",\"ratio\":{\"width\":0,\"height\":0}}"));
    assert(read("{\"enabled\":\"on\",\"border\":\"12_percent\"}") == 1 && chosen(12, MATTE_COLOR_WHITE, EQUAL, EQUAL));
    assert(read("{\"enabled\":\"on\",\"ratio\":\"photo\"}") == 1 && chosen(5, MATTE_COLOR_WHITE, PHOTO, PHOTO));

    /* The X70's sections: its default size, a size it shares, its sizes in pixels and its SHRINK TO FIT. */
    assert(read("{\"enabled\":\"on\"}") == 1 && chosen(5, MATTE_COLOR_WHITE, EQUAL, EQUAL));
    assert(read("{\"enabled\":\"on\",\"color\":\"gray_50\",\"border\":\"25_percent\",\"shrink\":\"on\","
                "\"ratio\":{\"width\":3,\"height\":2}}") == 1 && chosen(25, MATTE_COLOR_GRAY_50, 3, 2));
    assert(read("{\"enabled\":\"on\",\"border\":\"64_px\"}") == 1 && chosen(1, MATTE_COLOR_WHITE, EQUAL, EQUAL));
    assert(read("{\"enabled\":\"off\",\"border\":\"10_percent\",\"color\":\"black\"}") == 1 &&
           chosen(0, MATTE_COLOR_BLACK, EQUAL, EQUAL));
    /* A ratio with a side longer than the layout takes. */
    assert(read("{\"color\":\"black\",\"ratio\":{\"width\":3000,\"height\":2000}}") == 1 &&
           chosen(0, MATTE_COLOR_BLACK, EQUAL, EQUAL));

    /* A document with anything else in it changes nothing. */
    static const char *const refused[] = {
        "[]", "{\"enabled\":1}", "{\"enabled\":\"yes\"}", "{\"color\":\"red\"}", "{\"border\":\"26_percent\"}",
        "{\"border\":\"0_percent\"}", "{\"border\":\"_percent\"}", "{\"border\":\"5percent\"}",
        "{\"border\":\"0005_percent\"}", "{\"border\":5}", "{\"unknown\":\"on\"}", "{\"ratio\":{\"width\":3}}",
        "{\"ratio\":{\"width\":3,\"height\":0}}", "{\"ratio\":{\"width\":-3,\"height\":-2}}",
        "{\"ratio\":{\"width\":-1,\"height\":-1}}",
    };
    choose((struct scaled_choice){7, MATTE_COLOR_BLACK, 1, 1});
    for (unsigned int i = 0; i < sizeof refused / sizeof *refused; ++i)
        assert(read(refused[i]) < 0 && chosen(7, MATTE_COLOR_BLACK, 1, 1));
    choose((struct scaled_choice){26, MATTE_COLOR_WHITE, PHOTO, PHOTO});
    struct x70_json_writer writer = X70_JSON_WRITER(settings_buffer, sizeof settings_buffer);
    assert(encode(&writer) < 0);

    puts("ok");
    return 0;
}
