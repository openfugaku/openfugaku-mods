/* RECEIVE BY SOUND through its document path: payloads of versions 1
 * (TLV), 2 (compact) and 3 (share) become the reviewed document, the
 * rows come from that document, and the import goes through
 * FM_Recipes_importDocument (xpp/catalog.c, included here as in
 * import_document_check.c so the check can set the catalog's state). */
#include <stdio.h>
#include <stddef.h>
#include <string.h>

extern void free(void *);   /* the target header ahead of the system ones */

#include "card_stubs.h"
#include "fm_cardio.h"
#include "receive.h"
#include "../xpp/catalog.c"

static int failures;

#define EXPECT(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

/* SPEC 6.2 vector A (TLV, version 1). */
static const unsigned char vector_a[] = {
    0x01, 0xb0, 0x0d, 0x4b, 0x6f, 0x64, 0x61, 0x63, 0x68, 0x72, 0x6f, 0x6d, 0x65, 0x20, 0x36, 0x34,
    0xb1, 0x0c, 0x50, 0x68, 0x6f, 0x74, 0x6f, 0x67, 0x72, 0x61, 0x70, 0x68, 0x65, 0x72, 0x01, 0x03,
    0x02, 0x01, 0x03, 0x01, 0x05, 0x02, 0x06, 0xfb, 0x07, 0x00, 0x08, 0x02, 0x09, 0x02, 0x0a, 0x01,
    0x0b, 0xfe, 0x52, 0xff, 0xff, 0x54, 0xc8, 0x00, 0x55, 0x80, 0x0c, 0x56, 0x3c, 0x00, 0x13, 0xff,
};
/* The same recipe as a compact payload (version 2, sender compact.ts). */
static const unsigned char compact_a[] = {
    0x02, 0x1a, 0x2b, 0x22, 0x33, 0x29, 0x00, 0x57, 0x61, 0x74, 0xbc, 0xdb, 0xb1, 0x59, 0x4c, 0xef,
    0x81, 0xdf, 0x30, 0x42, 0xc5, 0x80,
};
/* Version 3: byte 3, then the share URL's heatshrink stream for
 * {"name":"Soft Color","film_simulation":"Astia","highlight":-1,"color":-2}. */
static const unsigned char share_soft[] = {
    0x03, 0xbd, 0xc8, 0xad, 0xd6, 0x1b, 0x6d, 0x96, 0x45, 0x3a, 0x91, 0x54, 0xed, 0xf6, 0x6b, 0xa4,
    0x82, 0x87, 0x6f, 0xb6, 0x5b, 0xee, 0x52, 0x29, 0x64, 0x8a, 0xcd, 0x69, 0xb6, 0x5b, 0x6b, 0xf7,
    0x3b, 0x4d, 0xb6, 0xeb, 0x6c, 0xb0, 0xdd, 0x2d, 0x36, 0xfb, 0x74, 0x8a, 0x75, 0x22, 0xa0, 0xdc,
    0xee, 0x96, 0x9b, 0x0c, 0x8a, 0x59, 0x22, 0xb4, 0x5a, 0x6c, 0xf6, 0x8b, 0x65, 0xa6, 0xcf, 0x68,
    0xba, 0x48, 0xa7, 0x52, 0xd9, 0x8c, 0xb2, 0x45, 0x63, 0xb7, 0xdb, 0x2d, 0xf7, 0x29, 0x14, 0xea,
    0x5b, 0x32, 0xbe, 0x80,
};

static void reset_queue(void)
{
    if (save_import) { free(save_import); save_import = 0; }
    rx_save_pending = 0;
    rx_save_result = 0;
}

static void expect_row(unsigned int index, const char *label, const char *value)
{
    char got_label[48], got_value[48];
    EXPECT(recipes_receive_row(index, got_label, sizeof got_label, got_value, sizeof got_value) == 1);
    EXPECT(strcmp(got_label, label) == 0);
    EXPECT(strcmp(got_value, value) == 0);
    if (strcmp(got_label, label) || strcmp(got_value, value))
        fprintf(stderr, "  row %u: %s = %s (want %s = %s)\n", index, got_label, got_value, label, value);
}

static void land_import(void)
{
    int result = -99;
    EXPECT(recipes_receive_poll(&result) == 1);
    rx_save_pending = 0;
    rx_save_result = 1;
    EXPECT(recipes_receive_poll(&result) == 0);
    EXPECT(result == 0);
    reset_queue();
}

