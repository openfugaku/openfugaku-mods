/* The X-Processor 5 runtime arena: blocks are aligned and apart, a return
 * makes the room usable again whatever the order, and the counters say
 * what is held. */
#include "storage.h"
#include "utest.h"

#include <string.h>

enum { ARENA = 4096 };
static uint64_t memory[ARENA / 8 + 2] __attribute__((aligned(16)));
static struct FM_FocalHostXp5Storage storage;

static void *take(unsigned int bytes, unsigned int alignment)
{
    void *block = FM_FocalHostXp5Storage_take(&storage, bytes, alignment);
    if (block)
        memset(block, 0xa5, bytes);
    return block;
}

UTEST(runtime_xp5_storage, refuses_an_arena_it_cannot_manage)
{
    EXPECT_EQ(-1, FM_FocalHostXp5Storage_create(&storage, 0, ARENA));
    EXPECT_EQ(-1, FM_FocalHostXp5Storage_create(&storage, (char *)memory + 8, ARENA));
    EXPECT_EQ(-1, FM_FocalHostXp5Storage_create(&storage, memory, 16));
    EXPECT_TRUE(FM_FocalHostXp5Storage_take(&storage, 16, 16) == 0);
    EXPECT_EQ(-1, FM_FocalHostXp5Storage_give(&storage, memory));
}

UTEST(runtime_xp5_storage, blocks_are_aligned_apart_and_counted)
{
    unsigned char *a, *b, *c;
    ASSERT_EQ(0, FM_FocalHostXp5Storage_create(&storage, memory, ARENA));
    EXPECT_EQ((unsigned int)ARENA - 16u, FM_FocalHostXp5Storage_largestFree(&storage));
    a = take(100, 8);
    b = take(1, 64);
    c = take(700, 256);
    ASSERT_TRUE(a && b && c);
    EXPECT_EQ(0u, (unsigned int)((uintptr_t)a & 15u));
    EXPECT_EQ(0u, (unsigned int)((uintptr_t)b & 63u));
    EXPECT_EQ(0u, (unsigned int)((uintptr_t)c & 255u));
    EXPECT_TRUE(b >= a + 112 && c >= b + 16);
    EXPECT_TRUE(c + 700 <= (unsigned char *)memory + ARENA);
    EXPECT_EQ(3u, storage.use.blocks);
    EXPECT_EQ(112u + 16u + 704u, storage.use.used);
    EXPECT_EQ(storage.use.used, storage.use.peak);
    EXPECT_EQ(0u, storage.use.failures);
}

UTEST(runtime_xp5_storage, a_return_joins_its_neighbors_in_any_order)
{
    static const int orders[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    int order;
    for (order = 0; order < 6; ++order) {
        void *blocks[3];
        int index;
        ASSERT_EQ(0, FM_FocalHostXp5Storage_create(&storage, memory, ARENA));
        blocks[0] = take(1000, 16);
        blocks[1] = take(1000, 64);
        blocks[2] = take(1000, 16);
        ASSERT_TRUE(blocks[0] && blocks[1] && blocks[2]);
        EXPECT_TRUE(take(2000, 16) == 0);
        EXPECT_EQ(1u, storage.use.failures);
        for (index = 0; index < 3; ++index)
            EXPECT_EQ(0, FM_FocalHostXp5Storage_give(&storage, blocks[orders[order][index]]));
        EXPECT_EQ(0u, storage.use.used);
        EXPECT_EQ(0u, storage.use.blocks);
        EXPECT_EQ((unsigned int)ARENA - 16u, FM_FocalHostXp5Storage_largestFree(&storage));
        EXPECT_EQ(1008u + 1008u + 1008u, storage.use.peak);
    }
}

UTEST(runtime_xp5_storage, only_a_live_block_is_returned)
{
    unsigned char *a;
    ASSERT_EQ(0, FM_FocalHostXp5Storage_create(&storage, memory, ARENA));
    a = take(64, 16);
    ASSERT_TRUE(a != 0);
    EXPECT_EQ(-1, FM_FocalHostXp5Storage_give(&storage, a + 16));
    EXPECT_EQ(-1, FM_FocalHostXp5Storage_give(&storage, (char *)memory + ARENA));
    EXPECT_EQ(0, FM_FocalHostXp5Storage_give(&storage, a));
    EXPECT_EQ(-1, FM_FocalHostXp5Storage_give(&storage, a));
    EXPECT_EQ(0u, storage.use.blocks);
    /* The whole arena, to its last byte, and nothing more. */
    a = take(ARENA - 16, 16);
    ASSERT_TRUE(a != 0);
    EXPECT_TRUE(take(1, 16) == 0);
    EXPECT_TRUE(take(0, 16) == 0);
    EXPECT_TRUE(take(16, 24) == 0);
    EXPECT_EQ(0, FM_FocalHostXp5Storage_give(&storage, a));
}

UTEST_MAIN()
