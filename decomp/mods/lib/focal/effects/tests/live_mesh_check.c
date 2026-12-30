/* Self-contained geometry check: no firmware or shared mod build. */
#include <assert.h>
#include <string.h>
#include <stdlib.h>
static void record_buffer_sub_data(unsigned int target, size_t offset, size_t byte_count, const void *data);
static void record_draw_elements(unsigned int mode, int count, unsigned int type, const void *indices);
#define gles_buffer_sub_data record_buffer_sub_data
#define gles_draw_elements record_draw_elements
#include "../effects.c"
#undef gles_buffer_sub_data
#undef gles_draw_elements

static struct effect_vertex uploaded[64];
static int draws, displaced, index_count, check_orientation;
static void record_buffer_sub_data(unsigned int target, size_t offset, size_t size, const void *data)
{
    (void)offset;
    if (target == GL_ARRAY_BUFFER) {
        assert(size <= sizeof uploaded);
        memcpy(uploaded, data, size);
        for (unsigned int i = 0; i < size / sizeof uploaded[0]; ++i) {
            /* Mask stays linear even where the background bends. */
            assert(m_fabsf(uploaded[i].u1 - uploaded[i].x / 100) < 0.00001f);
            assert(m_fabsf(uploaded[i].v1 - uploaded[i].y / 100) < 0.00001f);
            displaced |= m_fabsf(uploaded[i].u0 - uploaded[i].u1) > 0.001f;
        }
    } else if (check_orientation && target == GL_ELEMENT_ARRAY_BUFFER) {
        const unsigned short *indices = data;
        for (size_t i = 0; i < size / sizeof *indices; i += 3) {
            const struct effect_vertex a = uploaded[indices[i]];
            const struct effect_vertex b = uploaded[indices[i + 1]];
            const struct effect_vertex c = uploaded[indices[i + 2]];
            assert((b.u0-a.u0)*(c.v0-a.v0) > (b.v0-a.v0)*(c.u0-a.u0));
        }
    }
}
static void record_draw_elements(unsigned int mode, int count, unsigned int type, const void *indices)
{
    (void)mode; (void)type; (void)indices;
    index_count = count;
    ++draws;
}
static unsigned int allocations, releases;
static int refuse_allocation;
static void *allocate_effect(unsigned int bytes)
{
    if (refuse_allocation) return 0;
    void *block = malloc(bytes);
    assert(block);
    ++allocations;
    return block;
}
static void release_effect(void *block)
{
    assert(block);
    ++releases;
    free(block);
}

static void check_effect_lifetime(void)
{
    static struct Focal_LayerGL owners[6];
    int *backdrop = &Focal_Effects_drawers.backdrop;
    int *mesh = &Focal_Effects_drawers.mesh;
    *backdrop = 1;
    *mesh = 2;
    assert(!effect_slots);
    refuse_allocation = 1;
    owners[0].allocate = allocate_effect;
    owners[0].release = release_effect;
    assert(!get_slot(&owners[0], *backdrop) && !effect_slots);
    refuse_allocation = 0;
    for (unsigned int i = 0; i < 6; ++i) {
        owners[i].allocate = allocate_effect;
        owners[i].release = release_effect;
        struct effect_slot *slot = get_slot(&owners[i], *backdrop);
        assert(slot && !slot->mask_pixels && slot == get_slot(&owners[i], *backdrop));
    }
    assert(allocations == 6);
    struct effect_slot *slot = get_slot(&owners[2], *mesh);
    refuse_allocation = 1;
    assert(ensure_mask_pixels(slot) == -1 && !slot->mask_pixels);
    refuse_allocation = 0;
    assert(!ensure_mask_pixels(slot));
    assert(!ensure_mask_pixels(slot) && allocations == 7);
    destroy_drawer(backdrop, &owners[2]);
    assert(find_slot(&owners[2]) == slot && !releases);
    destroy_drawer(mesh, &owners[2]);
    assert(!find_slot(&owners[2]) && releases == 2);
    for (unsigned int i = 0; i < 6; ++i) destroy_drawer(backdrop, &owners[i]);
    assert(!effect_slots && allocations == releases);
}

