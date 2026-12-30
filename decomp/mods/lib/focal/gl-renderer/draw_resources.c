#include "api.h"
#include "focal_batch_textures.h"
#include "x70_gles.h"

int Focal_LayerGL_pushTarget(struct Focal_LayerGL *r, unsigned int framebuffer,
                            const struct FM_Rect *box)
{
    const struct Focal_GLTarget *top = r->target;
    struct Focal_GLTarget *next = r->targets + (top ? top - r->targets + 1 : 0);
    if (next == r->targets + sizeof r->targets / sizeof r->targets[0])
        return -1;
    *next = (struct Focal_GLTarget){framebuffer, *box};
    r->target = next;
    gles_bind_framebuffer(GL_FRAMEBUFFER, framebuffer);
    return 0;
}

void Focal_LayerGL_popTarget(struct Focal_LayerGL *r)
{
    const struct Focal_GLTarget *top = r->target;
    if (!top) return;
    const struct Focal_GLTarget *parent = top == r->targets ? 0 : top - 1;
    r->target = parent;
    gles_bind_framebuffer(GL_FRAMEBUFFER, parent ? parent->framebuffer : 0);
}

unsigned int Focal_LayerGL_texture(const struct Focal_LayerGL *r, unsigned int slot,
                                   unsigned int *size)
{
    *size = Focal_Batch_textureSize(slot, r->draw_vectors);
    if (slot < FOCAL_LAYER_GL_VECTOR_TEXTURE) return r->textures[slot];
    unsigned int page = slot - FOCAL_LAYER_GL_VECTOR_TEXTURE;
    const struct x70_vectors *cache = x70_vector_atlas(r->draw_vectors, page);
    return cache ? cache->textures[page % X70_VECTORS_PAGES] : 0;
}
