/* The app's text in the camera's own font on an X-Processor 5 body.
 *
 * The pictures provider (lib/focal/runtime-pictures) draws the app's text
 * from a glyph cache. Here that cache gets its glyphs from stock's resident
 * font (stock-resources' glyph backend, fm_stock_resources_glyphs.h): the
 * letters of the camera's language and stock's picture characters (row and
 * value marks, CONTROL LEVER pictures), drawn by stock's own engine when a
 * layout asks for them. Nothing of the font is stored in the image: the
 * pages below are zero-initialized memory of the image (the runtime's
 * storage has no room for a page), filled at run time.
 *
 * The baked font (lib/focal/latin-font) stays the fallback: before stock's
 * UI library has loaded its font, after a batch the engine refused, and in
 * the languages whose letters change with their neighbors (the ARABIC font
 * class, which also draws Hebrew, and THAI): letter by letter they would be
 * drawn wrongly, and whole runs are not wired into Focal's layout.
 *
 * Stock's font engine is not reentrant and belongs to stock's display task
 * (task 95, where display updates end, and where stock draws its own texts).
 * The cache is filled only there, at the end of a display update, under
 * the runtime's draw claim (the provider's FOCAL_RUNTIME_PICTURES_SERVE_UPDATE);
 * the frame step on the UI task only asks for the glyphs. Read and run in
 * the emulator only; nothing here has run on a camera. */
#include <stdint.h>
#include "fm_menu_revision.h"
#include "fm_stock_menu_tree.h"
#include "fm_stock_resources_font.h"
#include "fm_stock_resources_glyphs.h"
#include "fm_stock_resources.h"
#include "focal_list_page.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "focal_runtime_pictures.h"
#include "xp5_glyphs.h"
#include "xp5_prewarm.h"
#include "x70_glyphs.h"

enum {
    /* Font identities (FM_StockResources_fontIdentity, the font class + 1)
     * whose scripts need whole runs: ARABIC (Arabic, Farsi, Hebrew) and
     * THAI. */
    FONT_ARABIC = 1,
    FONT_THAI = 7,
};

struct Focalized_Xp5GlyphsState Focalized_xp5GlyphsState;

static unsigned char pages[FOCALIZED_XP5_GLYPH_PAGES][X70_GLYPHS_PAGE_BYTES] __attribute__((aligned(16)));
static unsigned char scratch[FOCALIZED_XP5_GLYPHS_SCRATCH] __attribute__((aligned(16)));
static struct FM_StockGlyphs owner;

static unsigned int font(void)
{
    struct Focalized_Xp5GlyphsState *state = &Focalized_xp5GlyphsState;
    const unsigned int identity = FM_StockResources_fontIdentity();
    state->identity = identity;
    if (state->off || identity == FONT_ARABIC || identity == FONT_THAI) return 0;
    return identity;
}

/* While stock's font draws, a value's text keeps inside the cell it was
 * measured for: a frame never draws it over the row's chevron, whatever its
 * glyphs measured then. The baked font has no condensed sizes to fit with. */
unsigned int Focalized_rowValueMaxWidth(void)
{
    return Focalized_xp5StockGlyphs() ? FOCALIZED_XP5_VALUE_MAX_WIDTH : 0u;
}

/* Stock's own tab marks on the rail while its font draws (they begin its
 * titles); the project's icons otherwise. */
int Focalized_tabRailStockMarks(void)
{
    return Focalized_xp5StockGlyphs();
}

/* Stock's menu draws the arrow only on the row with the focus (and none on
 * a row it dims): so does the app while stock's font draws it. */
int Focalized_rowArrowOnFocusOnly(void)
{
    return Focalized_xp5StockGlyphs();
}

/* Stock's MY tab mark (the last of its eight tab marks, after the
 * playback tab's); the app's MY MENU title begins with no picture. */
unsigned int Focalized_myMenuStockMark(void)
{
    return FOCALIZED_XP5_MY_MARK;
}

/* A title wider than the bar condenses before the page counter (a German
 * title reached the counter: BILDQUALITÄTS-EINSTELLUNG). */
int Focalized_titleFits(void)
{
    return Focalized_xp5StockGlyphs();
}

/* Stock's rail marks the chosen tab's screens on its box (a large red mark
 * for the screen shown, small ones for the others): so does the app's
 * while stock's font draws. */
