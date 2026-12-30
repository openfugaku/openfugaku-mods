#include "x70_image_merge.h"

int x70_image_plane_valid(const struct x70_image_plane *plane)
{
    if (!plane || !plane->address || !plane->capacity || !plane->row_bytes ||
        !plane->rows || plane->pitch < plane->row_bytes ||
        plane->pitch > (~0u) / plane->rows ||
        plane->capacity > (uintptr_t)~(uintptr_t)0 - plane->address)
        return 0;
    return plane->pitch * plane->rows <= plane->capacity;
}

int x70_image_planes_match(const struct x70_image_plane *a,
    const struct x70_image_plane *b)
{
    return a && b && a->row_bytes == b->row_bytes && a->rows == b->rows &&
        a->format == b->format;
}

int x70_image_planes_overlap(const struct x70_image_plane *a,
    const struct x70_image_plane *b)
{
    /* Invalid extents cannot establish disjoint ownership. */
    if (!x70_image_plane_valid(a) || !x70_image_plane_valid(b)) return 1;
    return a->address < b->address + b->capacity &&
        b->address < a->address + a->capacity;
}

static int begin(struct x70_image_average *average,
    const struct x70_image_plane *buffers, unsigned int buffer_count,
    const struct x70_image_plane *first, unsigned int frames,
    x70_image_transfer transfer, x70_image_weighted_transfer weighted_transfer,
    void *context, unsigned int max_frames)
{
    unsigned int i, j, level_count = 0;
    if (!average || !buffers || (!transfer && !weighted_transfer) || !x70_image_plane_valid(first) ||
        frames < 2 || frames > max_frames || buffer_count > X70_AVERAGE_MAX_BUFFERS ||
        (!weighted_transfer && (frames & (frames - 1))))
        return X70_IMAGE_MERGE_INVALID;
    while ((1u << level_count) <= frames) ++level_count;
    if (buffer_count < level_count) return X70_IMAGE_MERGE_FULL;
    if (average->frames || average->busy || average->borrowed || average->fault)
        return X70_IMAGE_MERGE_BUSY;
    for (i = 0; i < buffer_count; ++i) {
        if (!x70_image_plane_valid(&buffers[i]) || !x70_image_planes_match(first, &buffers[i]))
            return X70_IMAGE_MERGE_INVALID;
        if (x70_image_planes_overlap(first, &buffers[i])) return X70_IMAGE_MERGE_OVERLAP;
        for (j = 0; j < i; ++j)
            if (x70_image_planes_overlap(&buffers[i], &buffers[j])) return X70_IMAGE_MERGE_OVERLAP;
    }
    for (i = 0; i < buffer_count; ++i) {
        if (i < X70_AVERAGE_BUFFERS) average->buffers[i] = buffers[i];
        else average->extra_buffers[i - X70_AVERAGE_BUFFERS] = buffers[i];
    }
    average->partial[0] = *first;
    average->latest = *first;
    average->occupied = 1;
    average->frames = 1;
    average->target = frames;
    average->transfer = transfer;
    average->weighted_transfer = weighted_transfer;
    average->buffer_count = buffer_count;
    average->level_count = level_count;
    average->context = context;
    return X70_IMAGE_MERGE_OK;
}

int x70_image_average_begin(struct x70_image_average *average,
    const struct x70_image_plane buffers[X70_AVERAGE_BUFFERS],
    const struct x70_image_plane *first, unsigned int frames,
    x70_image_transfer transfer, void *context)
{
    return begin(average, buffers, X70_AVERAGE_BUFFERS, first, frames, transfer, 0, context,
        X70_AVERAGE_MAX_FRAMES);
}

int x70_image_average_begin_weighted(struct x70_image_average *average,
    const struct x70_image_plane buffers[X70_AVERAGE_BUFFERS],
    const struct x70_image_plane *first, unsigned int frames,
    x70_image_weighted_transfer transfer, void *context)
{
    return begin(average, buffers, X70_AVERAGE_BUFFERS, first, frames, 0, transfer, context,
        X70_AVERAGE_MAX_FRAMES);
}

