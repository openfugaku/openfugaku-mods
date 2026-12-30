#include "held_keys.h"
#include "utest.h"

UTEST(runtime_held_keys, press_and_release)
{
    struct FM_FocalHeldKeys keys = {0};
    EXPECT_FALSE(FM_FocalHeldKeys_any(&keys));
    EXPECT_TRUE(FM_FocalHeldKeys_set(&keys, 0x2024u));
    EXPECT_TRUE(FM_FocalHeldKeys_test(&keys, 0x2024u));
    EXPECT_TRUE(FM_FocalHeldKeys_any(&keys));
    /* A second press of the same code (a repeat) keeps one entry. */
    EXPECT_TRUE(FM_FocalHeldKeys_set(&keys, 0x2024u));
    FM_FocalHeldKeys_clear(&keys, 0x2024u);
    EXPECT_FALSE(FM_FocalHeldKeys_test(&keys, 0x2024u));
    EXPECT_FALSE(FM_FocalHeldKeys_any(&keys));
    /* Clearing a code that is not held is harmless. */
    FM_FocalHeldKeys_clear(&keys, 0x2024u);
    EXPECT_FALSE(FM_FocalHeldKeys_any(&keys));
}

UTEST(runtime_held_keys, codes_are_independent)
{
    struct FM_FocalHeldKeys keys = {0};
    EXPECT_TRUE(FM_FocalHeldKeys_set(&keys, 0x201fu));
    EXPECT_TRUE(FM_FocalHeldKeys_set(&keys, 0x5036u));
    FM_FocalHeldKeys_clear(&keys, 0x201fu);
    EXPECT_FALSE(FM_FocalHeldKeys_test(&keys, 0x201fu));
    EXPECT_TRUE(FM_FocalHeldKeys_test(&keys, 0x5036u));
    EXPECT_TRUE(FM_FocalHeldKeys_any(&keys));
    FM_FocalHeldKeys_clear(&keys, 0x5036u);
    EXPECT_FALSE(FM_FocalHeldKeys_any(&keys));
}

UTEST(runtime_held_keys, full_table_keeps_what_it_has)
{
    struct FM_FocalHeldKeys keys = {0};
    unsigned int index;
    for (index = 0; index < FM_FOCAL_HELD_KEY_SLOTS; ++index)
        EXPECT_TRUE(FM_FocalHeldKeys_set(&keys, 0x3000u + index));
    /* A ninth press has no room: it is dropped and the others stay held. */
    EXPECT_FALSE(FM_FocalHeldKeys_set(&keys, 0x3100u));
    EXPECT_FALSE(FM_FocalHeldKeys_test(&keys, 0x3100u));
    for (index = 0; index < FM_FOCAL_HELD_KEY_SLOTS; ++index)
        EXPECT_TRUE(FM_FocalHeldKeys_test(&keys, 0x3000u + index));
    /* A release frees its slot for the next press. */
    FM_FocalHeldKeys_clear(&keys, 0x3003u);
    EXPECT_TRUE(FM_FocalHeldKeys_set(&keys, 0x3100u));
    EXPECT_TRUE(FM_FocalHeldKeys_test(&keys, 0x3100u));
    EXPECT_FALSE(FM_FocalHeldKeys_test(&keys, 0x3003u));
}

UTEST(runtime_held_keys, repeat_after_freed_slot_keeps_one_entry)
{
    struct FM_FocalHeldKeys keys = {0};
    EXPECT_TRUE(FM_FocalHeldKeys_set(&keys, 0x201fu));
    EXPECT_TRUE(FM_FocalHeldKeys_set(&keys, 0x5036u));
    FM_FocalHeldKeys_clear(&keys, 0x201fu);
    /* A second press of the held code must not take the freed slot. */
    EXPECT_TRUE(FM_FocalHeldKeys_set(&keys, 0x5036u));
    FM_FocalHeldKeys_clear(&keys, 0x5036u);
    EXPECT_FALSE(FM_FocalHeldKeys_any(&keys));
}

UTEST_MAIN()
