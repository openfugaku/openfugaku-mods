/* X-Processor 5 ALL-I and high bit rates (NOTES.md). The menu tables are in
 * arch/aarch64/menu.S; the recording screen's thunks in arch/aarch64/hooks.S
 * call here. */
#include <stdint.h>

#include "fm_art_substitutes.h"
#include "fm_event.h"
#include "movie_all_intra_xp5_target.generated.h"
#include "../include/fm_movie_all_intra.h"

/* The picture ids of the two added rates' tiles (NOTES.md). */
#define TILE_720 MOVIE_ALL_INTRA_XP5_MOVIE_ALL_INTRA_TILE_720
#define TILE_360 MOVIE_ALL_INTRA_XP5_MOVIE_ALL_INTRA_TILE_360
/* Codec setting values of the ALL-I rows. */
#define CODEC_420_ALL_I 3
#define CODEC_422_ALL_I 5

FM_EVENT_DEFINE(FM_MovieAllIntraTile);
FM_EVENT_DEFINE(FM_MovieAllIntraMark);

static void tile(const struct FM_StockArtAsked *ask)
{
    if (ask->id == TILE_720 || ask->id == TILE_360)
        FM_MovieAllIntraTile_emit(&(struct FM_MovieAllIntraTile){ask->id == TILE_720 ? 720 : 360, ask->art});
}
FM_ON(FM_StockArtAsked, tile);

/* index: the codec setting value less 3, as the drawing block holds it. */
const void *FM_MovieAllIntraXp5_template(uint64_t index, const void *h265, const void *all_intra)
{
    bool mark = false;
    bool intra = index + 3 == CODEC_420_ALL_I || index + 3 == CODEC_422_ALL_I;
    FM_MovieAllIntraMark_emit(&(struct FM_MovieAllIntraMark){intra, &mark});
    return mark ? all_intra : h265;
}
