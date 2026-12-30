#ifndef X70_IMAGE_REGISTRATION_H
#define X70_IMAGE_REGISTRATION_H

/* X70 1.10 FFF420 request ABI. These types describe stock register inputs;
 * the detector/matcher numerical laws still require physical qualification.
 * All bus addresses are canonical DRAM addresses, not CPU aliases. The caller
 * owns coherent, immutable submitted planes and eight-byte point records until a
 * successful poll/cancel acknowledges release. */
enum { X70_REGISTRATION_LEVELS = 7, X70_REGISTRATION_MAX_POINTS = 512 };
enum { X70_REGISTRATION_PACKED_YYCBCR = 1u<<20, X70_REGISTRATION_REDUCED_LUMA = 1u<<17 };
enum { X70_REGISTRATION_MATCH_BORDER_MARGIN_INDEX = 10 };
enum x70_registration_status {
    X70_REGISTRATION_OK = 0, X70_REGISTRATION_PENDING = 1,
    X70_REGISTRATION_INVALID = -22, X70_REGISTRATION_BUSY = -16,
    X70_REGISTRATION_OWNER = -1, X70_REGISTRATION_IO = -5,
    X70_REGISTRATION_REJECTED = -61
};
struct x70_registration_buffer { unsigned int address, bytes; };
struct x70_registration_plane {
    /* Isolated tightly packed U16 fixture used by the request/submission API. */
    struct x70_registration_buffer storage;
    unsigned int width, height;
};
/* Native descriptor preparation is separate from the isolated U16 fixture ABI.
 * row_bytes and pitch are bytes; rows is a count. The caller owns each whole
 * allocation, including the shared scratch holding both reduced pyramids. */
struct x70_registration_raster {
    struct x70_registration_buffer storage;
    unsigned int pitch, row_bytes, rows, mode, flags;
};
struct x70_registration_pyramid_request {
    struct x70_registration_raster reference, frame;
    struct x70_registration_buffer reduced;
    unsigned int reduced_mode, reduced_flags, levels;
};
/* Exact 28-byte stock record. length is stock metadata, not an allocation
 * capacity: a view can start partway through a shared row. Retain the request's
 * owning allocations; bounds are checked using active row extents. */
struct x70_registration_image_description {
    unsigned int mode, address, length, pitch, row_bytes, rows, flags;
};
struct x70_registration_pyramid_layout {
    unsigned int levels;
    struct x70_registration_image_description reference[7], frame[7];
};
/* Original stock descriptor builder, no image reads/writes or DMA. Reduced
 * records preserve stock shared pitch and rounding. This does not establish
 * the conversion filter or pixel-center coordinate map. On refusal, output
 * is unchanged. Input/output records must not overlap. */
int x70_registration_prepare_pyramid_layout(const struct x70_registration_pyramid_request *,
    struct x70_registration_pyramid_layout *);
struct x70_registration_detection_options {
    unsigned int columns, rows, origin_x, origin_y;
    unsigned int window_width, window_height, step_x, step_y;
    unsigned int selection, flags, gain_x, gain_y, division;
    unsigned int thresholds[3], metric[2];
};
struct x70_registration_matching_options {
    unsigned int selection, flags, gain_x, gain_y;
    unsigned int thresholds[3];
    /* Stock 0x471c..0x472e settings, expanded to 16 words. Word zero is
     * the highest supplied pyramid level (0..6); names of the remaining
     * hardware controls are deliberately left provisional. Word 10 is the
     * measured full-image border exclusion in pixels (FFF42090 low nine bits).
     * Coarse-level patch support imposes additional exclusions. */
    unsigned int controls[16];
};
struct x70_registration_detect_request {
    unsigned int generation;
    struct x70_registration_plane source;
    struct x70_registration_buffer output;
    struct x70_registration_detection_options options;
};
struct x70_registration_match_request {
    unsigned int generation, count;
    struct x70_registration_plane reference[7], frame[7];
    struct x70_registration_buffer points, output;
    struct x70_registration_matching_options options;
};
/* Stock mode-2 packed capture raster with shared-pitch reduced luma views.
 * Pixel preparation remains caller-owned. Full views use flags 0x100000;
 * reduced views use flags 0x20000. mode is stock descriptor metadata. */
