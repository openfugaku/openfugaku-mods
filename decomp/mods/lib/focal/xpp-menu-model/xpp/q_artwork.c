/* What Q knows about the stock artwork it draws. Measuring one parses its
 * whole path list, and the open page reads all 16 tiles again on every UI
 * step, so each artwork is parsed once. */
#include "q_artwork.h"
#include "focal_q_menu.h"
#include "xpp_focal_q.h"

/* 16 tiles of two pieces, a box laid over a piece, and the value strip's
 * neighbors. The oldest entry gives way. */
enum { Q_MEASURED = 48 };
static struct FM_XppQArtwork measured[Q_MEASURED];
static unsigned int measured_next;

const struct FM_XppQArtwork *FM_XppQ_measure(unsigned int id, unsigned int height,
                                             enum FM_XppQInk ink)
{
    struct FM_XppQArtwork *entry;
    unsigned int index, width = 0, left = 0, columns = 0;
    for (index = 0; index < Q_MEASURED; ++index) {
        entry = &measured[index];
        if (entry->id == id && entry->height == height && entry->kind == ink) return entry;
    }
    entry = &measured[measured_next];
    measured_next = (measured_next + 1u) % Q_MEASURED;
    *entry = (struct FM_XppQArtwork){.id = id, .height = (unsigned short)height,
                                     .kind = (unsigned char)ink};
    if (!FM_XppQ_drawableWidth(id, height, &width)) return entry;
    entry->drawable = 1;
    entry->width = (unsigned short)width;
    if (FM_XppQ_artworkInkOf(id, width, ink, &left, &columns)) {
        entry->left = (unsigned short)left;
        entry->ink = (unsigned short)columns;
    }
    return entry;
}

/* Artwork handed out as a Q value: stock menu artwork drawn in the Q value
 * palette, not its own colors. One bit for each icon number: stock's icons and
 * the mods' after them (lib/xpp-icons) stay below Q_ICONS. A list of the IDs
 * seen filled up, and artwork first shown after that lost the palette until
 * the camera was turned off. */
enum { Q_ICONS = 0x1000, Q_ICON_WORD_BITS = 32 };
static unsigned int recorded[Q_ICONS / Q_ICON_WORD_BITS];

static int icon_number(unsigned int id, unsigned int *number)
{
    *number = id & 0xffffffu;
    return (id >> 24) == 0xffu && *number < Q_ICONS;
}

int Focalized_qArtwork(unsigned int id)
{
    unsigned int number;
    return icon_number(id, &number) &&
        (recorded[number / Q_ICON_WORD_BITS] >> (number % Q_ICON_WORD_BITS) & 1u) != 0;
}

void FM_XppQ_recordArtwork(unsigned int id)
{
    unsigned int number;
    if (icon_number(id, &number))
        recorded[number / Q_ICON_WORD_BITS] |= 1u << (number % Q_ICON_WORD_BITS);
}
