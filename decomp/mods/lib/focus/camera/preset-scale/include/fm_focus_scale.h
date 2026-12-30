#ifndef FM_FOCUS_SCALE_H
#define FM_FOCUS_SCALE_H
/* Scalar lookups use canonical calibration0, iris0, context25, direction1.
 * scalar_to_reference outputs an absolute reference coordinate; scalar_scale_index
 * outputs the stock 0..100 focus-scale index. Neither is a current-iris actuator
 * count. The caller must hold/recheck the lens/calibration epoch around each
 * operation. These helpers validate the lookup representation, not optical or
 * movement permissions. Return1 publishes; return0 leaves the output untouched. */
int FM_FocusScale_scalarToReference(unsigned int scalar, int *target);
int FM_FocusScale_scalarScaleIndex(unsigned int scalar, unsigned int *index);
int FM_FocusScale_referenceToScalar(int target, unsigned int *scalar);
#endif
