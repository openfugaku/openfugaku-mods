/* Host checks for the XP4 provider (../xp4/osd_image.c) and the shared glyph
 * helper it ships with (../glyph.c): blending into the stock frame word
 * (memory bytes A,B,G,R), clipping, layout scaling, windows, strides and
 * dirty tracking (../xp4/include/x70_osd_frame.h). Expected words are the
 * rounded-integer results the provider documents; a frame word is the ARGB
 * word rotated so alpha sits in the low byte. */
#include "x70_osd_frame.h"
#include "x70_osd_image.h"
#include "utest.h"

static unsigned int frame_word(unsigned int argb)
{
    return argb << 8 | argb >> 24;
}

static void clear(unsigned int *pixels, unsigned int count)
{
    for (unsigned int i = 0; i < count; i++) pixels[i] = 0;
}

UTEST(osd_frame, blend_matches_rounded_integer_results)
{
    /* Straight-alpha source over a premultiplied frame destination. */
    ASSERT_EQ(0x889199a2u, x70_osd_blend(0x11223344u, 0x80ffffffu));
    ASSERT_EQ(0xbf8c99e6u, x70_osd_blend(0xaabbccddu, 0x40ff0000u));
    ASSERT_EQ(0x80104080u, x70_osd_blend(0x00000000u, 0x80ff2080u));
    ASSERT_EQ(0xff010101u, x70_osd_blend(0xff000000u, 0x01ffffffu));
    ASSERT_EQ(0x495a6bbfu, x70_osd_blend(0x7f808080u, 0x7f123456u));
    /* Alpha 0 keeps the destination; alpha 255 replaces it outright. */
    ASSERT_EQ(0x11223344u, x70_osd_blend(0x11223344u, 0x00ffffffu));
    ASSERT_EQ(0x2080e0ffu, x70_osd_blend(0x11223344u, 0xff2080e0u));
    ASSERT_EQ(frame_word(0xff2080e0u), 0x2080e0ffu);
}

UTEST(osd_frame, lifecycle_guards_outside_a_frame)
{
    unsigned int pixel = 0xdeadbeefu;
    unsigned int image[1] = {0xffffffffu};

    x70_osd_frame_end();
    ASSERT_EQ(0, x70_osd_frame_active());
    ASSERT_EQ(0u, x70_osd_frame_width());
    ASSERT_EQ(0u, x70_osd_frame_height());
    ASSERT_EQ(0u, x70_osd_frame_display());
    ASSERT_EQ(0u, x70_osd_frame_layout_width());
    ASSERT_EQ(0u, x70_osd_fill_rect(0, 0, 1, 1, 0xffffffffu));
    ASSERT_EQ(0u, x70_osd_fill_rect_under(0, 0, 1, 1, 0xffffffffu));
    ASSERT_EQ(0u, x70_osd_blit(0, 0, image, 1, 1));
    ASSERT_EQ(0xdeadbeefu, x70_osd_blend(0xdeadbeefu, 0x00000000u));
    ASSERT_EQ(0xdeadbeefu, pixel);
}

UTEST(osd_frame, opaque_fill_counts_and_transparent_fill_is_a_noop)
{
    unsigned int pixels[8 * 6];
    int top = -1, bottom = -1;

    clear(pixels, 8 * 6);
    x70_osd_frame_begin(pixels, 8, 6, 3);
    ASSERT_EQ(1, x70_osd_frame_active());
    ASSERT_EQ(pixels, (unsigned int *)x70_osd_frame_pixels());
    ASSERT_EQ(8u, x70_osd_frame_width());
    ASSERT_EQ(6u, x70_osd_frame_height());
    ASSERT_EQ(3u, x70_osd_frame_display());
    ASSERT_EQ(8u, x70_osd_frame_layout_width());
    ASSERT_EQ(8u, x70_osd_frame_stride_pixels());

    ASSERT_EQ(4u, x70_osd_fill_rect(1, 1, 2, 2, 0xff2080e0u));
    ASSERT_EQ(frame_word(0xff2080e0u), pixels[1 * 8 + 1]);
    ASSERT_EQ(frame_word(0xff2080e0u), pixels[2 * 8 + 2]);
    ASSERT_EQ(0u, pixels[3 * 8 + 3]);
    ASSERT_EQ(0u, x70_osd_fill_rect(0, 0, 2, 2, 0x00ffffffu));
    ASSERT_EQ(0u, x70_osd_fill_rect(5, 5, 0, 2, 0xffffffffu));
    ASSERT_EQ(0u, x70_osd_fill_rect(5, 5, 2, 0, 0xffffffffu));
    x70_osd_frame_dirty_rows(&top, &bottom);
    ASSERT_EQ(1, top);
    ASSERT_EQ(3, bottom);
    x70_osd_frame_end();
    ASSERT_EQ(0, x70_osd_frame_active());
    ASSERT_EQ(0u, x70_osd_fill_rect(0, 0, 1, 1, 0xffffffffu));
}

