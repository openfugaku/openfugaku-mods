#ifndef FM_XLUT_H
#define FM_XLUT_H

#include <stddef.h>
#include <stdint.h>

enum {
    FM_XLUT_GRID = 17,
    FM_XLUT_NODES = 17 * 17 * 17,
    FM_XLUT_HEADER_BYTES = 48,
    FM_XLUT_FILE_BYTES = FM_XLUT_HEADER_BYTES + FM_XLUT_NODES * 8,
    FM_XLUT_MAX_LANE = 8176
};

enum FM_Xlut_result {
    FM_XLUT_OK = 0,
    FM_XLUT_ARGUMENT,
    FM_XLUT_SIZE,
    FM_XLUT_HEADER,
    FM_XLUT_CHECKSUM,
    FM_XLUT_NODE
};

/* Caller-owned lookup state, immutable during grading and shareable by row
 * workers. Allocate only while the grade is enabled. No camera state lives here. */
struct FM_Xlut {
    const uint64_t *nodes;
    uint32_t axis[3][256];
    uint16_t linear[256];
    uint8_t clamp[512];
    char title[33];
};

/* Decode an exact XLUT v1 file into aligned caller-owned nodes, with capacity
 * in uint64_t elements. The input may be unaligned. Nodes and input are either
 * disjoint, or nodes points exactly to the aligned input payload at byte 48;
 * that case decodes in place without a second table. The context is separate
 * from both buffers. On failure context->nodes is NULL and node storage is
 * untouched. The validated node storage must stay immutable and alive while
 * the context is used; serialize reinitialization against all row workers.
 * Title copies the 32 header bytes and appends a NUL, without UI formatting. */
enum FM_Xlut_result FM_Xlut_init(struct FM_Xlut *context, uint64_t *nodes,
                                size_t capacity, const void *input, size_t bytes);

/* Grade full-range BT.601 packed Y0 Y1 Cb Cr quads in place. One tetrahedral
 * lookup at rounded mean luma supplies chroma and the local luma slope for
 * both pixels. Row storage may be unaligned. Bytes must be a multiple of four;
 * zero bytes is a successful no-op for an initialized context. Invalid input
 * changes no bytes. Storage must not overlap the context or its nodes. */
enum FM_Xlut_result FM_Xlut_row(const struct FM_Xlut *context, void *row, size_t bytes);

/* Grade active_bytes per row, preserving pitch padding. Buffer_bytes bounds
 * the whole view; the last row need only include its active bytes. All bounds
 * are checked before the first write, including size_t overflow. Zero height
 * is a successful no-op for an initialized context. */
enum FM_Xlut_result FM_Xlut_rows(const struct FM_Xlut *context, void *buffer,
                                size_t buffer_bytes, size_t pitch,
                                size_t active_bytes, size_t height);

#endif
