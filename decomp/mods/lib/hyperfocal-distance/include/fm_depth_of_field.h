/* Depth of field from a lens's focal length, focus distance, F-number and
 * circle of confusion. Focal length is in tenths of a millimeter, n100 is 100
 * times the F-number, distances are in millimeters. */
#ifndef FM_DEPTH_OF_FIELD_H
#define FM_DEPTH_OF_FIELD_H

#define FM_DEPTH_OF_FIELD_INFINITE 0u
#define FM_DEPTH_OF_FIELD_FAR_MM 100000u    /* beyond this a limit is infinite */

struct FM_DepthOfField {
    unsigned int focus_mm, near_mm, far_mm, hyperfocal_mm;
};

/* Hyperfocal distance, f^2 / (N c) + f, to the nearest millimeter
 * (fm_hyperfocal.h rounds it up, for a lens that is moved there). Zero for
 * optics that are not valid or a distance beyond the result's range. */
unsigned int FM_DepthOfField_hyperfocal(unsigned int focal_tenths, unsigned int n100, unsigned int coc_um);
/* Near and far limits around focus_mm (or INFINITE). Inputs it cannot answer
 * for give a zero hyperfocal distance and zero limits. */
void FM_DepthOfField_limits(unsigned int focus_mm, unsigned int focal_tenths, unsigned int n100,
                            unsigned int coc_um, struct FM_DepthOfField *field);

#endif
