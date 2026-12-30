/* The film icon of a photo shot with an added film, in playback.
 *
 * Captures stamp MakerNote FilmMode 0xf100 + built-in or 0xf200 + card film
 * (film_metadata). Stock's playback decoder knows only its own codes and
 * records every other film as -1, so its playback screens draw no film. The
 * decoder hook records the added film's native ID instead; it travels with
 * that photo's record to the display, as stock's own film codes do.
 *
 * Each playback screen asks, film by film, whether the photo has that film
 * and at the first match draws that film's sprite at once. For an added film
 * with an icon the answer to Velvia, the first film every screen offers, is
 * yes, and that one sprite takes the film's icon. */
#include "api.h"
#include "x70mod.h"
#include "film_sims.h"
#include "fm_stock_display.h"
#include "fm_stock_display_packet.h"
#include "playback/browser/exif_metadata.h"

#define PHOTO_FILM_VELVIA 5             /* stock's playback film code */

int overlay_menu_option170_matches_when_not_mode4(int film);

static void photo_film_decode(void *destination, void *source)
{
    unsigned int mode = ((const union PlaybackExifMetadata *)source)->tags.value_4fe;
    unsigned int film = mode & 0xff;
    FM_STOCK(playback_decode_exif_metadata)(destination, source);
    if (mode >> 8 == 0xf1 && film < FILM_COUNT) film += FILM_FIRST;
    else if (mode >> 8 == 0xf2 && film <= FILM_USER_LAST - FILM_USER_FIRST) film += FILM_USER_FIRST;
    else return;
    ((union PlaybackDecodedMetadata *)destination)->record.value_d0 = (int)film;
}
FM_HOOK_ENTRY(playback_decode_exif_metadata, photo_film_decode);

/* The icon for the sprite stock draws next, or 0. */
static unsigned int photo_film_icon;

static int photo_film_matches(int film)
{
    int added;
    photo_film_icon = 0;
    if (film == PHOTO_FILM_VELVIA)
        for (added = FILM_FIRST; added <= FILM_USER_LAST; ++added)
            if (FM_STOCK(overlay_menu_option170_matches_when_not_mode4)(added))
                return (photo_film_icon = film_identity_icon(added)) != 0;
    return FM_STOCK(overlay_menu_option170_matches_when_not_mode4)(film);
}
FM_HOOK_ENTRY(overlay_menu_option170_matches_when_not_mode4, photo_film_matches);

struct photo_film_packet { unsigned int word[FM_STOCK_DISPLAY_PACKET_BYTES / 4]; };

/* The icon is square: it keeps the sprite's height, centered in its width. */
static void __attribute__((noinline)) photo_film_draw(const struct photo_film_packet *sprite,
                                                      const struct FM_StockDisplayChain *next)
{
    struct photo_film_packet packet = *sprite;
    unsigned int *size = &packet.word[FM_STOCK_DISPLAY_PACKET_SIZE / 4];
    unsigned int *position = &packet.word[FM_STOCK_DISPLAY_PACKET_POSITION / 4];
    unsigned int width = *size & 0xffff, height = *size >> 16;
    packet.word[FM_STOCK_DISPLAY_PACKET_ID / 4] = photo_film_icon;
    *position += (width - height) / 2;      /* left is the low halfword, on the screen */
    *size = height << 16 | height;
    photo_film_icon = 0;
    FM_StockDisplay_next(&packet, next);
}
static void photo_film_sprite(void *packet, const struct FM_StockDisplayChain *next)
{
    if (photo_film_icon) photo_film_draw(packet, next);
    else FM_StockDisplay_next(packet, next);
}
FM_STOCK_DISPLAY_FILTER(155, photo_film_sprite);
