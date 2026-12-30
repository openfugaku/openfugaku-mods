#ifndef FM_FOCUS_EXR2_FIXED_LENS_H
#define FM_FOCUS_EXR2_FIXED_LENS_H

#define FM_FOCUS_X70_FOCAL_TENTHS 185u

/* The distance in millimeters the X70's lens counter stands for, 0 at
 * infinity and from 100 m. */
unsigned int FM_FocusX70_distance(int pulses);

#endif
