#ifndef FOCAL_THEME_ASSETS_H
#define FOCAL_THEME_ASSETS_H

/* The app's artwork for the toolkit components: semantic asset roles
 * resolved to glyphs, vectors and icons, and the stock captions a theme's
 * controls show. The app supplies it with its theme (struct Focal_Theme's
 * `assets`); a theme without one draws no artwork. */

#include "focal_list_page.h"

enum Focal_AssetKind {
    FOCAL_ASSET_KIND_NONE,
    FOCAL_ASSET_KIND_GLYPH,
    FOCAL_ASSET_KIND_VECTOR,
    FOCAL_ASSET_KIND_TAB_ICON,
};

struct Focal_ResolvedAsset {
    unsigned int id;
    unsigned char kind, tab_number;
};

/* A hint's word and its key: `label` on a cap, or the key's own picture. */
struct Focal_KeyCaption {
    char *caption;
    char label[16];
    unsigned int vector;
};

struct Focal_BadgeAsset {
    const char *label;
    unsigned int vector;
};

struct Focal_TitleIcon {
    unsigned int glyph, vector;
    char text[5];
};

struct Focal_KeyActionStyle;
struct Focal_FooterHint;
struct Focal_Theme;

struct Focal_ThemeAssets {
    int (*resolve)(enum Focal_AssetRole role, struct Focal_ResolvedAsset *out);
    /* The asset a label starts with and its encoded bytes. */
    enum Focal_AssetRole (*leading)(const char *text, unsigned int *bytes,
                                    unsigned int *glyph);
    int (*key_caption)(const struct Focal_FooterHint *hint, char *text,
                       unsigned int capacity, struct Focal_KeyCaption *out);
    int (*footer_hint)(const struct Focal_FooterHint *hint, char *text,
                       unsigned int capacity);
    struct Focal_BadgeAsset (*badge)(unsigned int glyph, unsigned char accent);
    struct Focal_TitleIcon (*title_icon)(const struct Focal_Row *title);
    /* A stock caption's text by resource, or 0. */
    const char *(*caption)(unsigned int resource);
    /* Artwork ids at or below this are glyphs in the font; above, vectors. */
    unsigned int glyph_last;
};

#endif
