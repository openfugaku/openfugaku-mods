#ifndef FOCAL_SDK_ARTWORK_H
#define FOCAL_SDK_ARTWORK_H

/* Browser examples supply their own artwork in place of camera resources. */
#define SDK_PREVIEW_ARROW_UP   0xfa000001u
#define SDK_PREVIEW_ARROW_DOWN 0xfa000002u
#define SDK_PREVIEW_WB_GRID    0xfa000003u

struct x70_vectors;
int Focal_SDKPreview_ensureArtwork(struct x70_vectors *vectors, const unsigned int *ids,
                                   unsigned int count, unsigned int height);

#endif
