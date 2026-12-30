#ifndef FM_FOCUS_SCALE_UNITS_H
#define FM_FOCUS_SCALE_UNITS_H
/* Native reciprocal lookup scalar: integer millimeters, 65535 for the stock
 * infinity end of the scale. This is not an actuator/reference coordinate. */
enum { FM_FOCUS_SCALE_INFINITY = 65535, FM_FOCUS_SCALE_MAXIMUM = 65534 };
/* Shared settings use meters, with zero for infinity. Both functions return
 * 1 and publish on success; refusal leaves output untouched. Finite values
 * outside the scalar representation refuse rather than becoming infinity. */
int FM_FocusScale_metersToScalar(double meters, unsigned int *scalar);
int FM_FocusScale_scalarToMeters(unsigned int scalar, double *meters);
#endif
