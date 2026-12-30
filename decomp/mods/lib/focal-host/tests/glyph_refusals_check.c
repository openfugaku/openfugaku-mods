/* Letters the font refuses, with the shared atlas and the X-Processor Pro and 4 rasterizer over a font that is set up
 * and says no. The job here does what renderer.c's does: wanted letters first, then the refused ones. */
#include "glyph_refusals.h"
#include "native_font.h"
#include "utest.h"
#include <string.h>

int x70_glyphs_artwork(unsigned int code, unsigned int size, struct x70_glyph_bitmap **glyph)
{ (void)code; (void)size; (void)glyph; return 0; }

#define SIZE 24u
static unsigned int handle[4] = {0, 0, 0, 4};
void *volatile focal_font_active_handle = handle;
unsigned char focal_font_colors[12];
static struct FM_XppFontConfiguration configuration;

static struct x70_glyphs atlas;
static struct FM_FocalGlyphRefusals refusals;
static struct {
    unsigned int now, asked;    /* the clock; letters the font was asked for */
    unsigned int refuse_first;  /* the font says no this often, then never again */
    int refuse_all;
    const char *never, *blank;  /* letters it has not, and letters without ink */
    unsigned int runs, redraws, refused;
    volatile unsigned int busy;
} w;

int overlay_font_object_get_option(void *font, unsigned int key)
{
    (void)font;
    return key == 1 || key == 2 ? (int)SIZE : key == 47 ? configuration.format : key == 20 ? 0 : key == 40 ? 1 : 0;
}

int ov48b_configure_font(const struct FM_XppFontConfiguration *c)
{
    configuration = *c;
    configuration.width = configuration.height = SIZE;
    memcpy(focal_font_colors, c->colors, 4);
    memset(focal_font_colors + 4, 0, 4);
    memcpy(focal_font_colors + 8, &c->colors[1], 4);
    return 1;
}

int ov48b_get_text_metrics(const unsigned short *text, unsigned int *metrics)
{
    ++w.asked;
    if (w.refuse_all || (w.never && strchr(w.never, text[0]))) return 0;
    if (w.refuse_first) { --w.refuse_first; return 0; }
    metrics[0] = w.blank && strchr(w.blank, text[0]) ? 0 : 3;
    metrics[1] = 2;
    metrics[2] = 0;
    return 1;
}

int focal_font_rasterize(const unsigned short *text, struct FM_XppFontRequest *request, unsigned int mode)
{
    unsigned char *pixels = request->pixels;
    unsigned int i;
    (void)text;
    (void)mode;
    for (i = 0; i < 6; ++i) {
        pixels[i * 4] = 255;
        pixels[i * 4 + 1] = pixels[i * 4 + 2] = pixels[i * 4 + 3] = 255;
    }
    return 1;
}

static void setup(void)
{
    memset(&atlas, 0, sizeof atlas);
    memset(&refusals, 0, sizeof refusals);
    memset(&w, 0, sizeof w);
    w.now = 0xffffff00u;        /* the clock wraps during a test */
    configuration.format = 2;
    x70_glyphs_init_deferred(&atlas, X70_STOCK_FONT_TRACKING);
}

/* The job until it posts itself no more, a tick a run. */
static void job(const char *wanted)
{
    do {
        unsigned int refused = 0, code = 0;
        ++w.runs;
        w.busy = 0;
        if (wanted) {
            if (!x70_glyphs_ensure_or_empty(&atlas, wanted, (unsigned int)strlen(wanted), SIZE, &refused, &code, 0))
                ++w.redraws;
            if (refused) FM_FocalGlyphRefusals_add(&refusals, refused);
            w.refused += refused;
            wanted = 0;
        } else if (FM_FocalGlyphRefusals_ask(&refusals, &atlas, w.now, &w.busy)) ++w.redraws;
        w.now += 10u;
    } while (!w.busy && FM_FocalGlyphRefusals_pending(&refusals) && w.runs < 1000u);
}

static void layout(void) { if (FM_FocalGlyphRefusals_laidOut(&refusals, w.now)) job(0); }

static unsigned int inked(const char *text)
{
    unsigned int count = 0;
    for (; *text; ++text) {
        const struct x70_glyph *glyph = x70_glyphs_find(&atlas, (unsigned char)*text, SIZE);
        if (glyph && glyph->w && glyph->h && glyph->advance && glyph->texels_per_pixel != X70_GLYPH_REFUSED) ++count;
    }
    return count;
}