int x70_image_average_begin_weighted_capacity(struct x70_image_average *average,
    const struct x70_image_plane *buffers, unsigned int buffer_count,
    const struct x70_image_plane *first, unsigned int frames,
    x70_image_weighted_transfer transfer, void *context)
{
    return begin(average, buffers, buffer_count, first, frames, 0, transfer, context,
        X70_AVERAGE_CAPACITY_MAX_FRAMES);
}

static struct x70_image_plane *partial_at(struct x70_image_average *average, unsigned int level)
{
    return level < X70_AVERAGE_LEVELS ? &average->partial[level] :
        &average->extra_partial[level - X70_AVERAGE_LEVELS];
}

static const struct x70_image_plane *partial_at_const(const struct x70_image_average *average,
    unsigned int level)
{
    return level < X70_AVERAGE_LEVELS ? &average->partial[level] :
        &average->extra_partial[level - X70_AVERAGE_LEVELS];
}

static struct x70_image_plane *buffer_at(struct x70_image_average *average, unsigned int slot)
{
    return slot < X70_AVERAGE_BUFFERS ? &average->buffers[slot] :
        &average->extra_buffers[slot - X70_AVERAGE_BUFFERS];
}

static const struct x70_image_plane *buffer_at_const(const struct x70_image_average *average,
    unsigned int slot)
{
    return slot < X70_AVERAGE_BUFFERS ? &average->buffers[slot] :
        &average->extra_buffers[slot - X70_AVERAGE_BUFFERS];
}

struct x70_image_plane *x70_image_average_buffer(struct x70_image_average *average,
    unsigned int slot)
{
    if (!average || !average->frames || slot >= average->buffer_count) return 0;
    return buffer_at(average, slot);
}

static int transfer(struct x70_image_average *average,
    const struct x70_image_plane *a, const struct x70_image_plane *b,
    const struct x70_image_plane *output, unsigned int a_weight,
    unsigned int b_weight, int copy)
{
    if (average->weighted_transfer)
        return average->weighted_transfer(average->context, a, b, output,
            a_weight, b_weight, copy);
    return average->transfer(average->context, a, b, output, copy);
}

static int available_buffer(const struct x70_image_average *average,
    const struct x70_image_plane *carry)
{
    unsigned int slot, level;
    for (slot = 0; slot < average->buffer_count; ++slot) {
        if (average->borrowed & (1u << slot)) continue;
        if (x70_image_planes_overlap(carry, buffer_at_const(average, slot))) continue;
        for (level = 0; level < average->level_count; ++level)
            if ((average->occupied & (1u << level)) &&
                x70_image_planes_overlap(partial_at_const(average, level), buffer_at_const(average, slot))) break;
        if (level == average->level_count) return (int)slot;
    }
    return X70_IMAGE_MERGE_FULL;
}

int x70_image_average_borrow(struct x70_image_average *average,
    unsigned int count, unsigned int *slots)
{
    unsigned int mask = 0, chosen[X70_AVERAGE_MAX_BUFFERS], i;
    int slot;
    if (!average || !average->frames || !slots || !count || count > average->buffer_count)
        return X70_IMAGE_MERGE_INVALID;
    if (average->busy || average->borrowed) return X70_IMAGE_MERGE_BUSY;
    if (average->fault) return average->fault;
    if (average->frames >= average->target) return X70_IMAGE_MERGE_FULL;
    for (i = 0; i < count; ++i) {
        slot = available_buffer(average, &average->latest);
        if (slot < 0) {
            average->borrowed = 0;
            return slot;
        }
        chosen[i] = (unsigned int)slot;
        mask |= 1u << slot;
        average->borrowed = mask;
    }
    for (i = 0; i < count; ++i) slots[i] = chosen[i];
    return X70_IMAGE_MERGE_OK;
}

