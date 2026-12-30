#ifndef IMAGE_REGISTRATION_H
#define IMAGE_REGISTRATION_H
#include <stdint.h>

#define IMAGE_REGISTRATION_MAX_MATCHES 512
#define IMAGE_REGISTRATION_WORKSPACE_BYTES 4096
#define IMAGE_REGISTRATION_MATCH_VALID 1u

enum image_registration_model {
    IMAGE_REGISTRATION_SIMILARITY = 1,
    IMAGE_REGISTRATION_AFFINE = 2
};
enum image_registration_status {
    IMAGE_REGISTRATION_OK = 0,
    IMAGE_REGISTRATION_INVALID_INPUT = 1,
    IMAGE_REGISTRATION_TOO_FEW_MATCHES = 2,
    IMAGE_REGISTRATION_DEGENERATE = 3,
    IMAGE_REGISTRATION_NO_CONSENSUS = 4,
    IMAGE_REGISTRATION_POOR_COVERAGE = 5,
    IMAGE_REGISTRATION_EXCESS_RESIDUAL = 6,
    IMAGE_REGISTRATION_UNSAFE_TRANSFORM = 7,
    IMAGE_REGISTRATION_INSUFFICIENT_STORAGE = 8
};
/* All coordinates are Q16 pixels in one declared image plane. */
struct image_registration_match {
    int32_t reference_x, reference_y, frame_x, frame_y;
    uint32_t flags;
};
struct image_registration_options {
    uint32_t model, hypotheses, seed;
    uint32_t min_inliers, min_inlier_fraction; /* Q16 fraction of eligible matches */
    uint32_t inlier_error;                  /* Q16 pixels */
    uint32_t max_mean_squared_error;        /* Q16 pixels squared */
    uint32_t min_occupied_cells;            /* in a fixed 4 by 4 image grid */
    uint32_t min_span_x, min_span_y;         /* Q16 fractions of image extent */
    uint32_t min_determinant, max_determinant; /* positive Q16 area scale */
    uint32_t max_corner_displacement;       /* Q16 pixels, relative to identity */
};
union image_registration_workspace {
    double alignment;
    unsigned char bytes[IMAGE_REGISTRATION_WORKSPACE_BYTES];
};
struct image_registration_result {
    uint32_t status;
    /* u=xx*x+xy*y+tx, v=yx*x+yy*y+ty; order xx,xy,yx,yy,tx,ty.
     * Reference-to-frame: output-to-input when rendering into the reference.
     * Published only on OK; all six entries are zero on every rejection. */
    int32_t matrix[6];
    uint32_t eligible, inliers, occupied_cells;
    uint32_t mean_squared_error, max_squared_error; /* Q16 pixels squared */
    int32_t min_x, min_y, max_x, max_y;             /* Q16 inlier bounds */
};
/* No allocation, imaging drivers, global state or device ownership. Workspace is
 * exclusive to this synchronous call. Inputs/result/workspace must not overlap.
 * Width/height describe both arrays' coordinate plane, each 2..16384 pixels.
 * Invalid-flag matches are ignored; unknown flags or out-of-plane valid points
 * are rejected. Diagnostic counts may be present on failure, never a matrix. */
int image_registration_fit(const struct image_registration_match *matches,
    uint32_t count, uint32_t width, uint32_t height,
    const struct image_registration_options *options,
    union image_registration_workspace *workspace,
    struct image_registration_result *result);

/* Byte luma only. Both images use the same dimensions and coordinate plane.
 * bytes includes every accessed row, but need not include final-row padding.
 * The caller retains immutable image storage throughout the synchronous call. */
struct image_registration_luma {
    const uint8_t *data;
    uint32_t bytes, width, height, stride;
};
struct image_registration_match_options {
    uint32_t levels;                 /* 1..5, including the original plane */
    uint32_t grid_columns, grid_rows; /* each >=2, product <=512 */
    uint32_t patch_radius;           /* 2..8; square patch side=2*radius+1 */
    uint32_t coarse_search_radius;   /* 2..16 pixels at the coarsest level */
    uint32_t refine_search_radius;   /* 2..4 pixels at subsequent levels */
    uint32_t min_variance;           /* Q16 luma levels squared, both patches */
    uint32_t min_correlation;        /* Q16 squared positive normalized correlation */
    uint32_t min_coarse_correlation; /* Q16, nonfinal levels before subpixel refinement */
    uint32_t peak_margin;            /* Q16 difference from nonneighbor peak */
    uint32_t max_reverse_error;      /* Q16 original-plane pixels */
};
struct image_registration_match_result {
    uint32_t status, candidates, matched;
    uint32_t rejected_texture, rejected_correlation, rejected_ambiguous;
    uint32_t rejected_boundary, rejected_reverse;
    uint32_t evaluations;            /* patch correlation evaluations, both directions */
};
/* Returns exact storage requirements or INVALID_INPUT. Scratch must be aligned
 * to eight bytes. No allocation. Options have no hidden application defaults.
 * Grid centers are inset to allow the complete coarsest search and filter taps;
 * a geometry too small for that grid is invalid. */