/* A recipe with a film of its own, {"name":"Gold","film_simulation":"203GOLD.JSN","color":-2} over bundle_film. */
static const char bundle_url[] =
    "https://fujimod.com/bundle#?v1=vcis1ptltkU6AcbFYbnZQHGRXC5W-7WmwyKWSK3WG2gedHt9sskivoHDcrLY7TcAQIKBsYIjb7kBAy2ZAoIdnX7nabbdbZYbpabfbguKZTCZ0en0yiS6lVOnCH99";
static const char bundle_film[] = "{\"base\":\"provia\",\"name\":\"Gold\"}";

static void put_on_card(const char *name, const char *text)
{
    strcpy(fake_card.file[fake_card.files].name, name);
    fake_card.file[fake_card.files++].text = text;
}

static void start_bundle(void)
{
    fake_card.reads = fake_card.writes = 0;
    EXPECT(recipes_receive_review_url(bundle_url, sizeof bundle_url - 1) == 0);
    EXPECT(recipes_receive_import() == 0);
    EXPECT(!rx_save_pending);            /* the recipe waits for its film */
}

/* Ends every card request until the film's part is over. */
static int run_card(int ok)
{
    int result = -99;
    for (int i = 0; i < 40 && recipes_receive_film_poll(&result); ++i) fake_card_finish(ok);
    EXPECT(recipes_receive_film_poll(&result) == 0);
    return result;
}

static void check_bundle(void)
{
    static char other[sizeof bundle_film];
    int result;
    memcpy(other, bundle_film, sizeof other);
    other[sizeof other - 3] = '!';

    /* A new film takes the lowest free number, also past one whose document is gone. */
    fake_card.files = 0;
    put_on_card("200A.JSN", other);
    put_on_card("201B.LUT", "x");
    start_bundle();
    EXPECT(recipes_receive_import() == -16);
    EXPECT(recipes_receive_review_url(bundle_url, sizeof bundle_url - 1) == -16);
    EXPECT(run_card(1) == 0);
    EXPECT(fake_card.writes == 1 && !strcmp(fake_card.written, "202GOLD.JSN") && !strcmp(fake_card.text, bundle_film));
    EXPECT(rx_save_pending && save_import && !strcmp(save_import->film_simulation, "202GOLD.JSN"));
    land_import();

    /* The same film is used again, behind others of its size too. */
    fake_card.files = 0;
    put_on_card("200A.JSN", other);
    put_on_card("204C.JSN", other);
    put_on_card("207MINE.JSN", bundle_film);
    start_bundle();
    EXPECT(run_card(1) == 0);
    EXPECT(fake_card.reads == 3 && !fake_card.writes);
    EXPECT(save_import && !strcmp(save_import->film_simulation, "207MINE.JSN"));
    land_import();

    /* No free number: the recipe does not come either, and says why. */
    fake_card.files = 0;
    for (int id = 200; id <= 215; ++id) {
        static char names[16][13];
        sprintf(names[id - 200], "%dX.JSN", id);
        put_on_card(names[id - 200], "{}");
    }
    start_bundle();
    EXPECT(run_card(1) == -28 && !rx_save_pending);
    EXPECT(recipes_receive_poll(&result) == 0 && result == -28);

    /* A failed card keeps the review for another try, and does not fail the imports after it. */
    fake_card.files = 0;
    start_bundle();
    EXPECT(run_card(0) == -5 && !rx_save_pending);
    EXPECT(recipes_receive_import() == 0);
    EXPECT(run_card(1) == 0 && !strcmp(fake_card.written, "200GOLD.JSN"));
    land_import();
    start_bundle();
    EXPECT(run_card(0) == -5);
    EXPECT(recipes_receive_review(share_soft, sizeof share_soft) == 0);
    EXPECT(recipes_receive_import() == 0);
    land_import();

    /* Another card: nothing of the first one's listing is used. */
    start_bundle();
    ++fake_card.epoch;
    EXPECT(run_card(1) == -5 && !fake_card.writes);
    fake_card.ready = 0;
    EXPECT(recipes_receive_import() == -5);
    fake_card.ready = 1;

    /* A sleep during the listing or a comparison: nothing is written over a film that was not seen. */
    for (int steps = 0; steps < 2; ++steps) {
        fake_card.files = 0;
        put_on_card("200A.JSN", other);
        start_bundle();
        for (int i = 0; i < steps; ++i) {
            fake_card_finish(1);
            (void)recipes_receive_film_poll(&result);
        }
        fake_card_sleep();
        EXPECT(run_card(1) == -5 && !fake_card.writes);
    }

    /* The page closes while the film is on its way and another job takes the card: the next review ends the
     * film's part itself, and the imports after it come. */
    static struct FM_CardioJob others;
    fake_card.files = 0;
    start_bundle();
    fake_card_finish(1);
    EXPECT(FM_Cardio_read(&others, "DCIM", "A.JPG", other, 1) == 0);
    EXPECT(recipes_receive_review(share_soft, sizeof share_soft) == -16);
    fake_card_finish(1);
    EXPECT(recipes_receive_review(share_soft, sizeof share_soft) == -16 && fake_card.writes == 1);
    fake_card_finish(1);
    EXPECT(recipes_receive_review(share_soft, sizeof share_soft) == 0);
    EXPECT(save_import && !strcmp(save_import->film_simulation, "200GOLD.JSN"));
    land_import();

    /* The same with the card taken out. */
    start_bundle();
    ++fake_card.epoch;
    EXPECT(recipes_receive_review_url(bundle_url, sizeof bundle_url - 1) == 0);
    EXPECT(!rx_save_pending && recipes_receive_import() == 0);
    EXPECT(run_card(1) == 0);
    land_import();
}

