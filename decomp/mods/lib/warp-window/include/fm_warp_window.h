#ifndef FM_WARP_WINDOW_H
#define FM_WARP_WINDOW_H

/* One axis of a centered crop read through the stock Resize warp. The warp
 * decimates its source by 1 << shift and maps destination d to
 * limit/2 + (d - (D-1)/2) * scale/4096 in decimated units, with
 * limit = ((extent >> shift) - 1) << shift (image_radial_search.c,
 * current_frame_requests.c). */
struct FM_warp_axis {
    unsigned int start, length;      /* crop in stock destination pixels */
    unsigned int destination;        /* stock destination length */
    unsigned int scale;              /* Q12 step; the extent may shorten it */
    unsigned int shift;              /* source decimation */
    unsigned int alignment;          /* extent alignment in source pixels */
    unsigned int source, source_max; /* stock source extent and limit */
};

/* Source extent of the crop window, in source pixels. Without lens
 * correction it is the smallest one covering the linear span; with it, the
 * widest one centered on the crop, since corrected samples leave the linear
 * span. May shorten axis->scale on an axis that cannot grow. */
unsigned int FM_warp_window_extent(struct FM_warp_axis *axis, int corrected);

/* First source pixel of a window of extent pixels centered on the crop. */
unsigned int FM_warp_window_start(const struct FM_warp_axis *axis, unsigned int extent);

/* Source pixels [first, end) on one axis. */
struct FM_warp_span {
    unsigned int first, end;
};

/* The source pixels the warp's linear map samples for the axis's crop
 * (start, length), rounded out to whole pixels and clamped to the source. */
struct FM_warp_span FM_warp_linear_span(const struct FM_warp_axis *axis);

/* Lens correction moves each linear sample p radially about the optical
 * axis c: the warp reads c + G (p - c), where G is the record's gain times
 * a cubic Bezier of its 31 samples over the radius (stock
 * image_project_radial_coordinate). A Bezier stays inside the hull of its
 * control points, so G lies between the smallest and largest gain times
 * sample. The range covers one record or several a source may attach. */
struct FM_warp_correction {
    unsigned int center2[2];        /* twice the optical axis, source pixels */
    unsigned int center_slack;      /* the axis may lie this many pixels either way */
    unsigned int low[2], high[2];   /* G per axis, Q16, rounded out; empty while low > high */
};

void FM_warp_correction_reset(struct FM_warp_correction *correction, unsigned int center2_x,
                              unsigned int center2_y, unsigned int center_slack);
/* Widen G's range by a record's gains (Q12) and samples (Q16). */
void FM_warp_correction_add(struct FM_warp_correction *correction, unsigned int gain_x, unsigned int gain_y,
                            const unsigned int samples[31]);
/* The stock record attached to a Resize packet (struct current_resize_distortion, laid out as
 * ImageRadialResult): mode, gains, coefficients, scales, limits (twice the axis), samples. */
void FM_warp_correction_of_record(struct FM_warp_correction *correction, const unsigned int words[38]);

/* Every source pixel the warp may read for a linear span on axis (0
 * horizontal, 1 vertical), given its correction (NULL for none):
 * - reach: linear source pixels around the span whose corrected positions
 *   the warp interpolates into it (one grid cell of the radial grid);
 * - footprint: the resampling filter's pixels either side of a position.
 * Clamped to [0, extent). Always contains the linear span. */
struct FM_warp_span FM_warp_read_span(struct FM_warp_span linear, unsigned int axis,
                                      const struct FM_warp_correction *correction, unsigned int reach,
                                      unsigned int footprint, unsigned int extent);

/* Source pixels of a source-long axis that a saved picture keeps when stock
 * Resize maps the whole axis to full pixels and saves the centered saved of
 * them (native 16:9 and 1:1). Sets the first one. */
unsigned int FM_warp_saved_span(unsigned int source, unsigned int full, unsigned int saved, unsigned int *start);

#endif
