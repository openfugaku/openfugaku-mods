/* bracket.c with the X-T3 5.11 facts: what each FILM SIMULATION BKT film store does under
 * FM_Development_setBracketSettings. The backup and the conversion tables are stubbed: a
 * custom setting's stored code is its developer code plus 0x40 (one conversion row per code),
 * and the DR table maps each code to itself.
 *
 * Built twice (c-tests.json): with the X-T3's film codes, stored as the developer reads them, and with
 * XPP_BKT_FILM_CONVERT, where the stored film goes through its conversion rows as the fields do
 * (X-S10 3.11, GFX100S 2.13), and XPP_BKT_OTHER_FILM_MODES, where frame 1 takes the current film (X-S10). */
#include "../../../../../targets/xt3-511.h"
#include "../bracket.c"
#include <assert.h>
#include <string.h>

enum {
    RECORD = XPP_BKT_RECORD_REQUEST + 0x470,
    FILM = XPP_BKT_RECORD_REQUEST + XPP_BKT_REQUEST_FILM,
    DRIVE = XPP_BKT_RECORD_REQUEST + XPP_BKT_REQUEST_DRIVE,
    DRANGE = XPP_BKT_RECORD_REQUEST + XPP_BKT_DRANGE_OFFSET,
    SHOT_FILM = 0,
    NO_ROW = 0xfe,
    PROPERTIES = 0x400,
};

#ifdef XPP_BKT_FILM_CONVERT
#define STORED_FILM(film) ((film) + 0x40)
#define UNKNOWN_FILM NO_ROW
#define AUTO_FILM 0
#else
#define STORED_FILM(film) (film)
#define UNKNOWN_FILM (XPP_BKT_FILM_LAST + 1)
#endif

static unsigned int saved[PROPERTIES][CUSTOM_SETTINGS];
static unsigned int field_rows[0x40 + 1][4], drange_rows[5][4];
#ifdef XPP_BKT_FILM_CONVERT
static unsigned int film_rows[0x40 + 2][4];
#endif
#define FIELD_TABLE(property, offset) [property] = field_rows[0],
const unsigned int *const setp_conv_tables[PROPERTIES] = {
    XPP_BKT_FIELDS(FIELD_TABLE)
    [XPP_BKT_DRANGE_PROPERTY] = drange_rows[0],
#ifdef XPP_BKT_FILM_CONVERT
    [XPP_BKT_FILM_PROPERTY] = film_rows[0],
#endif
};
#undef FIELD_TABLE

int backup_get(unsigned int property, unsigned int bank, unsigned int kind, unsigned int context)
{
    assert(property < PROPERTIES && !bank && !kind && context < CUSTOM_SETTINGS);
    return (int)saved[property][context];
}

#ifdef XPP_BKT_OTHER_FILM_MODES
enum { MODE_M = 0x24, MODE_OTHER = 9 };
static unsigned int current_film = STORED_FILM(SHOT_FILM);
volatile unsigned char input_record_mode[1] = {MODE_M};

unsigned int setp_get(unsigned int property, unsigned int index)
{
    assert(property == XPP_BKT_FILM_PROPERTY && !index);
    return current_film;
}
#endif

static void conversion_tables(void)
{
    for (unsigned int code = 0; code < 0x40; ++code) {
        field_rows[code][STORED_CODE] = code + 0x40;
        field_rows[code][DEVELOPER_CODE] = code;
    }
    field_rows[0x40][STORED_CODE] = 0xffff;
#ifdef XPP_BKT_FILM_CONVERT
    memcpy(film_rows, field_rows, 0x40 * sizeof film_rows[0]);
    film_rows[0x40][STORED_CODE] = AUTO_FILM;
    film_rows[0x40][DEVELOPER_CODE] = FILM_AUTO;
    film_rows[0x41][STORED_CODE] = 0xffff;
#endif
    for (unsigned int code = 0; code < 4; ++code)
        drange_rows[code][STORED_CODE] = drange_rows[code][DEVELOPER_CODE] = code;
    drange_rows[4][STORED_CODE] = 0xffff;
}