int main(void)
{
    check_effect_lifetime();
    struct effect_slot slot = {0};
    const struct effect_vertex v[4] = {
        {0,0,0,0,0,0}, {100,0,1,0,1,0}, {100,100,1,1,1,1}, {0,100,0,1,0,1}};
    const unsigned short idx[6] = {0,1,2,0,2,3};
    const short box[4] = {0,0,100,100};
    submit_backdrop(&slot, v, 4, idx, 6, 0, 0, box, 0, .01f, .01f);
    assert(draws == 1 && index_count == 6 && !displaced);
    submit_backdrop(&slot, v, 4, idx, 6, 4, 0, box, 0, .01f, .01f);
    assert(draws == 2 && index_count == 96 && displaced);
    /* A vertical stripe at x=25 bends most at mid-height. */
    assert(m_fabsf(uploaded[1].u0 - .25f) < .00001f);
    assert(m_fabsf(uploaded[6].u0 - .26125f) < .00001f);
    assert(m_fabsf(uploaded[11].u0 - .265f) < .00001f);

    displaced = 0;
    submit_backdrop(&slot, v, 4, idx, 6, 4, 100, box, 0, .01f, .01f);
    assert(index_count == 54 && displaced);

    /* A T-junction at (38,37) splits the neighboring quad's longer edge
     * between its global y=25 and y=50 grid knots. */
    struct effect_vertex quad[4];
    unsigned short indices[6];
    unsigned int nv = 0, ni = 0;
    append_quad(quad, &nv, indices, &ni, 0,0,38,100, 0,0,.38f,1, 0,0,.38f,1);
    submit_backdrop(&slot, quad, nv, indices, ni, 4, 0, box, 0, .01f, .01f);
    const struct effect_vertex a = uploaded[5], b = uploaded[8];
    assert(a.x == 38 && a.y == 25 && b.x == 38 && b.y == 50);
    nv = ni = 0;
    append_quad(quad, &nv, indices, &ni, 38,37,100,100, .38f,.37f,1,1, .38f,.37f,1,1);
    submit_backdrop(&slot, quad, nv, indices, ni, 4, 0, box, 0, .01f, .01f);
    const float t = (37.f - a.y) / (b.y - a.y);
    assert(m_fabsf(uploaded[0].u0 - (a.u0 + t * (b.u0 - a.u0))) < .00001f);
    assert(m_fabsf(uploaded[0].v0 - (a.v0 + t * (b.v0 - a.v0))) < .00001f);
    /* Exercise the corner/strip splits of odd and even capsule thumbs.
     * Test UVs increase down the screen, hence the negative V scale. */
    check_orientation = 1;
    for (int height = 2; height <= 40; ++height) {
        const int radius = height / 2, width = height + 24;
        const struct Focal_BackdropCorners corners = {
            .x = {radius, radius, radius, radius},
            .y = {radius, radius, radius, radius},
        };
        const short thumb[4] = {0, 0, width, height};
        const int xs[] = {0, radius, width-radius, width};
        const int ys[] = {0, radius, height-radius, height};
        for (int y = 0; y < 3; ++y) for (int x = 0; x < 3; ++x) {
            if (ys[y] == ys[y+1]) continue;
            nv = ni = 0;
            append_quad(quad, &nv, indices, &ni, xs[x],ys[y],xs[x+1],ys[y+1],
                xs[x]*.01f,ys[y]*.01f,xs[x+1]*.01f,ys[y+1]*.01f,
                xs[x]*.01f,ys[y]*.01f,xs[x+1]*.01f,ys[y+1]*.01f);
            for (int loss = 0; loss <= 50; loss += 50)
                submit_backdrop(&slot, quad, nv, indices, ni, 24, loss, thumb,
                                &corners, .01f, -.01f);
        }
    }
    return 0;
}
