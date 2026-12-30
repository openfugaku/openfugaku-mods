#include <string.h>

#include "utest.h"
#include "fm_battery_page.h"

#define WARN 0xff8050u
#define DIM  0xa0a0a0u
#define INK  0xdcdcdcu

struct call {
    int is_text, x, y, w, h;
    unsigned size;
    uint32_t rgb;
    char string[41];
};
static struct call calls[128];
static int call_count, longest;
static struct FM_BatteryPageState page;

static void record_text(int x, int y, const char *string, unsigned size, uint32_t rgb)
{
    struct call *c = &calls[call_count++];
    const int length = (int)strnlen(string, 40);
    *c = (struct call){.is_text = 1, .x = x, .y = y, .size = size, .rgb = rgb};
    memcpy(c->string, string, (size_t)length);
    if (length > longest)
        longest = length;
}

static void record_box(int x, int y, int w, int h, uint32_t rgb)
{
    calls[call_count++] = (struct call){.x = x, .y = y, .w = w, .h = h, .rgb = rgb};
}

static const struct FM_BatteryPageCanvas canvas = {record_text, record_box};

static void draw(const struct FM_BatteryPageInput *in)
{
    call_count = longest = 0;
    FM_BatteryPage_draw(&page, in, &canvas);
}

static const struct call *find(const char *string)
{
    for (int i = 0; i < call_count; ++i)
        if (calls[i].is_text && !strcmp(calls[i].string, string))
            return &calls[i];
    return 0;
}

static const struct call *text_at(int x, int y)
{
    for (int i = 0; i < call_count; ++i)
        if (calls[i].is_text && calls[i].x == x && calls[i].y == y)
            return &calls[i];
    return 0;
}

static int boxes_at(int x, int y)
{
    int n = 0;
    for (int i = 0; i < call_count; ++i)
        n += !calls[i].is_text && calls[i].x == x && calls[i].y == y;
    return n;
}

/* The time is the only text on its line besides the label. */
static const char *time_text(void)
{
    for (int i = 0; i < call_count; ++i)
        if (calls[i].is_text && calls[i].y == 405 && strcmp(calls[i].string, "TIME LEFT"))
            return calls[i].string;
    return "";
}

static struct FM_BatteryPageInput body(int full, int health, int percent, int remaining)
{
    struct FM_BatteryPageInput in = {.layout_w = 640};
    in.pack[0] = (struct FM_BatteryPack){(uint16_t)percent, (uint16_t)full, (uint16_t)remaining, (uint8_t)health, 1};
    return in;
}

/* A sample without a battery clears the history. */
static void reset(void)
{
    const struct FM_BatteryPageInput none = {0};
    FM_BatteryPage_sample(&page, &none);
}

static void run(struct FM_BatteryPageInput *in, int samples, uint32_t step, int drain)
{
    for (int i = 0; i < samples; ++i) {
        FM_BatteryPage_sample(&page, in);
        in->ticks_10ms += step;
        in->pack[0].remaining_mah = (uint16_t)(in->pack[0].remaining_mah - drain);
    }
}

UTEST(battery_page, genuine_battery)
{
    reset();
    const struct FM_BatteryPageInput in = body(2084, 93, 50, 1042);
    draw(&in);
    ASSERT_TRUE(text_at(102, 146) != 0);
    ASSERT_STREQ("2084", text_at(102, 146)->string);
    ASSERT_STREQ("mAh", text_at(102 + 4 * 42 + 16, 182)->string);
    const struct call *health = find("BATTERY HEALTH 93%");
    ASSERT_TRUE(health != 0);
    ASSERT_EQ(DIM, health->rgb);
    ASSERT_EQ(5, boxes_at(102, 268)); /* track and four zones */
    ASSERT_STREQ("50% / --", time_text());
    ASSERT_TRUE(find("BACK") && find("EXIT"));
}

