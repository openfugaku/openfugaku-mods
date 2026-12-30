#ifndef FOCALIZED_XP5_GLYPHS_H
#define FOCALIZED_XP5_GLYPHS_H

/* The app's glyphs from stock's resident font (glyphs.c), given to the
 * pictures provider as its glyph source. */
#include <stdint.h>

struct Focal_RuntimePicturesGlyphSource;
struct FM_StockGlyphs;

/* Pages of the cache (lib/glyphs' X70_GLYPHS_PAGE_BYTES each) and the
 * engine's scratch: FM_StockResources_fontScratchBytes of the largest glyph
 * size the app asks for (48, a picture up to four cells wide). */
#ifndef FOCALIZED_XP5_GLYPH_PAGES
#define FOCALIZED_XP5_GLYPH_PAGES 4
#endif
#define FOCALIZED_XP5_GLYPHS_SCRATCH (4u * 48u * 48u * 5u)

/* The theme's sizes while the page draws from stock's font (absent.c):
 * row names and values, the title, the title's page number and count. */
#define FOCALIZED_XP5_STOCK_TEXT_SIZE 30
#define FOCALIZED_XP5_STOCK_TITLE_SIZE 26
#define FOCALIZED_XP5_STOCK_PAGE_SIZE 36
#define FOCALIZED_XP5_STOCK_TOTAL_SIZE 26

const struct Focal_RuntimePicturesGlyphSource *Focalized_xp5GlyphSource(void);
/* 1 while the open page draws from stock's font, 0 while from the baked
 * one (the theme's sizes follow it, absent.c). */
int Focalized_xp5StockGlyphs(void);

/* For checks and emulator runs. `off` (written by a run) keeps the baked
 * font. */
struct Focalized_Xp5GlyphsState {
    uint32_t off, identity, attaches, serves, failures;
    struct FM_StockGlyphs *owner;
    /* The kernel's milliseconds a serve took: the last, the longest, all. */
    uint32_t serve_ms_last, serve_ms_max, serve_ms_total;
};
extern struct Focalized_Xp5GlyphsState Focalized_xp5GlyphsState;

/* Widest a row's text value draws (Focalized_rowValueMaxWidth), in pixels:
 * the half of the list's width stock's longest values take at most. */
#define FOCALIZED_XP5_VALUE_MAX_WIDTH 360u
unsigned int Focalized_rowValueMaxWidth(void);
/* 1 while the rail draws stock's own tab marks (MenuTabsPage.c). */
int Focalized_tabRailStockMarks(void);
/* 0: dimmed rows show no arrow, as stock's (MenuRows.c). */
int Focalized_dimmedRowArrows(void);
/* 1 while stock's font draws: the arrow only on the focused row (MenuRows.c). */
int Focalized_rowArrowOnFocusOnly(void);
/* Stock's MY tab mark, a picture of its font (U+F2E1 to U+F2E8 are its
 * eight tab marks: shooting, AF/MF, I.Q., flash, movie, wrench, playback,
 * MY), drawn on the rail's MY tab while stock's marks are (MenuTabsPage.c). */
#define FOCALIZED_XP5_MY_MARK 0xf2e8u
unsigned int Focalized_myMenuStockMark(void);
/* 1 while stock's font draws: the rail marks the chosen tab's screens
 * (MenuTabsPage.c, Focal_TabRailProps.page_marks). */
int Focalized_tabRailPageMarks(void);
/* 1: the front command dial changes the tab, as in stock's menu
 * (MenuTabsPage.c, FOCALIZED_KEY_SCREEN_NEXT and _PREVIOUS from input.c). */
int Focalized_frontDialScreens(void);
/* 1 while stock's font draws: a long title condenses before the page
 * counter (MenuTabsPage.c, Focal_TitleBarProps.fit_title). */
int Focalized_titleFits(void);

/* Stock's value column, measured on stock's frames (720 by 480): values
 * start at x 528, 425 pixels from the app's row edge at x 103, and run up to
 * the chevron; the chevron sits at the row's right edge (absent.c). */
#define FOCALIZED_XP5_VALUE_COLUMN_LEFT 425u
#define FOCALIZED_XP5_VALUE_COLUMN_X 528u
/* The width stock's menu is designed at; a narrower canvas (the
 * viewfinder's 640) has each horizontal place of it in proportion
 * (absent.c, across). */
#define FOCALIZED_XP5_DESIGN_WIDTH 720u
/* Condense levels fitted text shares with stock's font (in 32nds), as the
 * X-T3's small atlas does. */
#define FOCALIZED_XP5_FIT_STEP 4u
/* Stock's font draws its pictures (a film's logo, the STD mark) by their
 * height alone, so a value of pictures does not condense into the column.
 * In the viewfinder stock's own menu has every picture 640/720 as wide as
 * on the rear screen (ran: its STD mark is 58 units wide there and 51 in
 * the viewfinder); the app's canvas keeps its glyphs' shape, so such a value
 * is drawn smaller there instead, down to this many 32nds of its size
 * (focal_layer_layout.h, Focal_LayerLayout_fitShrink): 640/720 is 28.4. */
#define FOCALIZED_XP5_FIT_SHRINK 26u
#define FOCALIZED_XP5_VALUE_COLUMN_WIDTH 150u

/* Stock's menu screen around the rows (absent.c), measured on stock's
 * frames: the title band, the BACK EXIT band, how much further right than
 * the app's base theme stock starts a row's name, how far short of the
 * value column a long name ends (beyond the theme's value gap), and the
 * chevron's padding from the row's right edge. */
#define FOCALIZED_XP5_TITLE_HEIGHT 60u
#define FOCALIZED_XP5_FOOTER_HEIGHT 36u
#define FOCALIZED_XP5_LABEL_SHIFT 9u
#define FOCALIZED_XP5_LABEL_CLEARANCE 46u
#define FOCALIZED_XP5_CHEVRON_INSET 7u
/* Stock's BACK EXIT line: its text number (U+E120 spacer, U+F000 the BACK
 * button's picture, EXIT; the same text as the X70's BACK EXIT footer
 * holds) and the size it is drawn at. */
#define FOCALIZED_XP5_FOOTER_TEXT 0x176u
#define FOCALIZED_XP5_FOOTER_SIZE 26u

/* 1 while the camera's language is one the app cannot draw (Arabic, Farsi
 * and Hebrew in the ARABIC font, Thai in the THAI font: stock lays their
 * runs out as a whole, per character they come out wrong): MENU/OK then
 * opens stock's menu, as with MENU STYLE STOCK, until the language is one
 * the app draws again (style.c). */
int Focalized_xp5ComplexScript(void);

int Focalized_reduceMotion(void);

#endif
