/* The capture's double buffer: stock's side and the client's never touch the
 * same slot, unchanged frames publish nothing, and release waits for a
 * writer. */
#include <stdlib.h>
#include <string.h>

#include "fm_osd_capture.h"
#include "utest.h"

static unsigned int allocations, waits;
static int fail_allocation;

void *FM_FocalHost_allocate(unsigned int bytes)
{
    if (fail_allocation) return 0;
    ++allocations;
    return malloc(bytes);
}

void FM_FocalHost_free(void *block)
{
    if (block) --allocations;
    free(block);
}

static void end_writer(void);
void FM_FocalHost_wait(unsigned int ticks)
{
    (void)ticks;
    ++waits;
    end_writer();
}

static int covered, changes;
static int covers(const struct FM_OSDCaptureFrame *frame) { (void)frame; return covered; }
static void changed(void) { ++changes; }
static const struct FM_OSDCaptureClient client = {covers, changed};

static int writer_open;
static void end_writer(void)
{
    if (writer_open) {
        writer_open = 0;
        FM_OSDCapture_end();
    }
}

/* One stock update writing `count` items whose x is `x`. */
static int update(unsigned int count, short x)
{
    struct FM_OSDCaptureFrame *frame;
    unsigned int i;
    int published;

    if (!FM_OSDCapture_begin()) return -1;
    frame = FM_OSDCapture_writeFrame(count);
    if (!frame) {
        FM_OSDCapture_end();
        return -2;
    }
    frame->count = count;
    frame->fallback = 0;
    frame->cross_count = 0;
    frame->text_count = 0;
    for (i = 0; i < count; ++i)
        frame->items[i] = (struct FM_OSDItem){.x = x, .width = 1, .height = 1,
                                              .type = FM_OSD_SOLID};
    published = FM_OSDCapture_publish();
    FM_OSDCapture_end();
    return published;
}

UTEST(capture, publishes_only_changes_and_reader_keeps_its_frame)
{
    const struct FM_OSDCaptureFrame *read, *again;

    ASSERT_EQ(1, FM_OSDCapture_claim(&client));
    ASSERT_EQ(1, update(3, 10));
    read = FM_OSDCapture_acquire();
    ASSERT_TRUE(read != 0);
    ASSERT_EQ(3u, read->count);
    ASSERT_EQ(10, read->items[0].x);
    /* The same content again: nothing new for the reader. */
    ASSERT_EQ(0, update(3, 10));
    ASSERT_TRUE(FM_OSDCapture_acquire() == read);
    /* Two newer frames while the reader holds its own: its frame is never
     * written. */
    ASSERT_EQ(1, update(3, 20));
    ASSERT_EQ(1, update(3, 30));
    ASSERT_EQ(10, read->items[0].x);
    again = FM_OSDCapture_acquire();
    ASSERT_EQ(30, again->items[0].x);
    ASSERT_TRUE(again->generation > read->generation);
    FM_OSDCapture_release();
    ASSERT_EQ(0u, allocations);
}

/* One stock update with one image item whose `words` pixels are `value`. */
static int update_image(unsigned int words, unsigned int value)
{
    struct FM_OSDCaptureFrame *frame;
    unsigned int *pixels, i;
    int published;

    if (!FM_OSDCapture_begin()) return -1;
    frame = FM_OSDCapture_writeFrame(1);
    pixels = frame ? FM_OSDCapture_writePixels(words) : 0;
    if (!pixels) {
        FM_OSDCapture_end();
        return -2;
    }
    frame->count = 1;
    frame->fallback = 0;
    frame->cross_count = 0;
    frame->text_count = 0;
    frame->items[0] = (struct FM_OSDItem){.width = 1, .height = 1, .type = FM_OSD_IMAGE,
                                          .source_width = (unsigned short)words,
                                          .source_height = 1, .pitch = (unsigned short)words};
    for (i = 0; i < words; ++i) pixels[i] = value;
    published = FM_OSDCapture_publish();
    FM_OSDCapture_end();
    return published;
}