UTEST(osd_frame, fill_clips_to_the_frame_and_dirty_rect_follows)
{
    unsigned int pixels[8 * 6];
    int left = -1, top = -1, right = -1, bottom = -1;

    clear(pixels, 8 * 6);
    x70_osd_frame_begin(pixels, 8, 6, 0);
    /* Two columns and the top row fall off the frame: 2 x 2 pixels remain. */
    ASSERT_EQ(4u, x70_osd_fill_rect(-2, -1, 4, 3, 0xff112233u));
    ASSERT_EQ(frame_word(0xff112233u), pixels[0]);
    ASSERT_EQ(frame_word(0xff112233u), pixels[1 * 8 + 1]);
    ASSERT_EQ(0u, pixels[2]);
    ASSERT_EQ(0u, x70_osd_fill_rect(20, 20, 2, 2, 0xffffffffu));
    ASSERT_EQ(0u, x70_osd_fill_rect(8, 0, 2, 2, 0xffffffffu));
    x70_osd_frame_dirty_rect(&left, &top, &right, &bottom);
    ASSERT_EQ(0, left);
    ASSERT_EQ(0, top);
    ASSERT_EQ(2, right);
    ASSERT_EQ(2, bottom);
    /* A second shape grows the bounds without shrinking the first. */
    ASSERT_EQ(1u, x70_osd_fill_rect(6, 4, 1, 1, 0xff445566u));
    x70_osd_frame_dirty_rect(&left, &top, &right, &bottom);
    ASSERT_EQ(0, left);
    ASSERT_EQ(0, top);
    ASSERT_EQ(7, right);
    ASSERT_EQ(5, bottom);
    x70_osd_frame_end();
}

UTEST(osd_frame, dirty_row_bits_skip_the_rows_between_shapes)
{
    unsigned int pixels[8 * 8];
    int top = -1, bottom = -1;

    clear(pixels, 8 * 8);
    x70_osd_frame_begin(pixels, 8, 8, 0);
    ASSERT_EQ(0, x70_osd_frame_row_dirty(1));
    ASSERT_EQ(2u, x70_osd_fill_rect(0, 1, 2, 1, 0xffffffffu));
    ASSERT_EQ(4u, x70_osd_fill_rect(3, 5, 2, 2, 0xffffffffu));
    ASSERT_EQ(1, x70_osd_frame_row_dirty(1));
    ASSERT_EQ(0, x70_osd_frame_row_dirty(2));
    ASSERT_EQ(0, x70_osd_frame_row_dirty(4));
    ASSERT_EQ(1, x70_osd_frame_row_dirty(5));
    ASSERT_EQ(1, x70_osd_frame_row_dirty(6));
    ASSERT_EQ(0, x70_osd_frame_row_dirty(7));
    ASSERT_EQ(0, x70_osd_frame_row_dirty(-1));
    ASSERT_EQ(0, x70_osd_frame_row_dirty(1024));
    x70_osd_frame_dirty_rows(&top, &bottom);
    ASSERT_EQ(1, top);
    ASSERT_EQ(7, bottom);
    /* A new frame starts with no dirty rows. */
    x70_osd_frame_begin(pixels, 8, 8, 0);
    ASSERT_EQ(0, x70_osd_frame_row_dirty(1));
    ASSERT_EQ(0, x70_osd_frame_row_dirty(5));
    x70_osd_frame_end();
}

