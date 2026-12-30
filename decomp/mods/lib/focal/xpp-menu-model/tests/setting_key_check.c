/* Host check of FM_XppStock_settingKey (xpp/reader.c) against stock's shared Fn property. Stock's getter answers
 * the first Fn property for the button the Fn index names; every other property answers for itself. The index is
 * the last button pressed while shooting. Also checks join_caption, MOVIE MODE's rate and
 * the pictograms a menu row keeps. test_setting_key.py builds it with each body's target facts. */
#include "xpp/reader.c"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum { ISO_KEY = 77, OTHER_PROPERTY = 0x10, OTHER_KEY = 55 };

volatile unsigned char check_fn_index;
#ifdef XPP_LARGE_INDICATOR_PROPERTY
volatile unsigned char ui_info[0x82b6];
#endif

static unsigned int held(unsigned int button) { return 100u + button; }

unsigned int xpp_menu_effective_key(unsigned int property)
{
    const unsigned int button = property - XPP_FN_PROPERTY;
#ifdef XPP_LARGE_INDICATOR_PROPERTY
    /* Stock's getter answers L1's property for the row it has open. */
    if (property == XPP_LARGE_INDICATOR_PROPERTY) return 200u + *XPP_UI_INFO_LARGE_INDICATOR;
#endif
    if (!button) return held(check_fn_index);
    return button < XPP_FN_PROPERTIES ? held(button) : OTHER_KEY;
}

unsigned int menu_shown_value(unsigned int mode, unsigned int query, unsigned int table, unsigned int property)
{
    (void)mode; (void)query; (void)table; (void)property;
    return ISO_KEY;
}

static void check_captions(void)
{
    /* X-T20 2.11 stock captions: the break stands on either side of the pictogram. */
    static const char *const captions[][2] = {
        {"\n\xef\x82\x8e" "FACE ON/EYE OFF", "\xef\x82\x8e" "FACE ON/EYE OFF"},
        {"\xef\x8b\x97\n" "FACE ON/EYE AUTO", "\xef\x8b\x97" "FACE ON/EYE AUTO"},
        {"\xef\x8b\x98" "FACE ON/LEFT EYE PRIORITY", "\xef\x8b\x98" "FACE ON/LEFT EYE PRIORITY"},
        {"FACE OFF/EYE OFF", "FACE OFF/EYE OFF"},
        {"TWO\nLINES", "TWO\nLINES"},
        {"\n", ""},
        {"", ""},
    };
    for (unsigned int i = 0; i < sizeof captions / sizeof *captions; ++i) {
        char text[FOCAL_TEXT_BYTES];
        strcpy(text, captions[i][0]);
        join_caption(text);
        CHECK(!strcmp(text, captions[i][1]));
    }
}

static void check_rates(void)
{
    /* X-T20 2.11 MOVIE MODE: the picture stands apart from "lines/rate". */
    struct Focal_Row row = {.value_glyph = 0xf08eu};
    strcpy(row.value.utf8, "1080/59.94P");
    CHECK(keep_rate(&row) && !strcmp(row.value.utf8, "59.94P"));
    CHECK(!keep_rate(&row) && !strcmp(row.value.utf8, "59.94P"));
    /* A caption without its picture keeps the lines too. */
    row.value_glyph = 0;
    strcpy(row.value.utf8, "1080/59.94P");
    CHECK(!keep_rate(&row) && !strcmp(row.value.utf8, "1080/59.94P"));
}

static void check_large_indicators(void)
{
#ifdef XPP_LARGE_INDICATOR_PROPERTY
    /* L1 to R4, rows 2 to 9, whichever row stock last had open. */
    for (unsigned int opened = 0; opened < 10u; ++opened) {
        *XPP_UI_INFO_LARGE_INDICATOR = (unsigned char)opened;
        for (unsigned int row = 2; row < 10u; ++row) {
            unsigned int request;
            unsigned char slot;
            const unsigned int property = XPP_LARGE_INDICATOR_PROPERTY + row - 2u;
            CHECK(FM_XppStock_sharedSlot(property, &request, &slot) == XPP_UI_INFO_LARGE_INDICATOR);
            CHECK(request == XPP_LARGE_INDICATOR_PROPERTY && slot == row);
            CHECK(FM_XppStock_settingKey(property) == 200u + row);
            CHECK(*XPP_UI_INFO_LARGE_INDICATOR == opened);
        }
    }
#endif
}

void Focal_textSet(struct Focal_Text *text, const char *utf8) { snprintf(text->utf8, sizeof text->utf8, "%s", utf8); }

/* lib/glyphs, for the pictograms' three bytes. */
unsigned int x70_utf8_encode(char *out, unsigned int code)
{
    out[0] = (char)(0xe0u | code >> 12);
    out[1] = (char)(0x80u | (code >> 6 & 0x3fu));
    out[2] = (char)(0x80u | (code & 0x3fu));
    return 3;
}

#define PICTOGRAM_A "\xef\x8d\xae"
#define PICTOGRAM_B "\xef\x8d\xaf"

static void check_pictograms(void)
{
    /* The value as shown: its separate leading pictogram, then its text. */
    static const struct {
        const char *caption, *text;
        unsigned int glyph;
    } values[] = {
        /* SHUTTER TYPE: the plus stands beside the word before it. */
        {PICTOGRAM_A "MECHANICAL+ " PICTOGRAM_B "ELECTRONIC", PICTOGRAM_A "+" PICTOGRAM_B, 0},
        {PICTOGRAM_A "MECHANICAL SHUTTER", "", 0xf36eu},
        {PICTOGRAM_A "ONE " PICTOGRAM_B "TWO", PICTOGRAM_B, 0xf36eu},
        {PICTOGRAM_A PICTOGRAM_B, PICTOGRAM_A PICTOGRAM_B, 0},
        {PICTOGRAM_A "+" PICTOGRAM_B, PICTOGRAM_A "+" PICTOGRAM_B, 0},
        {PICTOGRAM_A "A+B " PICTOGRAM_B "TWO", PICTOGRAM_B, 0xf36eu},
        {"FINE+RAW", "FINE+RAW", 0},
    };
    for (unsigned int i = 0; i < sizeof values / sizeof *values; ++i) {
        struct Focal_Row row = {0};
        FM_XppStock_setValueText(&row, values[i].caption);
        menu_value_artwork(&row);
        CHECK(!strcmp(row.value.utf8, values[i].text));
        CHECK(row.value_glyph == values[i].glyph);
    }
}

int main(void)
{
    check_captions();
    check_pictograms();
    check_rates();
    check_large_indicators();
    for (unsigned int pressed = 0; pressed < XPP_FN_PROPERTIES; ++pressed) {
        check_fn_index = (unsigned char)pressed;
        for (unsigned int button = 0; button < XPP_FN_PROPERTIES; ++button) {
            CHECK(FM_XppStock_settingKey(XPP_FN_PROPERTY + button) == held(button));
            CHECK(check_fn_index == pressed);
        }
        CHECK(FM_XppStock_settingKey(OTHER_PROPERTY) == OTHER_KEY);
        CHECK(FM_XppStock_settingKey(XPP_FOCAL_Q_PROP_ISO) == ISO_KEY);
        CHECK(check_fn_index == pressed);
    }
    return 0;
}