int x70_image_average_release(struct x70_image_average *average, unsigned int mask)
{
    if (!average || !mask || (mask & ~average->borrowed)) return X70_IMAGE_MERGE_INVALID;
    if (average->busy) return X70_IMAGE_MERGE_BUSY;
    average->borrowed &= ~mask;
    return X70_IMAGE_MERGE_OK;
}

static int append(struct x70_image_average *average,
    const struct x70_image_plane *source, int prepared)
{
    struct x70_image_plane carry, output;
    unsigned int level;
    int slot, status, owned = 0;
    if (!average || !average->frames || (!average->transfer && !average->weighted_transfer)) return X70_IMAGE_MERGE_INVALID;
    if (average->busy || (!prepared && average->borrowed)) return X70_IMAGE_MERGE_BUSY;
    if (average->fault) return average->fault;
    if (average->frames >= average->target) return X70_IMAGE_MERGE_FULL;
    if (!x70_image_plane_valid(source) || !x70_image_planes_match(source, &average->latest))
        return X70_IMAGE_MERGE_INVALID;
    for (level = 0; level < average->buffer_count; ++level)
        if (!prepared && x70_image_planes_overlap(source, buffer_at_const(average, level))) return X70_IMAGE_MERGE_OVERLAP;
    for (level = 0; level < average->level_count; ++level)
        if ((average->occupied & (1u << level)) &&
            x70_image_planes_overlap(source, partial_at_const(average, level))) return X70_IMAGE_MERGE_OVERLAP;
    average->busy = 1;
    owned = prepared;
    carry = *source;
    for (level = 0; level < average->level_count; ++level) {
        if (!(average->occupied & (1u << level)) && owned) break;
        slot = available_buffer(average, &carry);
        if (slot < 0) { status = slot; goto failed; }
        output = *buffer_at(average, (unsigned int)slot);
        if (!(average->occupied & (1u << level))) {
            status = transfer(average, &carry, &carry, &output, 256, 0, 1);
            if (status) goto failed;
            carry = output;
            break;
        }
        status = transfer(average, partial_at_const(average, level), &carry, &output, 128, 128, 0);
        if (status) goto failed;
        average->occupied &= ~(1u << level);
        carry = output;
        owned = 1;
    }
    if (level == average->level_count) { status = X70_IMAGE_MERGE_FULL; goto failed; }
    *partial_at(average, level) = carry;
    average->occupied |= 1u << level;
    average->latest = carry;
    ++average->frames;
    if (prepared) average->borrowed = 0;
    average->busy = 0;
    return X70_IMAGE_MERGE_OK;
failed:
    average->fault = status < 0 ? status : X70_IMAGE_MERGE_IO;
    average->busy = 0;
    return average->fault;
}

int x70_image_average_append(struct x70_image_average *average,
    const struct x70_image_plane *source)
{
    return append(average, source, 0);
}

int x70_image_average_append_prepared(struct x70_image_average *average, unsigned int slot)
{
    if (!average || slot >= average->buffer_count || average->borrowed != (1u << slot))
        return X70_IMAGE_MERGE_INVALID;
    return append(average, buffer_at_const(average, slot), 1);
}

const struct x70_image_plane *x70_image_average_latest(const struct x70_image_average *average)
{
    return average && average->frames && !average->busy && !average->borrowed && !average->fault ? &average->latest : 0;
}

int x70_image_average_ready(const struct x70_image_average *average)
{
    return x70_image_average_latest(average) && average->frames == average->target &&
        !(average->frames & (average->frames - 1));
}

