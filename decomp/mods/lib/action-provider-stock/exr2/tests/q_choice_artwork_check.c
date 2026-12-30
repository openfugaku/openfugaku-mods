/* A choice with no stock popup artwork reads the Q menu's tile record for
 * the same setting and value: word 0, then word 1 when word 0 is a caption. */
#include "fm_stock_action.h"
#include "utest.h"

#define SETTING 0x1a4u
#define KEY 2

static unsigned int word0, word1, queries, query_root, query_setting, query_key;

int ui_menu_read_child_record_word(int root_index, int entry_id, int child_key, int word_index)
{
    ++queries;
    query_root = (unsigned int)root_index;
    query_setting = (unsigned int)entry_id;
    query_key = (unsigned int)child_key;
    return (int)(word_index ? word1 : word0);
}

/* A caption resource draws no artwork; a Q icon passes through. */
unsigned int FM_StockAction_stockArtwork(unsigned int resource)
{
    return resource == 0x3b5u ? 0u : resource;
}

UTEST(q_choice_artwork, a_choice_without_stock_artwork_reads_its_q_tile)
{
    word0 = 0xff000575u;
    word1 = 0;
    queries = 0;
    EXPECT_EQ(0xff000575u, FM_StockAction_qChoiceArtwork(SETTING, KEY));
    EXPECT_EQ(1u, queries);
    EXPECT_EQ(0xadu, query_root);
    EXPECT_EQ(SETTING, query_setting);
    EXPECT_EQ(KEY, query_key);
}

UTEST(q_choice_artwork, a_caption_word_falls_through_to_the_next)
{
    word0 = 0x3b5u;
    word1 = 0xff000572u;
    queries = 0;
    EXPECT_EQ(0xff000572u, FM_StockAction_qChoiceArtwork(SETTING, KEY));
    EXPECT_EQ(2u, queries);
    EXPECT_EQ(0xadu, query_root);
    EXPECT_EQ(SETTING, query_setting);
    EXPECT_EQ(KEY, query_key);
}

UTEST(q_choice_artwork, no_q_tile_artwork_returns_none)
{
    word0 = 0;
    word1 = 0;
    queries = 0;
    EXPECT_EQ(0u, FM_StockAction_qChoiceArtwork(SETTING, KEY));
    EXPECT_EQ(2u, queries);
    EXPECT_EQ(0xadu, query_root);
    EXPECT_EQ(SETTING, query_setting);
    EXPECT_EQ(KEY, query_key);
}

UTEST_MAIN()