UTEST(osd_frame, padded_stride_offsets_later_rows)
{
    unsigned int pixels[4 * 3 + 8];

    clear(pixels, 4 * 3 + 8);
    x70_osd_frame_begin(pixels, 4, 3, 0);
    x70_osd_frame_stride(2);
    ASSERT_EQ(4u, x70_osd_frame_stride_pixels());
    x70_osd_frame_stride(6);
    ASSERT_EQ(6u, x70_osd_frame_stride_pixels());
    ASSERT_EQ(1u, x70_osd_fill_rect(1, 1, 1, 1, 0xff112233u));
    ASSERT_EQ(frame_word(0xff112233u), pixels[6 + 1]);
    ASSERT_EQ(0u, pixels[4 + 1]);
    x70_osd_frame_end();
}

UTEST(osd_frame, window_clips_drawing_and_rejects_windows_outside_the_frame)
{
    unsigned int whole[8 * 6];
    unsigned int window[4 * 4];
    int left = -1, top = -1, right = -1, bottom = -1;

    clear(whole, 8 * 6);
    clear(window, 4 * 4);
    x70_osd_frame_begin(whole, 8, 6, 0);
    x70_osd_frame_window(window, 2, 1, 4, 4);
    ASSERT_EQ(window, (unsigned int *)x70_osd_frame_pixels());
    ASSERT_EQ(4u, x70_osd_frame_stride_pixels());
    /* A frame-wide fill lands only in the window rectangle, in frame
     * coordinates for the dirty bounds. */
    ASSERT_EQ(16u, x70_osd_fill_rect(0, 0, 8, 6, 0xff112233u));
    ASSERT_EQ(frame_word(0xff112233u), window[0]);
    ASSERT_EQ(frame_word(0xff112233u), window[3 * 4 + 3]);
    ASSERT_EQ(0u, whole[0]);
    x70_osd_frame_dirty_rect(&left, &top, &right, &bottom);
    ASSERT_EQ(2, left);
    ASSERT_EQ(1, top);
    ASSERT_EQ(6, right);
    ASSERT_EQ(5, bottom);
    /* Windows outside the frame, empty windows and null pixels are ignored
     * (the stride setting is too, while windowed). */
    x70_osd_frame_window(whole, 6, 0, 4, 4);
    x70_osd_frame_window(whole, 0, 0, 0, 4);
    x70_osd_frame_window(0, 0, 0, 2, 2);
    x70_osd_frame_stride(8);
    ASSERT_EQ(window, (unsigned int *)x70_osd_frame_pixels());
    ASSERT_EQ(4u, x70_osd_frame_stride_pixels());
    x70_osd_frame_end();
    /* A window before any frame begins is ignored as well. */
    x70_osd_frame_window(window, 0, 0, 2, 2);
    ASSERT_EQ(0, x70_osd_frame_active());
}

UTEST(osd_frame, layout_stretches_fills_and_blits_nearest_neighbor)
{
    unsigned int pixels[4 * 4];
    static const unsigned int image[4] = {
        0xff112233u, 0xff445566u, 0xff778899u, 0xffaabbccu,
    };

    clear(pixels, 4 * 4);
    x70_osd_frame_begin(pixels, 4, 4, 0);
    x70_osd_frame_layout(2, 2);
    ASSERT_EQ(2u, x70_osd_frame_layout_width());
    /* One layout pixel covers a 2 x 2 frame block; edges stay shared. */
    ASSERT_EQ(4u, x70_osd_fill_rect(0, 0, 1, 1, 0xff112233u));
    ASSERT_EQ(frame_word(0xff112233u), pixels[0]);
    ASSERT_EQ(frame_word(0xff112233u), pixels[1 * 4 + 1]);
    ASSERT_EQ(0u, pixels[2]);
    ASSERT_EQ(4u, x70_osd_fill_rect(1, 1, 1, 1, 0xff445566u));
    ASSERT_EQ(frame_word(0xff445566u), pixels[2 * 4 + 2]);
    /* Blitting the 2 x 2 image at the layout origin tiles each source
     * pixel over its 2 x 2 frame block. */
    clear(pixels, 4 * 4);
    ASSERT_EQ(16u, x70_osd_blit(0, 0, image, 2, 2));
    ASSERT_EQ(frame_word(image[0]), pixels[0]);
    ASSERT_EQ(frame_word(image[0]), pixels[1 * 4 + 1]);
    ASSERT_EQ(frame_word(image[1]), pixels[2]);
    ASSERT_EQ(frame_word(image[2]), pixels[2 * 4]);
    ASSERT_EQ(frame_word(image[3]), pixels[3 * 4 + 3]);
    x70_osd_frame_end();
}

