/* Host stand-ins for the firmware's icon_table, the mod's xpp_icon_table and lib/films/xt3-packs. */
#include "x70_json.h"

struct record { unsigned short width, height; unsigned int kind; const void *data; };
struct record icon_table[0xcdc];
struct record xpp_icon_table[11 + 15];

const unsigned char *film_xt3_pack_blobs[2][21][3];
unsigned int film_xt3_pack_stock_ids[16][3];

/* This harness checks the icon choice and does not collect settings errors. */
int x70_json_parse(struct x70_json *document, const char *text, int length,
                   jsmntok_t *tokens, int capacity)
{
    return FM_JsonParse(document, text, length, tokens, capacity, NULL);
}
