#include "x70_registration_stack.h"

enum { MATCH_ENGINE = 1, PYRAMID_ENGINE = 2, WARP_ENGINE = 3 };

static struct x70_registration_buffer storage(const void *p, unsigned int bytes)
{
    struct x70_registration_buffer b = {(unsigned int)p & 0x3fffffffu, bytes};
    return b;
}
static int overlaps(struct x70_registration_buffer a, struct x70_registration_buffer b)
{ return a.address < b.address + b.bytes && b.address < a.address + a.bytes; }
static int allocation(struct x70_registration_buffer b)
{ return b.address >= 0x100000 && b.address < 0x20000000 && b.bytes && b.bytes <= 0x20000000 - b.address; }

int x70_registration_stack_drain(struct x70_registration_stack_report *r)
{
    int status;
    if (!r || !r->retained) return X70_REGISTRATION_INVALID;
    if (r->operation == MATCH_ENGINE) status = x70_registration_cancel(r->generation);
    else if (r->operation == PYRAMID_ENGINE) status = x70_registration_cancel_pyramid(r->generation);
    else if (r->operation == WARP_ENGINE) status = x70_registration_cancel_warp(r->generation);
    else return X70_REGISTRATION_INVALID;
    r->cancel_status = status;
    if (!status) r->retained = 0;
    return status;
}

static int finish(const struct x70_registration_stack_request *request,
    struct x70_registration_stack_report *report, int started, unsigned int operation)
{
    int status = started;
    report->operation = operation;
    /* All three start APIs retain on IO after acquisition. Busy, invalid and
     * owner refusals never adopt a competing engine's allocations. */
    report->retained = !started || started == X70_REGISTRATION_IO;
    if (started) {
        if (report->retained) (void)x70_registration_stack_drain(report);
        return started;
    }
    for (;;) {
        if (operation == MATCH_ENGINE) status = x70_registration_poll(request->generation);
        else if (operation == PYRAMID_ENGINE) status = x70_registration_poll_pyramid(request->generation);
        else status = x70_registration_poll_warp(request->generation);
        if (status != X70_REGISTRATION_PENDING) break;
        status = request->wait(request->context);
        if (status < 0) break;
    }
    if (!status) report->retained = 0;
    else (void)x70_registration_stack_drain(report);
    return status;
}

