#include "x70mod.h"
#include "x70_record_frame_sink.h"
#include "x70_record_frame_average.h"
#include "x70_record_memory.h"
#include "x70_record_plane_pool.h"
#include "x70_lifetime.h"
#include "capture/reccont/record_image_options.h"
#include "capture/reccont/record_object_notify.h"

#define STACK_RASTER_COUNT 5
#define STACK_SLICES_PER_RASTER 13
#define STACK_LEASE_COUNT (STACK_RASTER_COUNT * STACK_SLICES_PER_RASTER)
#define STACK_GROUP 34
#define STACK_ROW_BYTES 9792u
#define STACK_ROWS 3264u
#define STACK_PITCH 9792u
#define STACK_RASTER_BYTES (STACK_PITCH * STACK_ROWS)

X70_SHARED int sink_decision, sink_reenter, sink_end_inside;
X70_SHARED unsigned int sink_calls, sink_arguments[7];
X70_SHARED unsigned int sink_events[64][12];
X70_SHARED unsigned int sink_callback_events[16][3], sink_callback_count;
X70_SHARED struct record_operation_callback sink_original_callback;
X70_SHARED unsigned int sink_operation_calls, sink_operation_events[2][3];
static struct x70_record_frame_sink sink;
static X70_SHARED struct x70_record_memory stack_leases[STACK_LEASE_COUNT];
static X70_SHARED struct x70_record_frame_average stack_average;
static X70_SHARED struct x70_image_plane stack_planes[STACK_RASTER_COUNT];
static X70_SHARED unsigned int stack_lease_count, stack_handle_count, stack_target, stack_descriptors_ready;
static X70_SHARED int stack_status;
static X70_SHARED int stack_hold;
static X70_SHARED struct x70_record_plane_pool stack_pool;
static X70_SHARED struct x70_image_plane stack_pool_planes[11];
static X70_SHARED struct x70_image_plane *stack_audit;
static X70_SHARED unsigned int stack_uses_pool;

__attribute__((section(".text.x70mod_runtime")))
void sink_fixture_operation(struct record_operation_callback *request, int mode, int status)
{
    unsigned int i=sink_operation_calls++;
    if(i<2) {
        sink_operation_events[i][0]=(unsigned int)request;
        sink_operation_events[i][1]=(unsigned int)mode;
        sink_operation_events[i][2]=(unsigned int)status;
    }
}

static int stack_retained(void *unused)
{
    (void)unused;
    return stack_average.active || stack_lease_count || stack_pool.lease_count ? X70_LIFETIME_BUSY : 0;
}

static int consume(void *context, const struct x70_record_frame_event *event)
{
    sink_calls++;
    sink_arguments[0] = (unsigned int)context;
    sink_arguments[1] = (unsigned int)event->stage;
    sink_arguments[2] = (unsigned int)event->image;
    sink_arguments[3] = event->mode;
    sink_arguments[4] = event->source;
    sink_arguments[5] = event->direct;
    sink_arguments[6] = event->image->address;
    if (sink_calls <= 64) {
        unsigned int i;
        for (i = 0; i < 7; ++i) sink_events[sink_calls-1][i] = sink_arguments[i];
        sink_events[sink_calls-1][7] = event->image->width;
        sink_events[sink_calls-1][8] = event->image->height;
        sink_events[sink_calls-1][9] = event->image->flags;
        sink_events[sink_calls-1][10] = event->sequence;
        sink_events[sink_calls-1][11] = event->kind;
    }
    if (sink_reenter) sink_end_inside = x70_record_frame_sink_end(&sink);
    return sink_decision;
}

static void sink_forwarded_callback(struct record_operation_callback *request, int mode, int argument)
{
    unsigned int slot = sink_callback_count++;
    if (slot < 16) {
        sink_callback_events[slot][0] = (unsigned int)request;
        sink_callback_events[slot][1] = (unsigned int)mode;
        sink_callback_events[slot][2] = (unsigned int)argument;
    }
    if (sink_reenter) sink_end_inside = x70_record_frame_sink_end(&sink);
}
X70_SHARED static struct x70_record_frame_sink sink = {consume, (void *)0x1234};