static const char page[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
#define LETTERS ((unsigned int)sizeof page - 1u)

/* The font refuses its first calls and then works: the letters come with no key pressed. */
UTEST(refusals, letters_come_when_the_font_recovers)
{
    for (unsigned int first = 1; first <= LETTERS + 1u; ++first) {
        setup();
        w.refuse_first = first;
        job(page);
        ASSERT_EQ(inked(page), LETTERS);
        ASSERT_EQ(refusals.left, 0u);
        /* One call is the batch's, which fails as a whole. */
        ASSERT_EQ(w.refused, first - 1u);
        ASSERT_EQ(refusals.came, first > 1u);
        ASSERT_EQ(atlas.count, LETTERS);
    }
}

/* Every frame finds a cell for a refused letter, so none waits for it. */
UTEST(refusals, no_frame_waits)
{
    setup();
    w.refuse_all = 1;
    job(page);
    for (unsigned int i = 0; i < LETTERS; ++i)
        ASSERT_TRUE(x70_glyphs_find(&atlas, (unsigned char)page[i], SIZE) != 0);
    ASSERT_EQ(inked(page), 0u);
    ASSERT_EQ(w.refused, LETTERS);
}

/* A letter the font never gives: a few tries, then silence, and no frame is drawn for it. */
UTEST(refusals, a_letter_that_never_comes_is_left_alone)
{
    setup();
    w.never = "Q";
    job(page);
    ASSERT_EQ(inked(page), LETTERS - 1u);
    ASSERT_EQ(w.runs, 1u + FM_FOCAL_GLYPH_REFUSED_TRIES);
    ASSERT_EQ(w.redraws, 1u);
    ASSERT_EQ(w.refused, 1u);
    const unsigned int asked = w.asked;
    job(0);
    ASSERT_EQ(w.asked, asked);
    /* Layouts 10 ms apart for ten seconds: at most two tries a second. */
    for (unsigned int i = 0; i < 1000u; ++i) { w.now += 10u; layout(); }
    ASSERT_LE(w.asked - asked, 20u);
    ASSERT_GE(w.asked - asked, 15u);
    ASSERT_EQ(w.redraws, 1u);
    ASSERT_EQ(w.refused, 1u);
}

/* The font recovers only after the tries: the next layout asks again, and once one letter came, for all. */
UTEST(refusals, the_next_layout_asks_again)
{
    setup();
    w.refuse_all = 1;
    job(page);
    w.refuse_all = 0;
    ASSERT_EQ(inked(page), 0u);
    layout();                   /* at once: too early */
    ASSERT_EQ(inked(page), 0u);
    w.now += FM_FOCAL_GLYPH_REFUSED_AGAIN_MS;
    layout();
    ASSERT_EQ(inked(page), LETTERS);
    ASSERT_EQ(refusals.left, 0u);
}

/* More letters than a batch that never come, before all the others: those still come. */
UTEST(refusals, letters_that_never_come_do_not_block_the_others)
{
    setup();
    w.refuse_all = 1;
    job(page);
    w.refuse_all = 0;
    w.never = "0123456789";     /* first in the atlas's order */
    for (unsigned int i = 0; i < 4u; ++i) { w.now += FM_FOCAL_GLYPH_REFUSED_AGAIN_MS; layout(); }
    ASSERT_EQ(inked(page), LETTERS - 10u);
    ASSERT_EQ(refusals.left, 10u);
}

/* The bug report counts letters, not tries. */
UTEST(refusals, a_letter_is_counted_once)
{
    setup();
    w.never = "Q";
    unsigned int refused = 0, code = 0;
    ASSERT_EQ(x70_glyphs_ensure_or_empty(&atlas, "PQ", 2, SIZE, &refused, &code, 0), 0);
    ASSERT_EQ(x70_glyphs_ensure_or_empty(&atlas, "PQ", 2, SIZE, &refused, &code, 0), 0);
    ASSERT_EQ(refused, 1u);
    ASSERT_EQ(code, (unsigned int)'Q');
    ASSERT_EQ(inked("PQ"), 1u);
}

/* A letter the font has and that is blank is an answer. It is asked for once. */
UTEST(refusals, a_blank_letter_is_no_refusal)
{
    setup();
    w.blank = "XYZ";
    job(page);
    ASSERT_EQ(inked(page), LETTERS - 3u);
    ASSERT_EQ(w.refused, 0u);
    ASSERT_EQ(refusals.left, 0u);
    const unsigned int asked = w.asked;
    w.now += FM_FOCAL_GLYPH_REFUSED_AGAIN_MS;
    layout();
    job(page);
    ASSERT_EQ(w.asked, asked);
}

/* A frame that reads the atlas costs no try: the job runs again after it. */
UTEST(refusals, a_frame_in_the_way_costs_no_try)
{
    setup();
    w.refuse_first = 3;
    unsigned int refused = 0, code = 0;
    ASSERT_EQ(x70_glyphs_ensure_or_empty(&atlas, "AB", 2, SIZE, &refused, &code, 0), 0);
    FM_FocalGlyphRefusals_add(&refusals, refused);
    ASSERT_EQ(refusals.left, 2u);
    ASSERT_TRUE(x70_glyphs_read_begin(&atlas));
    job(0);
    ASSERT_EQ(w.busy, 1u);
    ASSERT_EQ(refusals.tries, 0u);
    x70_glyphs_read_end(&atlas);
    job(0);
    ASSERT_EQ(inked("AB"), 2u);
}

/* The width a run of text kept with an index was measured without the letter. */
UTEST(refusals, a_letter_that_comes_moves_the_generation)
{
    setup();
    w.refuse_first = 2;
    job("A");
    ASSERT_EQ(inked("A"), 1u);
    setup();
    w.refuse_all = 1;
    job("A");
    const unsigned int generation = atlas.generation;
    w.refuse_all = 0;
    w.now += FM_FOCAL_GLYPH_REFUSED_AGAIN_MS;
    layout();
    ASSERT_EQ(inked("A"), 1u);
    ASSERT_NE(atlas.generation, generation);
}

UTEST_MAIN()