/* Whether a received recipe naming only this field with this value keeps it: the review shows a row for it. */
static int field_kept(unsigned int type, unsigned int id, int value)
{
    unsigned char payload[] = {1, 0xb0, 1, 'X', 0, 0, 0};
    payload[4] = (unsigned char)(type << 6 | id);
    payload[5] = (unsigned char)value;
    payload[6] = (unsigned char)(value >> 8);
    return recipes_receive_review(payload, type ? 7 : 6) == 0 && recipes_receive_rows() == 2;
}

/* "ID COUNT" for every number field of the SPEC: how many values other than 0 a received recipe keeps with no
 * mod on the camera (the stubs own no setting). test_receive_fields.py compares it with the camera's settings. */
static void print_kept_fields(void)
{
    static const int wide[] = {200, 400, 800, 3200, 5600, -1};
    for (unsigned int id = 1; id < 64; ++id) {
        int kept = 0;
        for (int value = -9; value <= 20; ++value) kept += value && field_kept(0, id, value);
        for (unsigned int i = 0; i < sizeof wide / sizeof wide[0]; ++i) kept += field_kept(1, id, wide[i]);
        printf("%u %d\n", id, kept);
    }
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--kept-fields")) {
        print_kept_fields();
        return 0;
    }
    rx_state = RX_READY;
    files_writable = 1;
    rx_count = 0;

    /* Version 1: the field decode's rows, from its document. */
    EXPECT(recipes_receive_review(vector_a, sizeof vector_a) == 0);
    EXPECT(strcmp(recipes_receive_name(), "Kodachrome 64") == 0);
    EXPECT(recipes_receive_rows() == 17);
    expect_row(0, "FILM", "Classic Chrome");
    expect_row(5, "HIGHLIGHT", "0");
    expect_row(16, "AUTHOR", "Photographer");
    EXPECT(recipes_receive_import() == 0);
    EXPECT(strcmp(save_values.name, "Kodachrome 64") == 0);
    /* The payload names ISO, AUTO1 base/maximum/shutter and EV: all five apply, even
     * where a value equals its default (the writer leaves those out). */
    EXPECT(save_import_exposure == (1u << 0 | 1u << 1 | 1u << 2 | 1u << 3 | 1u << 10));
    if (save_import_exposure != (1u << 0 | 1u << 1 | 1u << 2 | 1u << 3 | 1u << 10))
        fprintf(stderr, "  exposure presence 0x%x\n", save_import_exposure);
    land_import();

    /* GRAIN EFFECT is the camera's own on X-Processor Pro, with no mod behind it (the stubs have no owner):
     * a received strength is kept. AUTO, which the camera does not offer, is left out. */
    {
        unsigned char grain[sizeof vector_a + 4];
        memcpy(grain, vector_a, sizeof vector_a);
        memcpy(grain + sizeof vector_a, "\x0d\x02\x0e\x01", 4);
        EXPECT(recipes_receive_review(grain, sizeof grain) == 0);
        EXPECT(recipes_receive_rows() == 19);
        EXPECT(recipes_receive_import() == 0);
        EXPECT((save_values.present & 1u << RX_GRAIN) && save_values.value[RX_GRAIN] == 3 && save_values.grain_large);
        land_import();
        grain[sizeof vector_a + 1] = 3;
        EXPECT(recipes_receive_review(grain, sizeof vector_a + 2) == 0);
        EXPECT(recipes_receive_rows() == 17);
        EXPECT(recipes_receive_import() == 0);
        EXPECT(save_values.value[RX_GRAIN] <= 1);
        land_import();
    }

    /* Version 2 compact reaches the same document (no author in it; the
     * compact core names grain and chrome, both OFF here, so 18 rows). */
    EXPECT(recipes_receive_review(compact_a, sizeof compact_a) == 0);
    EXPECT(strcmp(recipes_receive_name(), "Kodachrome 64") == 0);
    EXPECT(recipes_receive_rows() == 18);
    expect_row(0, "FILM", "Classic Chrome");
    expect_row(10, "GRAIN", "OFF");
    expect_row(17, "NAME", "Kodachrome 64");
    EXPECT(recipes_receive_import() == 0);
    EXPECT(save_import_exposure == (1u << 0 | 1u << 1 | 1u << 2 | 1u << 3 | 1u << 10));
    land_import();

    /* Version 3: the rows of the decoded JSON, imported under a fresh name. */
    memset(&rx_recipes[0], 0, sizeof rx_recipes[0]);
    strcpy(rx_recipes[0].name, "Soft Color");
    rx_count = 1;
    EXPECT(recipes_receive_review(share_soft, sizeof share_soft) == 0);
    EXPECT(strcmp(recipes_receive_name(), "Soft Color") == 0);
    EXPECT(recipes_receive_rows() == 4);
    expect_row(0, "FILM", "Astia");
    expect_row(1, "HIGHLIGHT", "-1");
    expect_row(2, "COLOR", "-2");
    expect_row(3, "NAME", "Soft Color");
    EXPECT(recipes_receive_import() == 0);
    EXPECT(strcmp(save_values.name, "Soft Color 2") == 0);
    land_import();

    /* The same recipe from its share URL (a scanned QR code). A settings
     * URL is refused, as is a URL that is not a share URL. */
    {
        static const char url[] =
            "https://fujimod.com/recipe#?v1=vcit1httlkU6kVTt9mukgodvtlvuUilkis1ptltr9ztNtutssN0tNvt0inUioNzulpsMilkitFps9otlps9oukinUtmMskVjt9st9ykU6lsyvoA";
        static const char settings[] =
            "https://fujimod.com/settings#?v1=vciudjuVlstukU6vcis1ysNttNus9fs91tNkststNussinUis9vtlkstur9ysN0tNvkUskVzutyuVvutuskinUitlpt1lkV9voA&id=studio";
        static const char other[] = "https://example.com/recipe#?v1=vcit";
        EXPECT(recipes_receive_review_url(url, sizeof url - 1) == 0);
        EXPECT(strcmp(recipes_receive_name(), "Soft Color") == 0);
        EXPECT(recipes_receive_rows() == 4);
        expect_row(0, "FILM", "Astia");
        expect_row(3, "NAME", "Soft Color");
        EXPECT(recipes_receive_import() == 0);
        EXPECT(strcmp(save_values.name, "Soft Color 2") == 0);
        land_import();
        EXPECT(recipes_receive_review_url(settings, sizeof settings - 1) == -95);
        EXPECT(recipes_receive_import() < 0);
        EXPECT(recipes_receive_review_url(other, sizeof other - 1) == -22);
        EXPECT(recipes_receive_review_url(url, 40) == -22);
    }

    check_bundle();

    /* Refusals: a truncated share stream and an unknown version. */
    EXPECT(recipes_receive_review(share_soft, 4) < 0);
    {
        static const unsigned char unknown[] = {0x09, 0x01, 0x03};
        EXPECT(recipes_receive_review(unknown, sizeof unknown) < 0);
    }

    if (failures) {
        fprintf(stderr, "%d receive checks failed\n", failures);
        return 1;
    }
    printf("receive document passed\n");
    return 0;
}