int Focalized_tabRailPageMarks(void)
{
    return Focalized_xp5StockGlyphs();
}

/* In stock's menu the front command dial turns screens of eight rows,
 * focusing a screen's first row, and past a tab's first or last screen
 * goes on into the neighboring tab (stock's frames):
 * so it does in the app. */
int Focalized_frontDialScreens(void)
{
    return 1;
}

/* Stock draws no arrow on a row it dims (MONOCHROMATIC COLOR, APERTURE
 * SETTING). */
int Focalized_dimmedRowArrows(void)
{
    return 0;
}

int Focalized_xp5ComplexScript(void)
{
    const unsigned int identity = FM_StockResources_fontIdentity();
    return identity == FONT_ARABIC || identity == FONT_THAI;
}

unsigned int Focalized_xp5GlyphsCached(void)
{
    return owner.cache ? owner.cache->count : 0u;
}

static int attach(struct x70_glyphs *cache)
{
    struct Focalized_Xp5GlyphsState *state = &Focalized_xp5GlyphsState;
    const int result = FM_StockResources_glyphsAttach(&owner, cache, pages, FOCALIZED_XP5_GLYPH_PAGES,
                                                      scratch, sizeof scratch, 0);
    ++state->attaches;
    state->owner = &owner;
    return result;
}

static int follow(void)
{
    return FM_StockResources_glyphsFollowFont(&owner);
}

static int serve(struct x70_glyph_wants *wants, int where)
{
    struct Focalized_Xp5GlyphsState *state = &Focalized_xp5GlyphsState;
    const unsigned int failed = owner.failed, start = FM_FocalHost_timestampMs();
    unsigned int took;
    int changed;
    if (where != FOCAL_RUNTIME_PICTURES_SERVE_UPDATE) return 2;
    ++state->serves;
    changed = FM_StockResources_glyphsServe(&owner, wants);
    took = FM_FocalHost_timestampMs() - start;
    state->serve_ms_last = took;
    if (took > state->serve_ms_max) state->serve_ms_max = took;
    state->serve_ms_total += took;
    /* The engine refused and the cache holds nothing (a new cache, or one
     * a new font emptied): the baked font for the open page. A refusal
     * beside drawn glyphs leaves only that batch's glyphs missing. */
    if (owner.failed != failed && !owner.cache->count) {
        ++state->failures;
        return -1;
    }
    return changed;
}

/* The page's text changed fonts: the menu's texts keep stock's pictures
 * while stock's font draws them (the baked font has none), and the rows
 * are read again in the layout that follows. */
static void active(int stock)
{
    FM_StockMenuTree_keepPictures(stock);
    FM_Menu_advanceRevision();
}

static const struct Focal_RuntimePicturesGlyphSource source = {
    .font = font, .attach = attach, .follow = follow, .serve = serve, .active = active,
};

const struct Focal_RuntimePicturesGlyphSource *Focalized_xp5GlyphSource(void)
{
    return &source;
}

int Focalized_xp5StockGlyphs(void)
{
    return Focal_RuntimePictures_state.source_active != 0;
}

/* Stock's menu changes in one step: no page slides, no panel motion. Every
 * frame of a slide costs the software renderer a full layout and draw (up
 * to 0.08 s on the camera), which the owner saw as lag. */
int Focalized_reduceMotion(void)
{
    return 1;
}

/* Stock's line under its menu's rows, BACK EXIT, in its own words: its
 * text FOCALIZED_XP5_FOOTER_TEXT (a spacer, the BACK button's picture and
 * EXIT in the camera's language), drawn while stock's font draws, in
 * stock's gray. */
int Focalized_menuFooter(struct Focal_Text *text, unsigned int *size, Clay_Color *ink)
{
    char utf8[sizeof text->utf8];
    unsigned int bytes = 0;
    if (!Focalized_xp5StockGlyphs() ||
        FM_StockResources_text(FOCALIZED_XP5_FOOTER_TEXT, utf8, sizeof utf8, &bytes) != 1 || !bytes)
        return 0;
    Focal_textSet(text, utf8);
    *size = FOCALIZED_XP5_FOOTER_SIZE;
    *ink = (Clay_Color){140, 140, 140, 255};
    return 1;
}
