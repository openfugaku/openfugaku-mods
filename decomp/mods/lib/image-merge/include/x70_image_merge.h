#ifndef X70_IMAGE_MERGE_H
#define X70_IMAGE_MERGE_H

#include <stdint.h>

#define X70_AVERAGE_LEVELS 5
#define X70_AVERAGE_BUFFERS 6
#define X70_AVERAGE_MAX_FRAMES 16
#define X70_AVERAGE_MAX_LEVELS 9
#define X70_AVERAGE_MAX_BUFFERS 10
#define X70_AVERAGE_CAPACITY_MAX_FRAMES 256

enum x70_image_merge_status {
    X70_IMAGE_MERGE_OK = 0,
    X70_IMAGE_MERGE_INVALID = -22,
    X70_IMAGE_MERGE_BUSY = -16,
    X70_IMAGE_MERGE_FULL = -28,
    X70_IMAGE_MERGE_OVERLAP = -98,
    X70_IMAGE_MERGE_IO = -5
};

/* Canonical bus addresses: a target adapter removes CPU aliases before
 * validation. Capacity includes padding, and must cover pitch * rows. The
 * address is pointer-width: 32 bits on ARM32 and 64 on AArch64, where a bus
 * address is the low window of the pointer value the adapter forms. */
struct x70_image_plane {
    uintptr_t address;
    unsigned int capacity, pitch, row_bytes, rows, format;
};

/* Synchronous task-context transfer. Zero means completion and owner release;
 * a nonzero result poisons this tree. The caller retains every image lease
 * through completion, including on failure. copy uses a only; otherwise
 * average corresponding bytes with the target's qualified 50/50 operation. */
typedef int (*x70_image_transfer)(void *context,
    const struct x70_image_plane *a, const struct x70_image_plane *b,
    const struct x70_image_plane *output, int copy);
/* Weights are unsigned Q8 values whose sum is 256. */
typedef int (*x70_image_weighted_transfer)(void *context,
    const struct x70_image_plane *a, const struct x70_image_plane *b,
    const struct x70_image_plane *output, unsigned int a_weight,
    unsigned int b_weight, int copy);

struct x70_image_average {
    struct x70_image_plane buffers[X70_AVERAGE_BUFFERS];
    struct x70_image_plane partial[X70_AVERAGE_LEVELS], latest;
    unsigned int occupied, frames, target, busy, borrowed;
    int fault;
    x70_image_transfer transfer;
    void *context;
    x70_image_weighted_transfer weighted_transfer;
    /* Appended capacity storage keeps the original fields at their offsets. */
    struct x70_image_plane extra_buffers[X70_AVERAGE_MAX_BUFFERS - X70_AVERAGE_BUFFERS];
    struct x70_image_plane extra_partial[X70_AVERAGE_MAX_LEVELS - X70_AVERAGE_LEVELS];
    unsigned int buffer_count, level_count;
};

int x70_image_plane_valid(const struct x70_image_plane *plane);
int x70_image_planes_overlap(const struct x70_image_plane *a,
    const struct x70_image_plane *b);
int x70_image_planes_match(const struct x70_image_plane *a,
    const struct x70_image_plane *b);

/* Begin on zeroed, idle state. The first plane is borrowed: its native owner
 * must retain it unchanged until the first append completes. All six buffers
 * remain leased until the entire operation has drained. No allocation/free
 * occurs here. Reset state only after the transfer owner has drained. */
int x70_image_average_begin(struct x70_image_average *average,
    const struct x70_image_plane buffers[X70_AVERAGE_BUFFERS],
    const struct x70_image_plane *first, unsigned int frames,
    x70_image_transfer transfer, void *context);
int x70_image_average_begin_weighted(struct x70_image_average *average,
    const struct x70_image_plane buffers[X70_AVERAGE_BUFFERS],
    const struct x70_image_plane *first, unsigned int frames,
    x70_image_weighted_transfer transfer, void *context);
/* Opt in to larger trees with caller-admitted, disjoint plane leases. The
 * minimum count is floor(log2(frames))+1; registration may need more slots. */
int x70_image_average_begin_weighted_capacity(struct x70_image_average *average,
    const struct x70_image_plane *buffers, unsigned int buffer_count,
    const struct x70_image_plane *first, unsigned int frames,
    x70_image_weighted_transfer transfer, void *context);
int x70_image_average_append(struct x70_image_average *average,
    const struct x70_image_plane *source);
/* Registration may borrow otherwise unused tree buffers for source packing,
 * pyramids and warp output. Borrowing never lends an occupied partial. While
 * borrowed, ordinary append/copy/latest are unavailable. Release only after
 * the external engine has drained; errors do not release buffers implicitly.
 * slots receives count distinct buffer indices, or remains unchanged on error.
 * The owning task serializes these calls with its external engine. */
int x70_image_average_borrow(struct x70_image_average *average,
    unsigned int count, unsigned int *slots);
int x70_image_average_release(struct x70_image_average *average, unsigned int mask);
/* Consume the sole remaining borrowed slot as an already prepared source.
 * This avoids copying the warped raster into another full-size allocation.
 * Success returns ownership to the tree; failure retains the borrowed slot. */
int x70_image_average_append_prepared(struct x70_image_average *average, unsigned int slot);
/* Resolve a borrowed slot to its caller-owned raster, including opt-in
 * capacity slots beyond the legacy six-plane view. */
struct x70_image_plane *x70_image_average_buffer(struct x70_image_average *average,
    unsigned int slot);
/* Only a completed power-of-two target is the final equal-weight average.
 * latest during an incomplete prefix is that append's carry, for a native
 * scratch/review image; it is not an average of the entire prefix. */
const struct x70_image_plane *x70_image_average_latest(
    const struct x70_image_average *average);
int x70_image_average_ready(const struct x70_image_average *average);
int x70_image_average_copy(struct x70_image_average *average,
    const struct x70_image_plane *output);
/* Render every inserted frame to a disjoint caller-owned plane without
 * changing the tree. Non-power-of-two prefixes require the weighted transfer
 * entry point; subtree sizes determine Q8 weights. */
int x70_image_average_finalize(struct x70_image_average *average,
    const struct x70_image_plane *output);
#endif