/* A frame-1 record as still_record_setup leaves it before the film store: the shot's
 * settings, its own film, drive 6, and a recognizable byte everywhere else. */
static void shot_record(unsigned char *record)
{
    memset(record, 0x5a, RECORD);
    record[DRIVE] = XPP_BKT_FILM_DRIVE;
    record[FILM] = SHOT_FILM;
    record[DRANGE] = 2;
    for (unsigned int i = 0; i < sizeof fields / sizeof fields[0]; ++i)
        record[XPP_BKT_RECORD_REQUEST + fields[i].offset] = 0x11;
}

static void save_setting(unsigned int setting, unsigned int film, unsigned int stored_code, unsigned int drange)
{
    saved[XPP_BKT_FILM_PROPERTY][setting] = film;
    for (unsigned int i = 0; i < sizeof fields / sizeof fields[0]; ++i)
        saved[fields[i].property][setting] = stored_code;
    saved[XPP_BKT_DRANGE_PROPERTY][setting] = drange;
}

static void plan(bool on, int8_t frame2, int8_t frame3)
{
    FM_Development_setBracketSettings((struct FM_BracketSettings){
        .on = on,
        .count = 2,
        .later = {frame2, frame3, FM_BRACKET_SHOT_SETTINGS, FM_BRACKET_SHOT_SETTINGS, FM_BRACKET_SHOT_SETTINGS},
    });
}

static void stock_films_while_off(void)
{
    unsigned char frame1[RECORD], frame2[RECORD];
    plan(false, 2, 2);
    shot_record(frame1);
    FM_Development_bracketFilm(frame1, 1, 3);
    assert(frame1[FILM] == 3);
    memcpy(frame2, frame1, RECORD);
    FM_Development_bracketFilm(frame2, 2, 1);
    assert(frame2[FILM] == 1);
    frame2[FILM] = frame1[FILM];
    assert(!memcmp(frame1, frame2, RECORD));
}

static void custom_settings_frames(void)
{
    unsigned char frame1[RECORD], frame2[RECORD], frame3[RECORD], shot[RECORD];
    plan(true, 2, FM_BRACKET_SHOT_SETTINGS);
    save_setting(2, STORED_FILM(0x13), 0x45, 3);
    shot_record(frame1);
    memcpy(shot, frame1, RECORD);
    /* Frame 1 keeps the shot's film and every other value. */
    FM_Development_bracketFilm(frame1, 1, 3);
    assert(!memcmp(frame1, shot, RECORD));
    /* Frame 2 = C3: the copy of frame 1 takes C3's film, fields and DR400. */
    memcpy(frame2, frame1, RECORD);
    FM_Development_bracketFilm(frame2, 2, 1);
    assert(frame2[FILM] == 0x13 && frame2[DRANGE] == 3);
    for (unsigned int i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
        unsigned int offset = XPP_BKT_RECORD_REQUEST + fields[i].offset;
        assert(frame2[offset] == 5);
        frame2[offset] = shot[offset];
    }
    frame2[FILM] = shot[FILM];
    frame2[DRANGE] = shot[DRANGE];
    assert(!memcmp(frame2, shot, RECORD));
    /* Frame 3 = the shot's settings: the copy stays, without the bracket film. */
    memcpy(frame3, frame1, RECORD);
    FM_Development_bracketFilm(frame3, 3, 0xe);
    assert(!memcmp(frame3, shot, RECORD));
}

static void unconverted_values_keep_the_copy(void)
{
    unsigned char frame1[RECORD], frame2[RECORD];
    plan(true, 0, 0);
    /* A film past ACROS G (or without a conversion row), codes without a conversion row and DR AUTO change nothing. */
    save_setting(0, UNKNOWN_FILM, NO_ROW, 0);
    shot_record(frame1);
    FM_Development_bracketFilm(frame1, 1, 3);
    memcpy(frame2, frame1, RECORD);
    FM_Development_bracketFilm(frame2, 2, 1);
    assert(!memcmp(frame1, frame2, RECORD));
}