int x70_image_average_copy(struct x70_image_average *average, const struct x70_image_plane *output)
{
    unsigned int level;
    int status;
    if (!average || !average->frames || (!average->transfer && !average->weighted_transfer)) return X70_IMAGE_MERGE_INVALID;
    if (average->busy || average->borrowed) return X70_IMAGE_MERGE_BUSY;
    if (average->fault) return average->fault;
    if (!x70_image_plane_valid(output) || !x70_image_planes_match(output, &average->latest))
        return X70_IMAGE_MERGE_INVALID;
    for (level = 0; level < average->buffer_count; ++level)
        if (x70_image_planes_overlap(output, buffer_at_const(average, level))) return X70_IMAGE_MERGE_OVERLAP;
    for (level = 0; level < average->level_count; ++level)
        if ((average->occupied & (1u << level)) &&
            x70_image_planes_overlap(output, partial_at_const(average, level))) return X70_IMAGE_MERGE_OVERLAP;
    average->busy = 1;
    status = transfer(average, &average->latest, &average->latest, output, 256, 0, 1);
    if (status) average->fault = status < 0 ? status : X70_IMAGE_MERGE_IO;
    average->busy = 0;
    return average->fault;
}

static int finalize_buffer(const struct x70_image_average *average,
    const struct x70_image_plane *avoid)
{
    unsigned int slot, level;
    for (slot = 0; slot < average->buffer_count; ++slot) {
        if (average->borrowed & (1u << slot) || x70_image_planes_overlap(avoid, buffer_at_const(average, slot))) continue;
        for (level = 0; level < average->level_count; ++level)
            if ((average->occupied & (1u << level)) &&
                x70_image_planes_overlap(buffer_at_const(average, slot), partial_at_const(average, level))) break;
        if (level == average->level_count) return (int)slot;
    }
    return X70_IMAGE_MERGE_FULL;
}

int x70_image_average_finalize(struct x70_image_average *average,
    const struct x70_image_plane *output)
{
    struct x70_image_plane accumulator, next;
    unsigned int level, buffer_index, accumulated = 0, size, a_weight;
    int accumulator_is_output = 0;
    int slot, status;
    if (!average || !average->frames || (!average->transfer && !average->weighted_transfer))
        return X70_IMAGE_MERGE_INVALID;
    if (average->busy || average->borrowed) return X70_IMAGE_MERGE_BUSY;
    if (average->fault) return average->fault;
    if (!x70_image_plane_valid(output) || !x70_image_planes_match(output, &average->latest))
        return X70_IMAGE_MERGE_INVALID;
    for (buffer_index = 0; buffer_index < average->buffer_count; ++buffer_index)
        if (x70_image_planes_overlap(output, buffer_at_const(average, buffer_index))) return X70_IMAGE_MERGE_OVERLAP;
    for (level = 0; level < average->level_count; ++level)
        if ((average->occupied & (1u << level)) &&
            x70_image_planes_overlap(output, partial_at_const(average, level))) return X70_IMAGE_MERGE_OVERLAP;
    if (!average->weighted_transfer && (average->frames & (average->frames - 1)))
        return X70_IMAGE_MERGE_INVALID;

    average->busy = 1;
    for (level = 0; level < average->level_count; ++level) {
        if (!(average->occupied & (1u << level))) continue;
        size = 1u << level;
        if (!accumulated) {
            accumulator = *partial_at_const(average, level);
            accumulated = size;
            continue;
        }
        if (accumulator_is_output) {
            slot = finalize_buffer(average, &accumulator);
            if (slot < 0) { status = slot; goto finalize_failed; }
            next = *buffer_at(average, (unsigned int)slot);
        } else {
            next = *output;
        }
        a_weight = (size * 256u + (accumulated + size) / 2u) / (accumulated + size);
        status = transfer(average, partial_at_const(average, level), &accumulator, &next,
            a_weight, 256u - a_weight, 0);
        if (status) goto finalize_failed;
        accumulator = next;
        accumulator_is_output = !accumulator_is_output;
        accumulated += size;
    }
    if (!accumulated || accumulated != average->frames) { status = X70_IMAGE_MERGE_INVALID; goto finalize_failed; }
    if (!accumulator_is_output) {
        status = transfer(average, &accumulator, &accumulator, output, 256, 0, 1);
        if (status) goto finalize_failed;
    }
    average->busy = 0;
    return X70_IMAGE_MERGE_OK;
finalize_failed:
    average->fault = status < 0 ? status : X70_IMAGE_MERGE_IO;
    average->busy = 0;
    return average->fault;
}
