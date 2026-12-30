#ifndef FOCAL_PAGE_VECTORS_H
#define FOCAL_PAGE_VECTORS_H

#include "x70_vectors.h"
#include "focal_assets.h"
struct Focal_LayerTree;

/* Large images belong to the current page, not the resident icon cache. */
struct Focal_PageVectors { struct x70_vectors cache; };
/* The atlas page an image needs at its height by width (0: its measured
 * width), drawn with its paint set. */
unsigned int Focal_vectorPageSize(const struct Focal_Artwork *artwork,
                                  const struct Focal_VectorAsset *asset);
/* Copied under the tree claim; preparation consumes only these descriptors. */
struct Focal_VectorList {
    struct Focal_VectorAsset items[2u * X70_VECTORS_MAX];
    unsigned int count;
    /* Retained: the tree and its content generation it was collected at.
     * Listed again (Focal_vectorListBegin): the last listing's count, and
     * whether this one differs from it so far. */
    const struct Focal_LayerTree *tree;
    unsigned int generation, previous, changed;
};
struct Focal_VectorDescriptors {
    struct Focal_VectorList retained, visible;
};
/* List again; Focal_vectorListChanged then says whether the new list differs
 * from the last one. */
void Focal_vectorListBegin(struct Focal_VectorList *);
int Focal_vectorListAdd(struct Focal_VectorList *, unsigned int id, unsigned int height,
                        unsigned int width, unsigned int paint_set);
int Focal_vectorListChanged(const struct Focal_VectorList *);
/* The images of every layer's content, at the output's pixels: the scales are
 * its pixels per layout pixel (Focal_DL_imagePixels). The list is collected again only when
 * the tree's content changed since: returns 1 when it was, 0 when the list
 * was current, -1 when it does not fit. */
int Focal_collectRetainedVectors(struct Focal_VectorList *, const struct Focal_LayerTree *,
                                 float scale_x, float scale_y);
/* Prepare up to `budget` of the tree's missing icons, visible ones first.
 * The tree's icons are the frame's working set: a full atlas evicts the
 * least recently used page of the others. Returns the icons still missing
 * (0 when all are ready), or -1 when the tree's icons exceed the atlas. */
int Focal_screenVectorsPrepare(struct x70_vectors *, const struct Focal_Artwork *,
                               const struct Focal_VectorDescriptors *,
                                 unsigned int budget);
/* Configure the page atlas for `size`-texel pages within `artwork`'s budget
 * if it does not already use that page size. Returns 0 on success, -1 on error. */
int Focal_PageVectors_configure(struct Focal_PageVectors *, const struct Focal_Artwork *,
                                unsigned int size);
/* VGLIB, context current. Prepare copied visible artwork, reusing measured
 * entries from both atlases; repack on changes. A frame that shows none
 * releases the page unless `keep`, for artwork a later frame shows again. */
int Focal_PageVectors_prepare(struct Focal_PageVectors *, const struct Focal_Artwork *,
                              const struct Focal_VectorDescriptors *,
                                const struct x70_vectors *icons, int keep);
void Focal_PageVectors_close(struct Focal_PageVectors *);

#endif
