#ifndef FM_STOCK_RESOURCES_FONT_H
#define FM_STOCK_RESOURCES_FONT_H
/* Stock's own font, rasterized at run time into the caller's memory.
 *
 * The camera's font engine draws text, and the picture characters of
 * stock's font (Unicode private use: tab icons, mode marks, film logos,
 * control pictures), from the outline fonts it keeps in memory for the
 * camera's language. This part hands the caller one character at a time as
 * one-byte coverage through lib/glyphs' rasterizer, so a mod draws stock's
 * letters and pictures in pictures of its own and stores nothing of the
 * font: every glyph comes from the camera's memory when it is needed.
 *
 * Every function runs on the task stock's font engine runs on (on the
 * X-Processor 5 bodies the UI library's task, where stock's display updates
 * run), never while stock is inside a text call of its own. */

struct x70_glyph_rasterizer;

/* Scratch one character needs at most at a glyph size of lib/glyphs
 * (X70_GLYPH_SIZE): the engine's picture of the character and its
 * coverage. 0 for a size the engine refuses. */
unsigned int FM_StockResources_fontScratchBytes(unsigned int size);

/* The caller's scratch, kept until the next call (0 takes it away). A
 * character too large for it fails to rasterize. */
void FM_StockResources_fontSetScratch(void *scratch, unsigned int bytes);

/* The font stock's engine holds now, as a number that changes when stock
 * changes it (the camera's language changes the resident font); 0 while
 * the engine is not loaded or holds none. A glyph cached under another
 * number is stale. */
unsigned int FM_StockResources_fontIdentity(void);

/* lib/glyphs' rasterizer over stock's engine, or 0 on a body without one.
 * begin keeps stock's text configuration and sets white coverage at the
 * glyph size; end gives stock its configuration back. A rasterized cell's
 * left and top place its ink from the pen and the line's top; its advance
 * is the engine's own width of the character, in lib/glyphs' 1/8 pixel
 * units (the engine answers whole pixels). */
const struct x70_glyph_rasterizer *FM_StockResources_fontRasterizer(void);

/* A whole text as one cell, for scripts whose letters change with their
 * neighbors (Arabic and Farsi joining, Thai marks, Hebrew order): stock's
 * engine lays out and draws the run as stock draws its own texts. The run
 * is UTF-8, at most FM_STOCK_RESOURCES_FONT_RUN_UNITS UTF-16 units and at
 * most 1,024 pixels wide; `out` gets its ink (one-byte coverage in the
 * scratch, valid until the next call), its left and top from the pen and
 * the line's top, and its advance, the engine's width of the whole run
 * (1/8 pixel units, as every x70_glyph_bitmap).
 * Runs its own batch (the rasterizer's begin and end): never inside one.
 * 0, or nonzero when the engine, the scratch or the text refuses. */
#define FM_STOCK_RESOURCES_FONT_RUN_UNITS 63u
struct x70_glyph_bitmap;
int FM_StockResources_fontRasterizeRun(const char *utf8, unsigned int length, unsigned int size,
                                       struct x70_glyph_bitmap *out);

#endif