struct x70_registration_native_detect_request {
    unsigned int generation;
    struct x70_registration_raster source;
    struct x70_registration_buffer output;
    struct x70_registration_detection_options options;
};
struct x70_registration_native_match_request {
    unsigned int generation,count;
    struct x70_registration_pyramid_request images;
    struct x70_registration_buffer points,output;
    struct x70_registration_matching_options options;
};
/* One native FFF430 half-size reduction. Source may be packed YYCbCr or L8;
 * output is L8. Row bytes describe the prepared active read/write view, while
 * allocations retain ownership of padding and shared-pitch banks. No implicit
 * border preparation or source writes occur. */
struct x70_registration_reduction_options {
    unsigned int option,limit,flags,weights[3],coefficients[4];
};
struct x70_registration_reduction_request {
    unsigned int generation;
    struct x70_registration_image_description source,output;
    struct x70_registration_buffer source_allocation,output_allocation;
    struct x70_registration_reduction_options options;
};
struct x70_registration_reduction_packet { unsigned int words[23]; };
/* Programmed synchronously; the stock driver retains neither packet pointer.
 * Explicit trailing pattern words are zero, matching the cleared stock bank. */
struct x70_registration_detect_packet { unsigned int words[39]; };
struct x70_registration_match_packet { unsigned int words[59]; };
struct x70_registration_stock_command {
    unsigned int operation, input_mode, input, width, height, pitch;
    unsigned int output_mode, output, output_width, output_height, output_pitch;
    unsigned int reserved_2c, count, reserved_34;
    void (*completed)(void);
};
struct x70_registration_report {
    unsigned int generation, operation, count, completed, active, owner_core, callback_core;
    int prepare_status, release_status;
};
int x70_registration_prepare_detection(const struct x70_registration_detect_request *,
    struct x70_registration_detect_packet *);
int x70_registration_prepare_matching(const struct x70_registration_match_request *,
    struct x70_registration_match_packet *);
int x70_registration_start_detection(const struct x70_registration_detect_request *);
int x70_registration_start_matching(const struct x70_registration_match_request *);
int x70_registration_prepare_native_detection(const struct x70_registration_native_detect_request *,
    struct x70_registration_detect_packet *);
int x70_registration_prepare_native_matching(const struct x70_registration_native_match_request *,
    struct x70_registration_match_packet *);
int x70_registration_start_native_detection(const struct x70_registration_native_detect_request *);
int x70_registration_start_native_matching(const struct x70_registration_native_match_request *);
/* Poll/cancel must run on the initiating task and core. A nonzero return
 * retains every lease. Cancellation can run before completion. */
int x70_registration_poll(unsigned int generation);
int x70_registration_cancel(unsigned int generation);
void x70_registration_report(struct x70_registration_report *);
int x70_registration_prepare_reduction(const struct x70_registration_reduction_request *,
    struct x70_registration_reduction_packet *);
int x70_registration_start_reduction(const struct x70_registration_reduction_request *);
int x70_registration_poll_reduction(unsigned int generation);
int x70_registration_cancel_reduction(unsigned int generation);
void x70_registration_report_reduction(struct x70_registration_report *);

/* Generate one bank of the checked native layout, extending only its owned
 * reduced-row padding and rounded final row. The full source is immutable.
 * The request/layout records are copied; image allocations stay caller-owned.
 * Same generation and initiating task/core are required through completion. */
struct x70_registration_pyramid_generation {
    unsigned int generation,bank;
    struct x70_registration_pyramid_request images;
    struct x70_registration_reduction_options first,later;
};
int x70_registration_start_pyramid(const struct x70_registration_pyramid_generation *);
int x70_registration_poll_pyramid(unsigned int generation);
int x70_registration_cancel_pyramid(unsigned int generation);
void x70_registration_report_pyramid(struct x70_registration_report *);

