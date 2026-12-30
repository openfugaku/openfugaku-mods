/* The marks in stock's font engine: a hook around each of the four entries stock uses once the engine is set up.
 * Setting it up (X-S10 3.11: 0x03c6e098) is the first thing `uilib` does after a start. The stock call returns into the
 * hook on every path, its error paths included, so an entry is always followed by its way out. */
#include "x70mod.h"
#include "fm_hook.h"
#include "font_use.h"
#include "../include/target/fm_focal_host_glyph_post.h"

/* The task each core runs. `uilib` and the UI task run on core 0 only. */
extern const volatile unsigned int *const volatile threadx_current_threads[];

typedef unsigned int stock_font_fn(unsigned int, unsigned int, unsigned int, unsigned int);

/* The stock call with its answer. None of the four takes more than four arguments. */
#define FONT_CALL(entry, name, loads) \
    int name(unsigned int *args); \
    FM_ARM32_LONG_ENTRY_ARGS(entry, name); \
    int name(unsigned int *args) \
    { \
        FM_FocalHostXp4_fontEnters(threadx_current_threads[0], loads); \
        args[0] = FM_ENTRY_ARGS_STOCK(name, stock_font_fn)(args[0], args[1], args[2], args[3]); \
        FM_FocalHostXp4_fontLeaves(loads); \
        return 1; \
    }

FONT_CALL(ov48b_configure_font, FM_FocalHostXp4_fontConfigure, 0)
FONT_CALL(ov48b_get_text_metrics, FM_FocalHostXp4_fontMetrics, 0)
FONT_CALL(focal_font_rasterize, FM_FocalHostXp4_fontRasterize, 0)
/* A language with another font file: it closes the font, reads the file from flash and opens it. */
FONT_CALL(ov48b_select_language, FM_FocalHostXp4_fontLanguage, 1)

/* The hook's two words at an entry: ldr pc, [pc, #-4] and the address it loads. */
#define LONG_BRANCH 0xe51ff004u
static int marked(const char *entry, void (*hook)(void))
{
    const volatile unsigned int *word = (const volatile unsigned int *)(unsigned long)entry;
    return word[0] == LONG_BRANCH && word[1] == (unsigned int)(unsigned long)hook;
}

int FM_FocalHostXp4_fontMarked(void)
{
    return marked(ov48b_configure_font, FM_FocalHostXp4_fontConfigure_entry) &&
           marked(ov48b_get_text_metrics, FM_FocalHostXp4_fontMetrics_entry) &&
           marked(focal_font_rasterize, FM_FocalHostXp4_fontRasterize_entry) &&
           marked(ov48b_select_language, FM_FocalHostXp4_fontLanguage_entry);
}