UTEST(battery_page, health_zones)
{
    static const struct { int health, full, zones, width; uint32_t rgb; } expected[] = {
        {100, 2200, 4, 580, 0x467debu}, {80, 1760, 3, 464, 0x46af3cu},
        {50, 1100, 2, 290, 0xe1c83cu}, {20, 440, 1, 116, 0xd72d28u},
    };
    for (int i = 0; i < 4; ++i) {
        const struct FM_BatteryPageInput in = body(expected[i].full, expected[i].health, 50, 100);
        draw(&in);
        ASSERT_EQ(expected[i].zones + 1, boxes_at(102, 268));
        /* The panel's three boxes, then the track, then the longest zone. */
        const struct call *zone = 0;
        for (int k = 0, seen = 0; k < call_count && !zone; ++k)
            if (!calls[k].is_text && calls[k].y == 268 && seen++ == 1)
                zone = &calls[k];
        ASSERT_TRUE(zone != 0);
        ASSERT_EQ(expected[i].width, zone->w);
        ASSERT_EQ(expected[i].rgb, zone->rgb);
    }
}

UTEST(battery_page, worn_battery_is_low)
{
    const struct FM_BatteryPageInput in = body(1738, 79, 50, 869);
    draw(&in);
    const struct call *health = find("BATTERY HEALTH 79% - LOW");
    ASSERT_TRUE(health != 0);
    ASSERT_EQ(WARN, health->rgb);
}

UTEST(battery_page, contradicting_battery_is_unreliable)
{
    reset();
    struct FM_BatteryPageInput in = body(1230, 100, 40, 1000);
    run(&in, 5, 1500, 5);
    draw(&in);
    ASSERT_TRUE(find("BATTERY DATA UNRELIABLE") != 0);
    ASSERT_EQ(WARN, find("BATTERY DATA UNRELIABLE")->rgb);
    ASSERT_EQ(0, boxes_at(102, 268));
    ASSERT_STREQ("40% / --", time_text());
}

UTEST(battery_page, no_battery)
{
    reset();
    struct FM_BatteryPageInput in = body(2084, 93, 50, 1042);
    in.pack[0].present = 0;
    draw(&in);
    ASSERT_STREQ("--", text_at(102, 146)->string);
    ASSERT_STREQ("--", time_text());
    ASSERT_EQ(0, boxes_at(102, 268));

    /* Implausible values count as no battery. */
    static const int bad[][2] = {{99, 5}, {10000, 100}, {2084, 0}, {2084, 101}};
    for (int i = 0; i < 4; ++i) {
        in = body(bad[i][0], bad[i][1], 50, 1042);
        draw(&in);
        ASSERT_STREQ("--", text_at(102, 146)->string);
    }
}

UTEST(battery_page, usb_power_is_shown_and_clears_history)
{
    reset();
    struct FM_BatteryPageInput in = body(2000, 91, 50, 1000);
    run(&in, 5, 1500, 5);
    in.usb_power = 1;
    draw(&in);
    ASSERT_STREQ("50% / USB POWER", time_text());
    FM_BatteryPage_sample(&page, &in);
    in.usb_power = 0;
    draw(&in);
    ASSERT_STREQ("50% / --", time_text());
}

UTEST(battery_page, steady_drain_gives_time)
{
    reset();
    struct FM_BatteryPageInput in = body(2000, 91, 50, 1000);
    FM_BatteryPage_sample(&page, &in);
    draw(&in);
    ASSERT_STREQ("50% / --", time_text());
    in = body(2000, 91, 50, 1000);
    run(&in, 5, 1500, 2); /* 8 mAh a minute, 1000 mAh usable: 125 minutes */
    draw(&in);
    ASSERT_STREQ("50% / 2H 05M", time_text());
    /* 12 characters of 14 units in a 640 layout, right edge at 682. */
    ASSERT_TRUE(text_at(682 - 12 * 14 * 720 / 640, 405) != 0);
    in.layout_w = 720;
    draw(&in);
    ASSERT_TRUE(text_at(682 - 12 * 16, 405) != 0);
    in.layout_w = 319;
    draw(&in);
    ASSERT_TRUE(text_at(682 - 12 * 14 * 720 / 640, 405) != 0);

    reset();
    in = body(2000, 91, 12, 1000);
    run(&in, 5, 1500, 2); /* 240 mAh usable */
    draw(&in);
    ASSERT_STREQ("12% / 30 MIN", time_text());
}

UTEST(battery_page, early_timer_still_counts)
{
    reset();
    struct FM_BatteryPageInput in = body(2000, 91, 50, 1000);
    run(&in, 2, 1400, 4); /* 4 mAh in 14 s: 58 minutes */
    draw(&in);
    ASSERT_STREQ("50% / 58 MIN", time_text());

    reset();
    in = body(2000, 91, 50, 1000);
    run(&in, 2, 1399, 4);
    draw(&in);
    ASSERT_STREQ("50% / --", time_text());
}

