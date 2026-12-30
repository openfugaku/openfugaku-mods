#ifndef FM_FOCUS_XPP_OUTPUT_H
#define FM_FOCUS_XPP_OUTPUT_H

/* The display stock draws now and how the camera is held. */
struct FM_FocusXppOutput {
    const volatile unsigned char *snapshot;
    unsigned int output, orientation, rotation;     /* output: 0 LCD, 1 EVF */
};

/* Display task. 1 and a stable reading, or 0 with output untouched. */
int FM_FocusXpp_readOutput(struct FM_FocusXppOutput *output);

#endif