#ifdef XPP_BKT_FILM_CONVERT
static void an_auto_film_keeps_the_shots(void)
{
    unsigned char frame1[RECORD], frame2[RECORD];
    plan(true, 1, 1);
    save_setting(1, AUTO_FILM, 0x45, 0);
    shot_record(frame1);
    FM_Development_bracketFilm(frame1, 1, 3);
    memcpy(frame2, frame1, RECORD);
    FM_Development_bracketFilm(frame2, 2, 1);
    assert(frame2[FILM] == SHOT_FILM && frame2[XPP_BKT_RECORD_REQUEST + fields[0].offset] == 5);
}
#endif

#ifdef XPP_BKT_OTHER_FILM_MODES
static unsigned char first_frame_film(bool on, unsigned char mode, unsigned int stored_film)
{
    unsigned char frame1[RECORD], shot_before[RECORD];
    plan(on, 2, 2);
    shot_record(frame1);
    memcpy(shot_before, frame1, RECORD);
    input_record_mode[0] = mode;
    current_film = stored_film;
    FM_Development_bracketFilm(frame1, 1, 5);
    input_record_mode[0] = MODE_M;
    current_film = STORED_FILM(SHOT_FILM);
    shot_before[FILM] = frame1[FILM];
    assert(!memcmp(frame1, shot_before, RECORD));
    return frame1[FILM];
}

/* The request holds PROVIA whatever film the user chose: frame 1 takes the setting. */
static void frame_one_takes_the_current_film(void)
{
    assert(first_frame_film(true, MODE_M, STORED_FILM(3)) == 3);
    assert(first_frame_film(true, MODE_OTHER, STORED_FILM(3)) == SHOT_FILM);
    assert(first_frame_film(true, MODE_M, AUTO_FILM) == SHOT_FILM);
    assert(first_frame_film(false, MODE_M, STORED_FILM(3)) == 5);
}
#endif

static void a_shot_keeps_its_plan(void)
{
    unsigned char frame1[RECORD], frame2[RECORD];
    plan(true, 2, 2);
    save_setting(2, STORED_FILM(0xe), 0x45, 1);
    shot_record(frame1);
    FM_Development_bracketFilm(frame1, 1, 3);
    /* Turned off between frames 1 and 2: the shot's frames still take the settings. */
    plan(false, 2, 2);
    memcpy(frame2, frame1, RECORD);
    FM_Development_bracketFilm(frame2, 2, 1);
    assert(frame2[FILM] == 0xe && frame2[DRANGE] == 1);
}

static void another_drive_is_stock(void)
{
    unsigned char frame1[RECORD], frame2[RECORD];
    plan(true, 2, 2);
    shot_record(frame1);
    frame1[DRIVE] = 0;
    FM_Development_bracketFilm(frame1, 1, 3);
    assert(frame1[FILM] == 3);
    memcpy(frame2, frame1, RECORD);
    FM_Development_bracketFilm(frame2, 2, 1);
    assert(frame2[FILM] == 1 && frame2[DRANGE] == 2);
}

int main(void)
{
    conversion_tables();
    stock_films_while_off();
    custom_settings_frames();
    unconverted_values_keep_the_copy();
#ifdef XPP_BKT_FILM_CONVERT
    an_auto_film_keeps_the_shots();
    FM_Development_bracketProbe[0] -= 2;
#endif
#ifdef XPP_BKT_OTHER_FILM_MODES
    frame_one_takes_the_current_film();
    FM_Development_bracketProbe[0] -= 4;
#endif
    a_shot_keeps_its_plan();
    another_drive_is_stock();
    assert(FM_Development_bracketProbe[0] == 11);
    return 0;
}
