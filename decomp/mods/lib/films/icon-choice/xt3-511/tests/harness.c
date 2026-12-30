/* Host test of film_icons.c: a pack switch stores the 63 film icon data words and nothing else. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "x70mod.h"

/* The test runs on the host without an SD card data region. */
#undef X70_DATA_REGION
#define X70_DATA_REGION(name)
#include "../film_icons.c"

#define P(x) ((void *)(uintptr_t)(x))
#define R sizeof(struct xpp_icon_record)
#define TABLES (0xcdc * R + 26 * R)
#define records ((struct xpp_icon_record *)xpp_icon_table)   /* the fake table is writable */

static int failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static void dump(unsigned char *to)
{
    memcpy(to, icon_table, 0xcdc * R);
    memcpy(to + 0xcdc * R, records, 26 * R);
}

static unsigned int record_count_changed(const unsigned char *a, const unsigned char *b, unsigned int *outside_data)
{
    unsigned int record, field, changed = 0;
    *outside_data = 0;
    for (record = 0; record < TABLES; record += R) {
        unsigned int differs = 0;
        for (field = 0; field < R; field++)
            if (a[record + field] != b[record + field]) {
                differs = 1;
                if (field < offsetof(struct xpp_icon_record, data)) (*outside_data)++;
            }
        changed += differs;
    }
    return changed;
}

static int decode_text(const char *text) { return film_icons_settings.decode(text, (int)strlen(text)); }

int main(void)
{
    unsigned int film, style, n, outside;
    unsigned int(*ids)[3] = (unsigned int(*)[3])film_xt3_pack_stock_ids;   /* the fakes are writable */
    const unsigned char *(*blobs)[21][3] = (const unsigned char *(*)[21][3])film_xt3_pack_blobs;
    static unsigned char stock[TABLES], now[TABLES];
    for (n = 0; n < 0xcdc; n++) icon_table[n] = (struct xpp_icon_record){36, 36, 1, P(0x200000 + 16 * n)};
    for (n = 0; n < 26; n++) records[n] = (struct xpp_icon_record){80, 48, 1, P(0xe90000 + 16 * n)};
    for (film = 0; film < 16; film++) {
        ids[film][0] = 0xff000737 + film;   /* any distinct stock ids */
        ids[film][1] = 0xff0007ac + film;
        ids[film][2] = 0xff0008f5 + film;
    }
    for (film = 0; film < 21; film++)
        for (style = 0; style < 3; style++) {
            blobs[0][film][style] = P(0xd90000 + 0x100 * (3 * film + style));
            blobs[1][film][style] = P(0xdb0000 + 0x100 * (3 * film + style));
        }
    dump(stock);

    film_xt3_icon_pack_select(1);
    dump(now);
    CHECK(record_count_changed(stock, now, &outside) == 63);   /* exactly the film icon records ... */
    CHECK(outside == 0);                                        /* ... and only their data words */
    for (film = 0; film < 21; film++)
        for (style = 0; style < 3; style++) {
            n = (film < 16 ? film_xt3_pack_stock_ids[film][style] : added_ids[film - 16][style]) & 0xffffff;
            CHECK(*data_word(0xff000000 | n) == film_xt3_pack_blobs[0][film][style]);
        }
    CHECK(film_icon_pack == 1);

    film_xt3_icon_pack_select(2);
    dump(now);
    CHECK(record_count_changed(stock, now, &outside) == 63 && outside == 0);
    CHECK(*data_word(film_xt3_pack_stock_ids[0][0]) == film_xt3_pack_blobs[1][0][0]);

    film_xt3_icon_pack_select(0);
    dump(now);
    CHECK(memcmp(stock, now, TABLES) == 0);                     /* STOCK restores every record */
    CHECK(film_icon_pack == 0);

    /* the section: stock / tiles / frames select; a refused text changes nothing */
    CHECK(decode_text("{\"pack\": \"tiles\"}") == 1 && film_icon_pack == 1);
    CHECK(decode_text("{\n  \"pack\": \"frames\"\n}") == 1 && film_icon_pack == 2);
    CHECK(decode_text("{\"pack\": \"neon\"}") == -22 && film_icon_pack == 2);
    CHECK(decode_text("{\"pack\": 3}") == -22 && film_icon_pack == 2);
    CHECK(decode_text("{\"pack\": \"tiles\", \"other\": 1}") == -22 && film_icon_pack == 2);
    CHECK(decode_text("{") == -22 && film_icon_pack == 2);
    CHECK(decode_text("{\"pack\": \"stock\"}") == 1 && film_icon_pack == 0);
    dump(now);
    CHECK(memcmp(stock, now, TABLES) == 0);
    {
        char out[64];
        struct x70_json_writer writer = X70_JSON_WRITER(out, sizeof out);
        film_icon_pack = 2;
        CHECK(film_icons_settings.encode(&writer) == 0);
        CHECK(x70_json_finish(&writer) > 0 && !strcmp(out, "{\"pack\":\"frames\"}"));
    }

    /* the boundary: 0xff000cdb is the last icon_table record, 0xff000cdc the first of xpp_icon_table */
    CHECK(data_word(0xff000cdb) == &icon_table[0xcdb].data);
    CHECK(data_word(0xff000cdc) == &records[0].data);
    CHECK(data_word(0xff000ce7) == &records[11].data);

    printf(failures ? "FAILED\n" : "OK\n");
    return failures != 0;
}