UTEST(battery_page, history_longer_than_the_ring)
{
    reset();
    struct FM_BatteryPageInput in = body(2000, 91, 50, 1900);
    run(&in, 45, 1500, 10);
    /* 40 samples at the new rate push the old one out completely. */
    run(&in, 40, 1500, 2);
    draw(&in);
    ASSERT_STREQ("50% / 2H 05M", time_text());
}

UTEST(battery_page, tick_counter_wrap)
{
    reset();
    struct FM_BatteryPageInput in = body(2000, 91, 50, 1000);
    in.ticks_10ms = 0u - 3700u;
    run(&in, 6, 1500, 2);
    draw(&in);
    ASSERT_STREQ("50% / 2H 05M", time_text());
}

UTEST(battery_page, battery_swap_resets)
{
    static const int swapped[] = {1500, 700};
    for (int i = 0; i < 2; ++i) {
        reset();
        struct FM_BatteryPageInput in = body(2000, 91, 50, 1000);
        run(&in, 5, 1500, 2);
        draw(&in);
        ASSERT_STREQ("50% / 2H 05M", time_text());
        in.pack[0].remaining_mah = (uint16_t)swapped[i];
        FM_BatteryPage_sample(&page, &in);
        draw(&in);
        ASSERT_STREQ("50% / --", time_text());
        in.ticks_10ms += 1500;
        in.pack[0].remaining_mah -= 4; /* measured from the new battery only: 1000 mAh at 16 a minute */
        FM_BatteryPage_sample(&page, &in);
        draw(&in);
        ASSERT_STREQ("50% / 1H 02M", time_text());
    }
}

UTEST(battery_page, three_batteries_with_an_empty_slot)
{
    reset();
    struct FM_BatteryPageInput in = body(2084, 93, 100, 2000);
    in.pack[2] = (struct FM_BatteryPack){50, 1738, 800, 79, 1};
    draw(&in);
    ASSERT_STREQ("BODY", text_at(102, 96)->string);
    ASSERT_STREQ("2084 mAh", text_at(320, 84)->string);
    ASSERT_STREQ("93%", text_at(608, 84)->string);
    ASSERT_EQ(INK, text_at(608, 84)->rgb);
    ASSERT_STREQ("GRIP L", text_at(102, 204)->string);
    ASSERT_STREQ("NO BATTERY", text_at(320, 204)->string);
    ASSERT_STREQ("GRIP R", text_at(102, 312)->string);
    ASSERT_STREQ("1738 mAh", text_at(320, 300)->string);
    ASSERT_STREQ("79%", text_at(608, 300)->string);
    ASSERT_EQ(WARN, text_at(608, 300)->rgb);
    ASSERT_STREQ("77% / --", time_text()); /* weighted by capacity */

    in.pack[2] = (struct FM_BatteryPack){50, 1230, 800, 100, 1};
    draw(&in);
    ASSERT_STREQ("--%", text_at(608, 300)->string);
    ASSERT_EQ(0, boxes_at(320, 346));
}

UTEST(battery_page, maximum_values_stay_in_the_buffer)
{
    reset();
    struct FM_BatteryPageInput in;
    memset(&in, 0xff, sizeof in);
    draw(&in); /* nothing plausible */
    ASSERT_STREQ("--", text_at(102, 146)->string);
    for (int i = 0; i < 3; ++i)
        in.pack[i] = (struct FM_BatteryPack){65535, 9999, 65535, 100, 1};
    draw(&in);
    ASSERT_STREQ("9999 mAh", text_at(320, 84)->string);
    ASSERT_STREQ("100% / USB POWER", time_text());
    ASSERT_LT(longest, 32);

    /* The longest time: a tiny drain over almost the whole tick range must not overflow. */
    reset();
    in = body(2200, 100, 65535, 65535);
    in.ticks_10ms = 0;
    FM_BatteryPage_sample(&page, &in);
    in.ticks_10ms = 0xffffffffu;
    in.pack[0].remaining_mah -= 3;
    FM_BatteryPage_sample(&page, &in);
    draw(&in);
    ASSERT_STREQ("100% / 99H 59M", time_text());
    ASSERT_LT(longest, 32);
}

UTEST_MAIN()
