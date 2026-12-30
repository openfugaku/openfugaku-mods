#include "x70mod.h"
#include "x70_record_image_merge.h"
#include "x70_registration_stack.h"
#include "registration.h"
#include "x70_spare_memory.h"
#include <string.h>

extern void dispatch_delay_ticks(unsigned int);
/* Uncached spare memory, held from the shot's plane reservation to its release. */
X70_SHARED static struct x70_registration_stack_workspace *workspace;
X70_SHARED struct x70_registration_stack_report FM_BurstStack_registration;
X70_SHARED unsigned int FM_BurstStack_registrationRejected;
X70_SHARED static unsigned int generation, waits;

int FM_BurstStack_registrationRetained(void) { return FM_BurstStack_registration.retained != 0; }
int FM_BurstStack_registrationReserve(void)
{
    FM_MEMORY_PLAN(stack, "software-nd/registration", FM_PLAN_FEATURE, FM_PLAN_SHOT, "software-nd",
                   FM_PLAN_DEVICE, sizeof *workspace, 128, 1);
    if (workspace) return -16;
    workspace = FM_PLAN_RESERVE(stack, sizeof *workspace);
    return workspace ? 0 : -12;
}
int FM_BurstStack_registrationRelease(void)
{
    if (FM_BurstStack_registrationRetained()) return -16;
    if (workspace) x70_spare_memory_release(workspace);
    workspace = 0;
    return 0;
}
int FM_BurstStack_registrationReset(void)
{
    if (FM_BurstStack_registrationRetained()) return -16;
    memset(&FM_BurstStack_registration, 0, sizeof FM_BurstStack_registration);
    FM_BurstStack_registrationRejected = 0;
    return 0;
}
static int wait(void *unused)
{
    (void)unused;
    if (++waits > 1000) return -110;
    dispatch_delay_ticks(1);
    return 0;
}
static struct x70_registration_raster raster(const struct x70_image_plane *p)
{
    struct x70_registration_raster r = {{p->address, p->capacity}, p->pitch,
        p->row_bytes, p->rows, 0, X70_REGISTRATION_PACKED_YYCBCR};
    return r;
}
static struct x70_image_plane rectangle(const struct x70_image_plane *p,
    unsigned int x, unsigned int y, unsigned int width, unsigned int height)
{
    struct x70_image_plane v = *p;
    unsigned int offset = y * p->pitch + x * 2;
    v.address += offset; v.capacity -= offset; v.row_bytes = width * 2; v.rows = height;
    return v;
}
static int border(void *stage, const struct x70_image_plane *reference,
    const struct x70_image_plane *output, unsigned int inset)
{
    unsigned int width = output->row_bytes / 2, height = output->rows, i;
    unsigned int rect[4][4] = {{0, 0, width, inset}, {0, height - inset, width, inset},
        {0, inset, inset, height - 2 * inset}, {width - inset, inset, inset, height - 2 * inset}};
    for (i = 0; i < 4; ++i) {
        struct x70_image_plane a = rectangle(reference, rect[i][0], rect[i][1], rect[i][2], rect[i][3]);
        struct x70_image_plane b = rectangle(output, rect[i][0], rect[i][1], rect[i][2], rect[i][3]);
        int status = x70_record_image_transfer(stage, &a, &a, &b, 1);
        if (status) return status;
    }
    return 0;
}

int FM_BurstStack_registerFrame(void *stage, struct x70_image_average *average,
    const struct x70_image_plane *reference, const struct x70_image_plane *source)
{
    struct x70_registration_stack_request r = {0};
    unsigned int slots[2], width, height, mask;
    struct x70_image_plane *packed, *output;
    int status, release;
    if (!reference || !source || !average || FM_BurstStack_registrationRetained()) return -16;
    if (!workspace) return -12;
    status = x70_image_average_borrow(average, 2, slots);
    if (status) return status;
    mask = (1u << slots[0]) | (1u << slots[1]);
    packed = x70_image_average_buffer(average, slots[0]);
    output = x70_image_average_buffer(average, slots[1]);
    status = x70_record_image_transfer(stage, source, source, packed, 1);
    if (status) goto released;
    width = packed->row_bytes / 2; height = packed->rows;
    if (width < 512 || height < 512) { status = -34; goto released; }
    if (!++generation) ++generation;
    r.generation = generation; r.reference = raster(reference); r.frame = raster(packed); r.output = raster(output);
    /* Keep the photographed native tuning, with the distributed 16x16 grid.
     * Physical qualification of larger detector windows is still pending. */
    r.detection = (struct x70_registration_detection_options){
        .columns = 16, .rows = 16, .origin_x = 64, .origin_y = 64,
        .window_width = 144, .window_height = 108,
        .step_x = (width - 128 - 144) / 15, .step_y = (height - 128 - 108) / 15,
        .selection = 2, .flags = 2, .gain_x = 64, .gain_y = 64,
        .thresholds = {1, 8, 14}, .metric = {256, 20}};
    r.matching = (struct x70_registration_matching_options){
        .selection = 2, .flags = 2, .gain_x = 64, .gain_y = 64, .thresholds = {1, 8, 14},
        .controls = {4, 0, 0, 5, 5, 5, 5, 5, 32, 0, 32, 16, 8, 10, 160, 5070}};
    r.first = (struct x70_registration_reduction_options){
        .limit = 64, .flags = 1, .weights = {56, 32, 4}, .coefficients = {64, 54, 32, 10}};
    r.later = (struct x70_registration_reduction_options){.coefficients = {64, 54, 32, 10}};
    x70_registration_affine_stock_options(&r.affine);
    r.policy = (struct x70_registration_stack_policy){32, 24, 85, 6, 50, 64};
    r.workspace = workspace; r.wait = wait; waits = 0;
    status = x70_registration_stack_align(&r, &FM_BurstStack_registration);
    if (FM_BurstStack_registrationRetained()) return status ? status : -5;
    if (status == X70_REGISTRATION_REJECTED) ++FM_BurstStack_registrationRejected;
    if (status) goto released;
    status = border(stage, reference, output, r.policy.border);
    if (status) goto released;
    status = x70_image_average_release(average, 1u << slots[0]);
    if (status) return status;
    return x70_image_average_append_prepared(average, slots[1]);
released:
    release = x70_image_average_release(average, mask);
    return release ? release : status;
}