/* Original CPU affine fitter used after FFF420 matching. Compact coordinates
 * are x in high16, y in low16, in eighth-pixel units; x=0xffff is invalid.
 * Raw eight-byte hardware records must first be compacted, preserving order.
 * The original solver rounds observations to whole pixels internally. */
enum { X70_REGISTRATION_AFFINE_WORKSPACE_BYTES = 0x6c00 };
struct x70_registration_affine_options {
    unsigned char rows, columns;
    unsigned short minimum_pairs;
    unsigned char selected_rows, selected_columns, stationary_distance_q3, stationary_percent;
    unsigned int neighborhood_enabled;
    unsigned char neighborhood_radius, reserved_0d;
    unsigned short neighborhood_distance_q3;
    unsigned char neighborhood_percent, reserved_11;
    unsigned short neighborhood_minimum;
    unsigned char neighborhood_retained_percent, reserved_15[3];
    unsigned int consensus_enabled;
    unsigned char consensus_distance_px, consensus_minimum, consensus_retained_percent, refinements;
    unsigned char refinement_distance_px, refinement_minimum, refinement_retained_percent, determinant_floor;
    unsigned int validation_enabled;
    unsigned char validation_flag_bit, validation_close_px, validation_broad_px;
    unsigned char validation_close_percent, validation_broad_percent, reserved_2d[3];
};
struct x70_registration_affine_request {
    struct x70_registration_buffer reference, frame, workspace;
    struct x70_registration_affine_options options;
};
struct x70_registration_affine_result {
    int status, stock_status;
    /* Maps reference/output coordinates to frame/input sampling coordinates. */
    int matrix[6]; /* Q16: xx, xy, yx, yy, tx, ty. Zero on numerical rejection. */
};
/* Exact recorded 16x16 stock policy, reserved bytes zero. This is an explicit
 * starting policy, not calibrated Software ND or focus-stack acceptance. */
void x70_registration_affine_stock_options(struct x70_registration_affine_options *);
/* Original stock record compaction. Retains raw records for further matching.
 * shift scales both Q3 coordinates by 2^shift to the full-image plane. It does
 * not add precision. Refuses coordinate overflow and overlapping storage. */
int x70_registration_compact_points(const struct x70_registration_buffer *raw,
    const struct x70_registration_buffer *compact, unsigned int count, unsigned int shift);
/* Synchronous: no engine ownership or retained pointers. Workspace is mutable
 * caller scratch. Points must already use the common full-image coordinate
 * plane; stock origin arguments are deliberately zero. No fallback fitter. */
int x70_registration_fit_affine(const struct x70_registration_affine_request *,
    struct x70_registration_affine_result *);
/* Build the original 14-word FFF470 retouch decomposition. This does not invert
 * the sampling direction and does not start DMA. Supply the result only after
 * application residual/coverage gates; output must not alias the result. */
int x70_registration_affine_to_retouch(const struct x70_registration_affine_result *,int words[14]);
/* Stock FFF470 affine sampling. The accepted matrix maps output to source.
 * Packed source/output allocations are disjoint and retained until release.
 * The operation does not prepare source borders or certify stack support.
 * Applications retain their own valid-region and rejection policy. */
struct x70_registration_warp_request {
    unsigned int generation,burst;
    struct x70_registration_raster source,output;
    struct x70_registration_affine_result fit;
};
struct x70_registration_warp_packet { unsigned int words[15];int transform[14]; };
/* Pure preparation leaves pointer/callback slots zero. Submission supplies
 * addresses in its retained private configuration, never a caller's stack. */
int x70_registration_prepare_warp(const struct x70_registration_warp_request *,
    struct x70_registration_warp_packet *);
int x70_registration_start_warp(const struct x70_registration_warp_request *);
int x70_registration_poll_warp(unsigned int generation);
int x70_registration_cancel_warp(unsigned int generation);
void x70_registration_report_warp(struct x70_registration_report *);

#endif