int image_registration_match_requirements(uint32_t width, uint32_t height,
    const struct image_registration_match_options *options,
    uint32_t *scratch_bytes, uint32_t *match_count);
/* OK means matching completed, possibly with zero accepted matches. Only VALID
 * slots can be fitted. Every grid slot is initialized on OK; rejected slots
 * retain their reference coordinate and have zero flags/frame coordinates.
 * Insufficient or malformed storage is rejected before any match/scratch write.
 * Inputs, output, scratch and diagnostics must not overlap; the two immutable
 * input rasters may alias. Reverse consistency is checked at the rounded
 * forward endpoint, including its fractional displacement in the closure.
 * Exclude moving subjects by clearing output VALID flags before calling fit;
 * successful local matching alone does not establish static-scene support. */
int image_registration_match_images(const struct image_registration_luma *reference,
    const struct image_registration_luma *frame,
    const struct image_registration_match_options *options,
    void *scratch, uint32_t scratch_bytes,
    struct image_registration_match *matches, uint32_t match_capacity,
    struct image_registration_match_result *result);

/* A renderable mapping carries no fitting diagnostics. Composition/rebasing
 * changes coordinate units and does not create new image evidence. */
struct image_registration_transform {
    uint32_t status;
    int32_t matrix[6]; /* Q16, same order/direction as the fitted matrix */
};
/* Child pixel centers -> parent pixel centers, axis by axis:
 * parent_x=scale_x*child_x+origin_x; analogous for y. All values Q16.
 * Supply the actual resize/crop origin, including pixel-center offsets. */
struct image_registration_plane_map {
    int32_t scale_x, scale_y, origin_x, origin_y;
};
struct image_registration_transform_limits {
    uint32_t width, height;           /* output/reference plane, each 2..16384 */
    uint32_t min_determinant, max_determinant; /* positive Q16 area scale */
    uint32_t max_corner_displacement; /* Q16 source-plane pixels */
    uint32_t max_quantization_error;  /* Q16 source-plane pixels at each corner */
};
/* All failures zero the output matrix and publish a non-OK status. No hidden
 * limits. A fitted result must already be OK with positive determinant.
 * from_fit does not change its plane or quality gates; output must not overlap
 * the fitted result. Compose/rebase support output==input transform(s).
 * Other arguments must not overlap the output. */
int image_registration_transform_from_fit(const struct image_registration_result *fit,
    struct image_registration_transform *output);
/* reference->middle followed by middle->frame: output = second(first(point)).
 * Both mappings must use the same middle plane. Gates check the published
 * result and its Q16 rounding loss over limits.width/height. */
int image_registration_transform_compose(const struct image_registration_transform *first,
    const struct image_registration_transform *second,
    const struct image_registration_transform_limits *limits,
    struct image_registration_transform *output);
/* Convert child-reference->child-frame to parent-reference->parent-frame:
 * frame_map * input * inverse(reference_map). Positive axis scales required.
 * Gates apply in the parent planes; fitting diagnostics remain in child units. */
int image_registration_transform_rebase(const struct image_registration_transform *input,
    const struct image_registration_plane_map *reference_map,
    const struct image_registration_plane_map *frame_map,
    const struct image_registration_transform_limits *limits,
    struct image_registration_transform *output);

struct image_registration_raster {
    uint8_t *data;
    uint32_t bytes, width, height, stride;
};
struct image_registration_warp_result {
    uint32_t status, valid_pixels, invalid_pixels;
};
struct image_registration_rect {
    uint32_t x, y, width, height;
};
/* CPU reference renderer: one bilinear resample of byte luma using the published
 * output-to-input Q16 matrix. Requires an OK transform with positive area
 * scale. Invalid output pixels are zero with validity=0; valid pixels have
 * validity=1, including legitimate black image pixels. No edge replication.
 * Optional source_validity uses nonzero=valid in the source plane. Every tap
 * with nonzero interpolation weight must be valid. Outputs have matching
 * dimensions, independent strides, and may differ in size from the source.
 * Raster ranges cannot overlap each other or either input; preflight checks
 * this before writing. Inputs may alias. Registration/result/descriptor storage
 * must be separate from raster data. Invalid preflight does not touch outputs.
 * OK describes rendering completion, including an entirely invalid output. */
int image_registration_warp_luma(const struct image_registration_luma *source,
    const struct image_registration_luma *source_validity,
    const struct image_registration_transform *registration,
    const struct image_registration_raster *destination,
    const struct image_registration_raster *validity,
    struct image_registration_warp_result *result);
/* Largest axis-aligned all-valid rectangle, including interior validity holes.
 * An all-zero mask returns OK with a zero rectangle. For multiple frames,
 * intersect their validity masks first, then compute the common valid crop.
 * Nonzero bytes mean valid. Ties use the first maximum encountered in row order.
 * Scratch needs eight-byte alignment; mask, rectangle and scratch cannot overlap.
 * scratch_bytes returns zero for invalid width (valid: 2..16384). */
uint32_t image_registration_crop_scratch_bytes(uint32_t width);
int image_registration_valid_crop(const struct image_registration_luma *validity,
    void *scratch, uint32_t scratch_bytes, struct image_registration_rect *rectangle);
#endif