static int stack_finish(void *context, const struct x70_record_frame_event *event)
{
    struct x70_image_plane source;
    int status;
    (void)context;
    status = stack_uses_pool ? x70_record_plane_pool_check(&stack_pool) :
        x70_record_memory_check_many(stack_leases, stack_handle_count);
    if (status) return stack_status = status;
    /* Keep using the fixture's existing event recorder for the developed stream. */
    consume((void *)0x1234, event);
    if (event->sequence != stack_target) return 0;
    status = x70_record_image_plane(event->image, &source);
    if (status) return stack_status = status;
    /* Preserve the closing input before the averaging tree finalizes into it. */
    status = x70_record_image_transfer(event->stage, &source, &source, stack_audit, 1);
    if (status) return stack_status = status;
    return 1;
}

static int stack_release_leases(void)
{
    unsigned int i;
    int status;
    stack_descriptors_ready = 0;
    if (stack_pool.lease_count) {
        status = x70_record_plane_pool_release(&stack_pool);
        if (status) return stack_status = status;
    }
    for (i = 0; i < stack_handle_count; ++i) {
        if (!stack_leases[i].code) continue;
        status = x70_record_memory_release(&stack_leases[i]);
        if (status) {
            stack_status = status;
            return status;
        }
        stack_leases[i] = (struct x70_record_memory){0};
        --stack_lease_count;
    }
    stack_handle_count = 0;
    if (stack_hold > 0) { x70_lifetime_release(stack_hold); stack_hold = 0; }
    return 0;
}

static int stack_reserve_planes(void)
{
    const struct x70_record_memory_limits limits = {0x08000000u, 0x20000000u, 0, 0};
    unsigned int plane, slice, first, bytes, total, address;
    int status;
    for (plane = 0; plane < STACK_RASTER_COUNT; ++plane) {
        first = stack_handle_count;
        total = 0;
        for (slice = 0; slice < STACK_SLICES_PER_RASTER; ++slice) {
            status = x70_record_memory_reserve(STACK_GROUP, &limits,
                &stack_leases[stack_handle_count]);
            if (status) {
                stack_status = status == 1 ? -12 : status == 2 ? -95 : status;
                return stack_status;
            }
            ++stack_handle_count;
            ++stack_lease_count;
            if (!slice) address = stack_leases[first].address & 0x3fffffffu;
            else if ((stack_leases[first + slice - 1].address & 0x3fffffffu) +
                    stack_leases[first + slice - 1].bytes !=
                    (stack_leases[first + slice].address & 0x3fffffffu)) {
                stack_status = -98;
                return stack_status;
            }
            bytes = stack_leases[first + slice].bytes;
            if (!bytes || total > (~0u) - bytes) {
                stack_status = -22;
                return stack_status;
            }
            total += bytes;
        }
        status = x70_record_memory_check_many(&stack_leases[first], STACK_SLICES_PER_RASTER);
        if (status) {
            stack_status = status;
            return status;
        }
        if (total < STACK_RASTER_BYTES) {
            stack_status = -22;
            return stack_status;
        }
        stack_planes[plane].address = address;
        stack_planes[plane].capacity = total;
        stack_planes[plane].pitch = STACK_PITCH;
        stack_planes[plane].row_bytes = STACK_ROW_BYTES;
        stack_planes[plane].rows = STACK_ROWS;
        stack_planes[plane].format = 0;
    }
    return 0;
}

__attribute__((section(".text.x70mod_runtime")))
int stack_fixture_begin(unsigned int target)
{
    int status;
    if (target < 2 || target > 4) return -22;
    if (stack_average.active || stack_lease_count || stack_pool.lease_count) return -16;
    stack_status = 0;
    stack_descriptors_ready = 0;
    stack_target = target;
    stack_uses_pool = 0;
    stack_audit = &stack_planes[4];
    stack_hold = x70_lifetime_hold(stack_retained, 0);
    if (stack_hold < 0) return stack_hold;
    status = stack_reserve_planes();
    if (status) {
        stack_release_leases();
        return stack_status ? stack_status : status;
    }
    stack_descriptors_ready = 1;
    status = x70_record_frame_average_begin(&stack_average,
        &stack_planes[0], &stack_planes[1], 3, target, stack_finish, 0, 0);
    if (status) {
        stack_status = status;
        stack_release_leases();
        return stack_status;
    }
    return 0;
}

