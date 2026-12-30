#ifndef FOCALIZED_ASSETS_H
#define FOCALIZED_ASSETS_H

#include "focal_theme_assets.h"

/* Artwork drawn in its own colors (fixed-color mod declarations): the RGBA
 * page atlas holds it, not the tinted icon atlas. */
int Focalized_x70ColoredArtwork(unsigned int id, unsigned int paint_set);

struct Focal_ResolvedArtwork;
unsigned int Focalized_x70ArtworkId(unsigned int resource);
void Focalized_x70ResolveArtwork(unsigned int resource, struct Focal_ResolvedArtwork *out);
int Focalized_x70CustomChoiceArtwork(const char *key, unsigned int index,
                                    struct Focal_ResolvedArtwork *out);

struct x70_vectors;
struct x70_vector;
struct x70_vector_paints;
/* The paint set that draws stock artwork as stock's shooting display paints
 * it with these three colors, in the RGBA atlas: the black, white and red
 * placeholders become `paints`, every other paint stays. Kind 6 objects pass
 * the placeholders themselves, kind 5 objects their color groups. 0 when
 * the paint set table is full. */
unsigned int Focalized_stockPaintSet(const struct x70_vector_paints *paints);
struct Focal_VectorAsset;
int Focalized_x70PrepareVector(const struct x70_vector *entry, const void **resource,
                               const struct x70_vector_paints **paints);
int Focalized_x70EnsureVectors(struct x70_vectors *vectors,
                             const struct Focal_VectorAsset *assets, unsigned int count,
                             unsigned int height);
/* The artwork lib/focal/ui prepares: the functions above and the page
 * artwork budget (graphics_budget.h). */
struct Focal_Artwork;
extern const struct Focal_Artwork Focalized_artwork;


/* Convert X70 model artwork into the semantic page vocabulary. */
enum Focal_AssetRole Focalized_x70AssetRole(unsigned int artwork);
enum Focal_AssetKind Focalized_x70ArtworkKind(unsigned int artwork);
enum Focal_AssetRole Focalized_x70TabRole(unsigned int stock_vector);
/* The stock mode badge's icon glyph for a tab title, 0 when none. */
unsigned int Focalized_x70TabBadgeGlyph(unsigned int title);
/* Select the stock record column for a normal root row or child choice. */
unsigned int Focalized_x70MenuLabelResource(unsigned int row_label,
                                           unsigned int choice_label,
                                           int child_choice);
enum Focal_AssetRole Focalized_x70LeadingAsset(const char *text,
                                               unsigned int *bytes,
                                               unsigned int *glyph);

/* Resolve semantic roles to X70 1.10 glyphs, vectors, or owned tab icons. */
int Focalized_x70AssetResolve(enum Focal_AssetRole role,
                            struct Focal_ResolvedAsset *asset);


int Focalized_KeyCaption_resolve(const struct Focal_FooterHint *hint,
                              char *text, unsigned int capacity,
                              struct Focal_KeyCaption *out);
struct Focal_BadgeAsset Focalized_badgeAsset(unsigned int glyph, unsigned char accent);

struct Focal_TitleIcon Focalized_TitleIcon_resolve(const struct Focal_Row *title);

int Focalized_FooterHint_resolve(const struct Focal_FooterHint *hint,
                                 char *out, unsigned int capacity);

/* These functions as the toolkit components' theme assets
 * (component_resources_x70_110.c). */
extern const struct Focal_ThemeAssets Focalized_themeAssets;
/* The default theme drawing Focalized UI's artwork. */
const struct Focal_Theme *Focalized_theme(void);
/* Adjusts the theme Focalized_theme returns each time it is asked for, from
 * `base` (FujiMod's appearance settings, appearance.c); null leaves it. */
extern void (*Focalized_themeAdjust)(struct Focal_Theme *theme, const struct Focal_Theme *base);

#endif