int x70_registration_stack_align(const struct x70_registration_stack_request *r,
    struct x70_registration_stack_report *out)
{
    struct x70_registration_native_detect_request detect;
    struct x70_registration_native_match_request match;
    struct x70_registration_pyramid_generation pyramid;
    struct x70_registration_affine_request affine;
    struct x70_registration_warp_request warp;
    struct x70_registration_buffer owners[6];
    struct x70_registration_stack_workspace *w;
    unsigned int i, j, count, width, height, border;
    int status;
    if (!r || !out || !r->workspace || !r->wait || !r->generation || out->retained)
        return X70_REGISTRATION_INVALID;
    w = r->workspace;
    owners[0] = r->reference.storage; owners[1] = r->frame.storage; owners[2] = r->output.storage;
    owners[3] = storage(w, sizeof(*w)); owners[4] = storage(r, sizeof(*r)); owners[5] = storage(out, sizeof(*out));
    for (i = 0; i < 6; ++i) {
        if (!allocation(owners[i])) return X70_REGISTRATION_INVALID;
        for (j = 0; j < i; ++j) if (overlaps(owners[i], owners[j])) return X70_REGISTRATION_INVALID;
    }
    if ((owners[3].address & 7) || r->reference.row_bytes != r->frame.row_bytes ||
        r->reference.row_bytes != r->output.row_bytes || r->reference.pitch != r->frame.pitch ||
        r->reference.pitch != r->output.pitch || r->reference.rows != r->frame.rows ||
        r->reference.rows != r->output.rows || r->reference.flags != X70_REGISTRATION_PACKED_YYCBCR ||
        r->frame.flags != r->reference.flags || r->output.flags != r->reference.flags)
        return X70_REGISTRATION_INVALID;
    if (!r->detection.rows || r->detection.rows > 64 ||
        !r->detection.columns || r->detection.columns > 64) return X70_REGISTRATION_INVALID;
    count = r->detection.rows * r->detection.columns;
    width = r->reference.row_bytes / 2; height = r->reference.rows; border = r->policy.border;
    if (!count || count > 512 || count != (unsigned int)r->affine.rows * r->affine.columns ||
        border < 8 || (border & 7) || border >= width / 2 || border >= height / 2)
        return X70_REGISTRATION_INVALID;
    *out = (struct x70_registration_stack_report){.generation = r->generation};
    /* Detect every pair: failed/changed references cannot reuse stale points. */
    detect = (struct x70_registration_native_detect_request){r->generation, r->reference,
        storage(w->reference_raw, count * 8), r->detection};
    out->phase = X70_STACK_DETECT;
    pyramid = (struct x70_registration_pyramid_generation){0};
    pyramid.generation = r->generation;
    pyramid.images.reference = r->reference; pyramid.images.frame = r->frame;
    pyramid.images.reduced = r->output.storage;
    pyramid.images.reduced_mode = 1; pyramid.images.reduced_flags = X70_REGISTRATION_REDUCED_LUMA;
    pyramid.images.levels = r->matching.controls[0] + 1;
    if (pyramid.images.levels < 2) pyramid.images.levels = 2;
    pyramid.first = r->first; pyramid.later = r->later;
    match = (struct x70_registration_native_match_request){r->generation, count, pyramid.images,
        storage(w->reference_raw, count * 8), storage(w->frame_raw, count * 8), r->matching};
    {
        struct x70_registration_detect_packet detection_packet;
        struct x70_registration_match_packet matching_packet;
        struct x70_registration_affine_result rejected = {.status = X70_REGISTRATION_REJECTED};
        status = x70_registration_prepare_native_detection(&detect, &detection_packet);
        if (!status) status = x70_registration_prepare_native_matching(&match, &matching_packet);
        if (!status) {
            status = x70_registration_stack_validate(w->reference, w->frame, count,
                width, height, &rejected, &r->policy, &out->quality);
            if (status == X70_REGISTRATION_REJECTED) status = 0;
        }
        if (status) goto failed;
    }
    status = finish(r, out, x70_registration_start_native_detection(&detect), MATCH_ENGINE);
    if (status) goto failed;
    for (i = 0; i < 2; ++i) {
        pyramid.bank = i;
        out->phase = i ? X70_STACK_FRAME_PYRAMID : X70_STACK_REFERENCE_PYRAMID;
        status = finish(r, out, x70_registration_start_pyramid(&pyramid), PYRAMID_ENGINE);
        if (status) goto failed;
    }
    out->phase = X70_STACK_MATCH;
    status = finish(r, out, x70_registration_start_native_matching(&match), MATCH_ENGINE);
    if (status) goto failed;
    out->phase = X70_STACK_FIT;
    affine.reference = storage(w->reference, count * 4); affine.frame = storage(w->frame, count * 4);
    affine.workspace = storage(w->affine, sizeof(w->affine)); affine.options = r->affine;
    status = x70_registration_compact_points(&detect.output, &affine.reference, count, 0);
    if (!status) status = x70_registration_compact_points(&match.output, &affine.frame, count, 0);
    if (!status) status = x70_registration_fit_affine(&affine, &out->fit);
    if (!status) status = x70_registration_stack_validate(w->reference, w->frame, count,
        width, height, &out->fit, &r->policy, &out->quality);
    if (status) goto failed;
    warp = (struct x70_registration_warp_request){r->generation, 32, r->frame, r->output, out->fit};
    /* Output local origin is (border,border) in the full image. The original
     * fit maps output to input, so compose that offset without inversion. */
    warp.fit.matrix[4] += (warp.fit.matrix[0] + warp.fit.matrix[1]) * (int)border;
    warp.fit.matrix[5] += (warp.fit.matrix[2] + warp.fit.matrix[3]) * (int)border;
    warp.output.storage.address += border * warp.output.pitch + border * 2;
    warp.output.storage.bytes -= border * warp.output.pitch + border * 2;
    warp.output.row_bytes -= border * 4; warp.output.rows -= border * 2;
    out->phase = X70_STACK_WARP;
    status = finish(r, out, x70_registration_start_warp(&warp), WARP_ENGINE);
    if (status) goto failed;
    out->phase = X70_STACK_COMPLETE; out->status = 0;
    return 0;
failed:
    out->status = status; out->phase = X70_STACK_FAILED;
    return status;
}