__attribute__((section(".text.x70mod_runtime")))
int stack_fixture_begin_pool(unsigned int target, unsigned int planes,
    unsigned int packed_budget)
{
    const struct x70_record_memory_limits limits = {0x08000000u, 0x20000000u, 0, 0};
    const unsigned int budget[3] = {packed_budget & 255u,
        (packed_budget >> 8) & 255u, packed_budget >> 16};
    unsigned int i;
    int status;
    if (target < 2 || target > 4 || planes < 6 || planes > 11) return -22;
    if (stack_average.active || stack_lease_count || stack_pool.lease_count) return -16;
    stack_status = 0; stack_target = target; stack_descriptors_ready = 0;
    stack_uses_pool = 1;
    stack_hold = x70_lifetime_hold(stack_retained, 0);
    if (stack_hold < 0) return stack_hold;
    status = x70_record_plane_pool_reserve_budget(&stack_pool, planes, STACK_RASTER_BYTES, &limits, budget);
    if (status) {
        stack_status = status > 0 ? -12 : status;
        stack_release_leases();
        return stack_status;
    }
    for (i = 0; i < planes; ++i) {
        stack_pool_planes[i] = (struct x70_image_plane){stack_pool.planes[i].address,
            stack_pool.planes[i].bytes, STACK_PITCH, STACK_ROW_BYTES, STACK_ROWS, 0};
    }
    stack_audit = &stack_pool_planes[planes-1];
    stack_descriptors_ready = 1;
    status = x70_record_frame_average_begin(&stack_average, &stack_pool_planes[0],
        &stack_pool_planes[1], planes-2, 1u << (planes-3), stack_finish, 0, 0);
    if (status) { stack_status = status; stack_release_leases(); }
    return status;
}

__attribute__((section(".text.x70mod_runtime")))
int stack_fixture_end(void)
{
    int status;
    if (!stack_average.active) return (stack_lease_count || stack_pool.lease_count) ? stack_release_leases() : -22;
    status = x70_record_frame_average_end(&stack_average);
    if (status) {
        stack_status = status;
        return status;
    }
    status = stack_release_leases();
    if (status) return status;
    return stack_status;
}

__attribute__((section(".text.x70mod_runtime")))
int stack_fixture_state(unsigned int selector)
{
    if (selector == 0) return (int)stack_average.received;
    if (selector == 1) return (int)stack_average.accepted;
    if (selector == 2) return (int)stack_average.finalized;
    if (selector == 3) return (int)(stack_lease_count + stack_pool.lease_count);
    if (selector == 4) return stack_status ? stack_status : stack_average.status;
    return -22;
}

__attribute__((section(".text.x70mod_runtime")))
const struct x70_image_plane *stack_fixture_plane(unsigned int selector)
{
    if (!stack_descriptors_ready) return 0;
    if (selector == 0) return &stack_average.reference;
    if (selector == 1) return stack_audit;
    if (selector == 2) return &stack_average.average.latest;
    return 0;
}

__attribute__((section(".text.x70mod_runtime")))
int sink_fixture_begin(void) { return x70_record_frame_sink_begin(&sink); }
__attribute__((section(".text.x70mod_runtime")))
int sink_fixture_end(void) { return x70_record_frame_sink_end(&sink); }
__attribute__((section(".text.x70mod_runtime")))
int sink_fixture_status(void) { return x70_record_frame_sink_status(); }
__attribute__((section(".text.x70mod_runtime")))
unsigned int sink_fixture_pending(void) { return x70_record_frame_sink_pending(); }
__attribute__((section(".text.x70mod_runtime")))
unsigned int sink_fixture_saved(unsigned int selector)
{
    if (selector == 0) return x70_record_frame_sink_saved_sequence();
    if (selector == 1) return x70_record_frame_sink_saved_count();
    return 0;
}
__attribute__((section(".text.x70mod_runtime")))
unsigned int sink_fixture_callback_request(void)
{
    sink_original_callback.operation = 0x7654;
    sink_original_callback.callback = sink_forwarded_callback;
    sink_callback_count = 0;
    return (unsigned int)&sink_original_callback;
}
__attribute__((section(".text.x70mod_runtime")))
unsigned int sink_fixture_callback_state(unsigned int selector)
{
    if (selector == 0) return sink_callback_count;
    if (selector < 49) return sink_callback_events[(selector - 1) / 3][(selector - 1) % 3];
    return 0;
}
__attribute__((section(".text.x70mod_runtime")))
void sink_fixture_dispatch_callback(unsigned int proxy, int mode, int argument)
{
    struct record_operation_callback *request = (struct record_operation_callback *)proxy;
    request->callback(request, mode, argument);
}
__attribute__((section(".text.x70mod_runtime")))
void sink_fixture_configure(int decision, int reenter)
{
    sink_decision = decision;
    sink_reenter = reenter;
}
