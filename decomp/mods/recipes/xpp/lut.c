/* A recipe's LUT (recipe.schema.json "lut") on the camera's LUT engine (lib/luts, weak). A LUT stands
 * in for the film, so it goes on after the recipe's film and leaves with it. Recipes name a LUT by its title, or
 * by its path on the card; here it is a hash of that name, as in the editors. */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target ("general-regs-only")        /* data text, as fields.c */
#endif
#include "x70mod.h"
#include "recipes_xpp.h"
#include "../../lib/luts/include/lut_catalog.h"
#include "../../lib/luts/include/lut_engine.h"
#include "../../lib/focal-editor-json/include/editor_recipe_json.h"
#include <string.h>

int lut_engine_active(void) __attribute__((weak));
const char *lut_engine_held(void) __attribute__((weak));
int lut_engine_preview(const char *path) __attribute__((weak));
void lut_engine_preview_end(void) __attribute__((weak));
int lut_engine_apply(const char *path) __attribute__((weak));
void lut_engine_leave(void) __attribute__((weak));
const struct lut_entry *lut_catalog_entry(unsigned int index) __attribute__((weak));
int lut_catalog_find(const char *path) __attribute__((weak));
unsigned int FM_LutEngine_opacity(void) __attribute__((weak));
void FM_LutEngine_previewOpacity(unsigned int percent) __attribute__((weak));
int FM_LutEngine_setOpacity(const char *path, unsigned int percent) __attribute__((weak));
void FM_LutEngine_previewStock(int enabled) __attribute__((weak));
#define HAS_LUTS (lut_engine_apply && lut_catalog_entry && FM_LutEngine_previewStock)

static const struct lut_entry *find(unsigned int lut)
{
    const struct lut_entry *entry;
    for (unsigned int i = 0; lut && HAS_LUTS && (entry = lut_catalog_entry(i)); ++i)
        if (FM_EditorRecipe_hashName(entry->name) == lut || FM_EditorRecipe_hashName(entry->path) == lut) return entry;
    return 0;
}

int rx_lut_missing(unsigned int lut) { return lut && !find(lut); }
const char *rx_lut_name(unsigned int lut) { const struct lut_entry *const entry = find(lut); return entry ? entry->name : 0; }

unsigned int rx_lut_current(unsigned char *amount)
{
    *amount = 100;
    if (!HAS_LUTS || !lut_engine_active()) return 0;
    const int at = lut_catalog_find(lut_engine_held());
    if (at < 0) return 0;
    *amount = (unsigned char)FM_LutEngine_opacity();
    return FM_EditorRecipe_hashName(lut_catalog_entry((unsigned int)at)->name);
}

/* persist 0: only in live view, until the next call. A LUT the card lacks is as none. */
void rx_lut_set(unsigned int lut, unsigned int amount, int persist)
{
    const struct lut_entry *const entry = find(lut);
    if (!HAS_LUTS) return;
    const int on = lut_engine_active(), same = on && entry && !strcmp(lut_engine_held(), entry->path);
    if (!entry) {
        lut_engine_preview_end();
        if (persist && on) lut_engine_leave();
        FM_LutEngine_previewStock(!persist && on);
        return;
    }
    FM_LutEngine_previewStock(0);
    if (persist) {
        const int on_now = same || lut_engine_apply(entry->path) == 0;
        lut_engine_preview_end();
        if (on_now && FM_LutEngine_opacity() != amount) (void)FM_LutEngine_setOpacity(entry->path, amount);
        return;
    }
    if (same) lut_engine_preview_end();
    else (void)lut_engine_preview(entry->path);
    FM_LutEngine_previewOpacity(amount);
}