UTEST(osd_frame, blit_stock_order_matches_argb_and_skips_transparent)
{
    unsigned int argb_pixels[2 * 6];
    unsigned int stock_pixels[2 * 6];
    static const unsigned int image[2] = {0xff112233u, 0x00445566u};
    static const unsigned int stock[2] = {0x112233ffu, 0x44556600u};

    clear(argb_pixels, 2 * 6);
    clear(stock_pixels, 2 * 6);
    x70_osd_frame_begin(argb_pixels, 2, 6, 0);
    ASSERT_EQ(2u, x70_osd_blit(0, 0, image, 2, 1));
    x70_osd_frame_end();
    x70_osd_frame_begin(stock_pixels, 2, 6, 0);
    ASSERT_EQ(2u, x70_osd_blit_stock_order(0, 0, stock, 2, 1));
    ASSERT_EQ(0u, x70_osd_blit(0, 0, 0, 2, 1));
    ASSERT_EQ(0u, x70_osd_blit(0, 0, image, 0, 1));
    x70_osd_frame_end();
    for (unsigned int i = 0; i < 2 * 6; i++)
        ASSERT_EQ(argb_pixels[i], stock_pixels[i]);
    ASSERT_EQ(frame_word(0xff112233u), argb_pixels[0]);
    ASSERT_EQ(0u, argb_pixels[1]);
}

UTEST(osd_frame, fill_under_keeps_stock_pixels_in_front)
{
    unsigned int pixels[3];

    pixels[0] = frame_word(0xff112233u);
    pixels[1] = 0;
    pixels[2] = frame_word(0x80112233u);
    x70_osd_frame_begin(pixels, 3, 1, 0);
    ASSERT_EQ(3u, x70_osd_fill_rect_under(0, 0, 3, 1, 0xff445566u));
    /* Opaque stock drawing stays in front; empty pixels take the underlay;
     * a half-covered pixel composes over it (see blend_under). */
    ASSERT_EQ(frame_word(0xff112233u), pixels[0]);
    ASSERT_EQ(frame_word(0xff445566u), pixels[1]);
    ASSERT_EQ(0x334c66ffu, pixels[2]);
    ASSERT_EQ(0u, x70_osd_fill_rect_under(0, 0, 3, 1, 0x00445566u));
    x70_osd_frame_end();
}

UTEST(osd_glyph, lookup_and_text_width_skip_missing_glyphs)
{
    static const struct x70mod_glyph glyphs[] = {
        {0, 0, 0, 0, 0, 0},
        {'A', 3, 5, 0, 2, 0},
        {'B', 4, 6, 0, 9, 0},
        {' ', 2, 3, 0, 16, 0},
    };
    const unsigned int count = sizeof(glyphs) / sizeof(glyphs[0]);

    ASSERT_TRUE(x70_osd_glyph(glyphs, count, 'A') == &glyphs[1]);
    ASSERT_TRUE(x70_osd_glyph(glyphs, count, ' ') == &glyphs[3]);
    ASSERT_TRUE(x70_osd_glyph(glyphs, count, 'Z') == 0);
    ASSERT_TRUE(x70_osd_glyph(glyphs, 0, 'A') == 0);
    ASSERT_EQ(5 + 6 + 6, x70_osd_text_width(glyphs, count, "AB!B"));
    ASSERT_EQ(3, x70_osd_text_width(glyphs, count, " "));
    ASSERT_EQ(0, x70_osd_text_width(glyphs, count, ""));
    ASSERT_EQ(0, x70_osd_text_width(glyphs, count, "?!"));
}

UTEST_MAIN();
