/* Q reads all 16 tiles on every UI step: artwork it has measured is not parsed
 * again, whatever its ID, and artwork it once drew keeps Q's colors however
 * many others came before it. */
#include "q_artwork.h"
#include "xpp_focal_q.h"
#include "utest.h"

static unsigned int parses;

int FM_XppQ_drawableWidth(unsigned int id, unsigned int height, unsigned int *width)
{
    ++parses;
    *width = height + (id & 0xfu);
    return (id & 0xffffffu) != 0x666u;
}

int FM_XppQ_artworkInkOf(unsigned int id, unsigned int width, enum FM_XppQInk which,
                         unsigned int *left, unsigned int *ink)
{
    (void)id;
    *left = which == FM_XPP_Q_INK_LAST_GROUP ? width / 2u : 1u;
    *ink = width - *left;
    return 1;
}

UTEST(xpp_q_artwork, a_page_of_tiles_is_parsed_once)
{
    unsigned int pass, tile;
    parses = 0;
    /* Two pieces a tile, 32 apart: the same place in a table of 32 keyed by
     * the ID's low bits. */
    for (pass = 0; pass < 10u; ++pass)
        for (tile = 0; tile < 16u; ++tile) {
            (void)FM_XppQ_measure(0xff000100u + tile, 47, FM_XPP_Q_INK_ALL);
            (void)FM_XppQ_measure(0xff000120u + tile, 47, FM_XPP_Q_INK_ALL);
        }
    EXPECT_EQ(parses, 32u);
}

UTEST(xpp_q_artwork, each_height_and_ink_is_its_own_measurement)
{
    const struct FM_XppQArtwork *art = FM_XppQ_measure(0xff000201u, 47, FM_XPP_Q_INK_ALL);
    EXPECT_EQ(art->width, 48u);
    EXPECT_EQ(art->left, 1u);
    art = FM_XppQ_measure(0xff000201u, 47, FM_XPP_Q_INK_LAST_GROUP);
    EXPECT_EQ(art->left, 24u);
    EXPECT_EQ(art->ink, 24u);
    art = FM_XppQ_measure(0xff000201u, 39, FM_XPP_Q_INK_ALL);
    EXPECT_EQ(art->width, 40u);
    EXPECT_FALSE(FM_XppQ_measure(0xff000666u, 47, FM_XPP_Q_INK_ALL)->drawable);
}

UTEST(xpp_q_artwork, every_artwork_q_drew_is_known)
{
    unsigned int number;
    for (number = 1; number <= 400u; ++number) FM_XppQ_recordArtwork(0xff000000u | number);
    for (number = 1; number <= 400u; ++number)
        ASSERT_TRUE(Focalized_qArtwork(0xff000000u | number));
    EXPECT_FALSE(Focalized_qArtwork(0xff000000u | 401u));
    EXPECT_FALSE(Focalized_qArtwork(0));
    EXPECT_FALSE(Focalized_qArtwork(5));
}

UTEST_MAIN();
