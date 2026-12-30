/* Hyperfocal distance shared by every camera (lib/hyperfocal, README.md).
 *
 * H = f^2 / (N c) + f for focal length f, F-number N and circle of
 * confusion c. Each camera reads its own optics: fm_hyperfocal_x70.h and
 * fm_hyperfocal_xpp.h. */
#ifndef FM_HYPERFOCAL_H
#define FM_HYPERFOCAL_H

#define FM_HYPERFOCAL_MM_MAXIMUM 65534u

/* ceil(H) in millimeters from the focal length in tenths of a millimeter,
 * 100 * N and c in micrometers. Rounding up keeps the far limit at infinity.
 * Returns 1 and writes *mm, or 0 without writing for unknown inputs or an H
 * beyond FM_HYPERFOCAL_MM_MAXIMUM. */
int FM_hyperfocalMm(unsigned int focal_tenths, unsigned int f_number_100, int coc_um,
                    unsigned int *mm);

#endif