UTEST(capture, keeps_the_pixels_each_frame_was_taken_with)
{
    const struct FM_OSDCaptureFrame *read, *again;

    ASSERT_EQ(1, FM_OSDCapture_claim(&client));
    ASSERT_EQ(1, update_image(16, 1));
    read = FM_OSDCapture_acquire();
    ASSERT_EQ(16u, read->pixel_words);
    ASSERT_EQ(1u, read->pixels[15]);
    /* Only the pixels changed: still a new frame. */
    ASSERT_EQ(1, update_image(16, 2));
    ASSERT_EQ(2u, FM_OSDCapture_acquire()->pixels[0]);
    ASSERT_EQ(0, update_image(16, 2));
    read = FM_OSDCapture_acquire();
    /* Stock drawing again, and a larger image: the frame being read keeps
     * the pixels it was taken with. */
    ASSERT_EQ(1, update_image(64, 3));
    ASSERT_EQ(1, update_image(64, 4));
    ASSERT_EQ(2u, read->pixels[0]);
    ASSERT_EQ(2u, read->pixels[15]);
    again = FM_OSDCapture_acquire();
    ASSERT_EQ(64u, again->pixel_words);
    ASSERT_EQ(4u, again->pixels[63]);
    ASSERT_TRUE(again->pixels != read->pixels);
    /* Stock stops while rewriting a waiting frame: the client gets a
     * fallback, never a half-written frame. */
    ASSERT_EQ(1, update_image(64, 5));
    fail_allocation = 1;
    ASSERT_EQ(-2, update_image(4096, 6));
    fail_allocation = 0;
    ASSERT_EQ(1u, FM_OSDCapture_acquire()->fallback);
    FM_OSDCapture_release();
    ASSERT_EQ(0u, allocations);
}

UTEST(capture, rewrites_a_waiting_frame_the_client_cannot_take_meanwhile)
{
    const struct FM_OSDCaptureFrame *read, *rewritten;
    struct FM_OSDCaptureFrame *frame;

    ASSERT_EQ(1, FM_OSDCapture_claim(&client));
    /* Two slots, a frame each. */
    ASSERT_EQ(2u, allocations);
    ASSERT_EQ(1, update(2, 10));
    read = FM_OSDCapture_acquire();
    ASSERT_EQ(10, read->items[0].x);
    /* A newer frame waits; stock takes it back to rewrite it, and the
     * client keeps its own until stock is done. */
    ASSERT_EQ(1, update(2, 20));
    ASSERT_TRUE(FM_OSDCapture_begin() != 0);
    frame = FM_OSDCapture_writeFrame(2);
    ASSERT_TRUE(frame != read);
    frame->items[0].x = 30;
    frame->items[1].x = 30;
    ASSERT_TRUE(FM_OSDCapture_acquire() == read);
    ASSERT_EQ(10, read->items[0].x);
    ASSERT_EQ(1, FM_OSDCapture_publish());
    FM_OSDCapture_end();
    rewritten = FM_OSDCapture_acquire();
    ASSERT_TRUE(rewritten == frame);
    ASSERT_EQ(30, rewritten->items[1].x);
    /* Rewritten back to what the client reads: nothing new, and the client
     * keeps reading its frame while stock writes the other. */
    ASSERT_EQ(1, update(2, 40));
    ASSERT_EQ(0, update(2, 30));
    ASSERT_TRUE(FM_OSDCapture_acquire() == rewritten);
    ASSERT_EQ(1, update(2, 50));
    ASSERT_EQ(30, rewritten->items[0].x);
    ASSERT_EQ(50, FM_OSDCapture_acquire()->items[0].x);
    FM_OSDCapture_release();
    ASSERT_EQ(0u, allocations);
}

UTEST(capture, grows_its_write_slot_to_what_stock_has)
{
    const struct FM_OSDCaptureFrame *read;

    ASSERT_EQ(1, FM_OSDCapture_claim(&client));
    ASSERT_EQ(1, update(500, 7));
    read = FM_OSDCapture_acquire();
    ASSERT_EQ(500u, read->count);
    ASSERT_EQ(7, read->items[499].x);
    fail_allocation = 1;
    ASSERT_EQ(-2, update(900, 8));
    fail_allocation = 0;
    FM_OSDCapture_release();
    ASSERT_EQ(0u, allocations);
}

UTEST(capture, release_waits_for_a_writer_and_stops_later_ones)
{
    ASSERT_EQ(1, FM_OSDCapture_claim(&client));
    ASSERT_TRUE(FM_OSDCapture_begin() != 0);
    writer_open = 1;
    waits = 0;
    FM_OSDCapture_release();
    ASSERT_TRUE(waits > 0);
    ASSERT_EQ(0u, allocations);
    ASSERT_EQ(-1, update(1, 1));
    ASSERT_TRUE(FM_OSDCapture_acquire() == 0);
}

UTEST_MAIN();
