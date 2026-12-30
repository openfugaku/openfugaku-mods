/* FujiMod build identity, drawn above every stock screen. Live view shows
 * the word and the full version at the top left. Menus show the full
 * footer at the end of the help bar opposite the hints; playback leaves
 * stock information unobstructed. The saved preference and its Dev Tools menu
 * item are in build_overlay_setting.c. */
#include "fm_event.h"
#include "fm_screen_note.h"
#include "fm_screen_overlay.h"
#include "fujimod.h"
#include "fujimod_assets.generated.h"
#include "x70_osd_image.h"
#include "x70_osd_raster.h"

/* FUJIMOD_FOOTER_RIGHT, _LEFT or _HIDDEN: where the last menu footer went. */
volatile unsigned int fujimod_footer_side;

/* build_overlay_setting.c: the saved on/off preference. */
extern volatile int build_overlay_enabled;

static void draw_brand(int x, int y)
{
    const struct x70mod_image *image = &fujimod_assets[FUJIMOD_BRAND];
    x70_osd_raster_in_group(1, x, y, &fujimod_brand_raster,
        image->width, image->height, image->width, image->height);
}

static void draw_text(int x, int y, const char *text)
{
    const struct x70mod_glyph *glyph;
    unsigned int height = fujimod_assets[FUJIMOD_FONT].height;
    for (; *text; text++) {
        glyph = x70_osd_glyph(fujimod_glyphs, FUJIMOD_GLYPH_COUNT, *text);
        if (!glyph) continue;
        x70_osd_raster_in_group(1, x, y, &fujimod_glyph_rasters[glyph - fujimod_glyphs],
            glyph->width, height, glyph->width, height);
        x += glyph->advance;
    }
}

static void paint_live(void)
{
    draw_brand(fujimod_live_brand_at.x, fujimod_live_brand_at.y);
    draw_text(fujimod_live_version.x, fujimod_live_version.y, fujimod_live_version.text);
    draw_text(fujimod_live_builder.x, fujimod_live_builder.y, fujimod_live_builder.text);
}

static void paint_footer(void)
{
    unsigned int i, side = fujimod_footer_side;

    if (side >= FUJIMOD_FOOTER_SIDES) return;
    draw_brand(fujimod_brand_at[side].x, fujimod_brand_at[side].y);
    for (i = 0; i < FUJIMOD_LINE_COUNT; i++)
        draw_text(fujimod_lines[side][i].x, fujimod_lines[side][i].y, fujimod_lines[side][i].text);
}

/* Both sides hold the same pixels: switching only moves them. */
static struct FM_ScreenNote footer[FUJIMOD_FOOTER_SIDES];
static struct FM_ScreenNote live;

static void place_notes(void)
{
    unsigned int i, side;
    int right, bottom;

    for (side = 0; side < FUJIMOD_FOOTER_SIDES; side++) {
        struct FM_ScreenNote *note = &footer[side];
        right = fujimod_brand_at[side].x + fujimod_assets[FUJIMOD_BRAND].width;
        bottom = fujimod_brand_at[side].y + fujimod_assets[FUJIMOD_BRAND].height;
        note->x = fujimod_brand_at[side].x;
        note->y = fujimod_brand_at[side].y;
        for (i = 0; i < FUJIMOD_LINE_COUNT; i++) {
            const struct fujimod_line *line = &fujimod_lines[side][i];
            int end = line->x + x70_osd_text_width(fujimod_glyphs, FUJIMOD_GLYPH_COUNT, line->text);
            int down = line->y + fujimod_assets[FUJIMOD_FONT].height;
            if (line->x < note->x) note->x = line->x;
            if (line->y < note->y) note->y = line->y;
            if (end > right) right = end;
            if (down > bottom) bottom = down;
        }
        note->width = (unsigned int)(right - note->x);
        note->height = (unsigned int)(bottom - note->y);
        note->keep = FM_SCREEN_NOTE_WHILE_SHOWN;
        note->paint = paint_footer;
    }
    right = fujimod_live_version.x + x70_osd_text_width(fujimod_glyphs, FUJIMOD_GLYPH_COUNT, fujimod_live_version.text);
    bottom = fujimod_live_version.y + fujimod_assets[FUJIMOD_FONT].height;
    if (bottom < fujimod_live_brand_at.y + fujimod_assets[FUJIMOD_BRAND].height)
        bottom = fujimod_live_brand_at.y + fujimod_assets[FUJIMOD_BRAND].height;
    if (fujimod_live_builder.text[0]) {
        int end = fujimod_live_builder.x + x70_osd_text_width(fujimod_glyphs, FUJIMOD_GLYPH_COUNT, fujimod_live_builder.text);
        int down = fujimod_live_builder.y + fujimod_assets[FUJIMOD_FONT].height;
        if (end > right) right = end;
        if (down > bottom) bottom = down;
    }
    live.x = fujimod_live_brand_at.x;
    /* A community build's two lines are taller than the word they are centered on. */
    live.y = fujimod_live_version.y < fujimod_live_brand_at.y ? fujimod_live_version.y : fujimod_live_brand_at.y;
    live.width = (unsigned int)(right - live.x);
    live.height = (unsigned int)(bottom - live.y);
    live.keep = FM_SCREEN_NOTE_ALWAYS;
    live.paint = paint_live;
}

/* The end of the help bar clear of the screen's hints (stock draws BACK EXIT
 * at the left; MENU THEME may move it right), or FUJIMOD_FOOTER_HIDDEN when
 * hints reach into both ends. */
static unsigned int footer_side(void)
{
    int left, right;

    switch (FM_ScreenNote_helpBar(&left, &right)) {
    case FM_SCREEN_HELP_BAR_CLEAR_LEFT:
        return FUJIMOD_FOOTER_LEFT;
    case FM_SCREEN_HELP_BAR_CLEAR_RIGHT:
        return FUJIMOD_FOOTER_RIGHT;
    case FM_SCREEN_HELP_BAR_TAKEN:
        return FUJIMOD_FOOTER_HIDDEN;
    case FM_SCREEN_HELP_BAR_HINTS:
        break;
    }
    if (right <= footer[FUJIMOD_FOOTER_RIGHT].x)
        return FUJIMOD_FOOTER_RIGHT;
    if (left >= footer[FUJIMOD_FOOTER_LEFT].x + (int)footer[FUJIMOD_FOOTER_LEFT].width)
        return FUJIMOD_FOOTER_LEFT;
    return FUJIMOD_FOOTER_HIDDEN;
}

static const struct FM_ScreenNote *identity(enum FM_ScreenNoteOver over)
{
    unsigned int side;

    if (!build_overlay_enabled || over == FM_SCREEN_NOTE_OVER_PLAYBACK) return 0;
    if (over == FM_SCREEN_NOTE_OVER_SHOOTING) return &live;
    side = footer_side();
    fujimod_footer_side = side;
    return side == FUJIMOD_FOOTER_HIDDEN ? 0 : &footer[side];
}

static void fujimod_init(void)
{
    place_notes();
#if defined(XP4_TARGET) && FM_BUILD_OVERLAY_DEFAULT
    /* tools/release/community_check.py reads the username in pure white. */
    if (fujimod_live_builder.text[0]) FM_ScreenOverlay_opaqueLabel();
#endif
    FM_ScreenNote_start(identity);
}
FM_ON(FM_BootScreenOn, fujimod_init);
