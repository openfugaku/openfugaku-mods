/* x70_text_lease.h against a fake spare memory and stock object lists. */
#include "utest.h"

/* The host's pointers are 8 bytes, so stand in for ov48b_state.h with the
 * fields the lease reads instead of stock's 0xd4-byte object. */
#define OV48B_STATE_H
struct ov48b_resource_object {
    struct ov48b_resource_object *next;
    const unsigned short *text;
    int allocation_state;
};
struct ov48b_object_list {
    struct ov48b_resource_object *head, *tail;
};
struct ov48b_object_list ov48b_object_lists[20];

#include "x70_text_lease.h"

static unsigned char spare[1024];
static int reserved, refuse;
static unsigned short other[4];

void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment)
{
    (void)alignment;
    if (refuse || reserved || bytes > sizeof spare) return 0;
    reserved = 1;
    return spare;
}

void x70_spare_memory_release(void *storage)
{
    if (storage == spare) reserved = 0;
}

static struct ov48b_resource_object objects[3];

static void list(unsigned int bank, unsigned int count)
{
    unsigned int i;
    ov48b_object_lists[bank].head = count ? &objects[0] : 0;
    ov48b_object_lists[bank].tail = count ? &objects[count - 1] : 0;
    for (i = 0; i < count; ++i) objects[i].next = i + 1 < count ? &objects[i + 1] : 0;
}

static void reset(void)
{
    unsigned int i;
    for (i = 0; i < 20; ++i) ov48b_object_lists[i].head = ov48b_object_lists[i].tail = 0;
    for (i = 0; i < 3; ++i) objects[i] = (struct ov48b_resource_object){0};
    reserved = refuse = 0;
}

UTEST(text_lease, hold_reuses_the_storage_until_settled)
{
    struct x70_text_lease lease = {0};
    void *storage;
    reset();
    storage = X70_TEXT_LEASE_HOLD(&lease, x70_spare_memory_reserve(256, 4));
    ASSERT_TRUE(storage == spare);
    EXPECT_TRUE(X70_TEXT_LEASE_HOLD(&lease, x70_spare_memory_reserve(256, 4)) == storage);
    EXPECT_EQ(1, x70_text_lease_settle(&lease, 256));
    EXPECT_EQ(0, reserved);
    EXPECT_TRUE(lease.storage == 0);
    EXPECT_EQ(0, x70_text_lease_settle(&lease, 256));
}

UTEST(text_lease, a_refusal_is_counted_and_returns_no_storage)
{
    struct x70_text_lease lease = {0};
    reset();
    refuse = 1;
    EXPECT_TRUE(X70_TEXT_LEASE_HOLD(&lease, x70_spare_memory_reserve(256, 4)) == 0);
    EXPECT_TRUE(X70_TEXT_LEASE_HOLD(&lease, x70_spare_memory_reserve(256, 4)) == 0);
    EXPECT_EQ(2u, lease.refusals);
    refuse = 0;
    EXPECT_TRUE(X70_TEXT_LEASE_HOLD(&lease, x70_spare_memory_reserve(256, 4)) == spare);
}

UTEST(text_lease, an_object_awaiting_its_handle_keeps_the_storage)
{
    struct x70_text_lease lease = {0};
    unsigned short *glyphs;
    reset();
    glyphs = X70_TEXT_LEASE_HOLD(&lease, x70_spare_memory_reserve(256, 4));
    list(7, 3);
    objects[0].text = (const unsigned short *)(spare + 512); /* outside the lease */
    objects[2].text = glyphs + 127;                          /* last row cell */
    objects[0].allocation_state = objects[1].allocation_state = 2;
    objects[2].allocation_state = 0;
    EXPECT_EQ(0, x70_text_lease_settle(&lease, 256));
    EXPECT_EQ(1, reserved);
    /* Once stock made the handle, only the address remains. */
    objects[2].allocation_state = 1;
    EXPECT_EQ(1, x70_text_lease_settle(&lease, 256));
    EXPECT_EQ(0, reserved);
}

UTEST(text_lease, objects_past_the_lease_or_off_the_lists_do_not_count)
{
    struct x70_text_lease lease = {0};
    reset();
    X70_TEXT_LEASE_HOLD(&lease, x70_spare_memory_reserve(256, 4));
    list(3, 2);
    objects[0].text = (const unsigned short *)(spare + 256); /* first byte after */
    objects[1].text = other;                                 /* another buffer */
    objects[2].text = (const unsigned short *)spare;       /* unlisted */
    EXPECT_EQ(0, x70_text_lease_pending(spare, 256));
    EXPECT_EQ(1, x70_text_lease_settle(&lease, 256));
}

UTEST_MAIN()
