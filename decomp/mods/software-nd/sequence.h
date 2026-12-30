#ifndef SOFTWARE_ND_SEQUENCE_H
#define SOFTWARE_ND_SEQUENCE_H

enum software_nd_sequence_phase {
    ND_SEQUENCE_IDLE, ND_SEQUENCE_CAPTURE, ND_SEQUENCE_REVIEW,
    ND_SEQUENCE_VIEW, ND_SEQUENCE_SHOOTING, ND_SEQUENCE_SAVE,
    ND_SEQUENCE_COMPLETE, ND_SEQUENCE_ERROR, ND_SEQUENCE_FINISHING
};
enum software_nd_sequence_action {
    ND_SEQUENCE_WAIT, ND_SEQUENCE_RELEASE, ND_SEQUENCE_ACCEPT,
    ND_SEQUENCE_RETRY, ND_SEQUENCE_NEXT, ND_SEQUENCE_FINISH
};
struct software_nd_sequence_input {
    unsigned int requests, processed, views, page, ui_idle;
    int error;
    unsigned int accepted;
};
struct software_nd_sequence {
    unsigned int phase, target, frames, requests, processed, views;
    int error;
    unsigned int attempts;
};
/* Called only by the UI owner. Counters come from native call observations;
 * no timeout or elapsed delay can manufacture a completed capture. */
int software_nd_sequence_begin(struct software_nd_sequence *sequence,
    unsigned int frames, const struct software_nd_sequence_input *input);
int software_nd_sequence_poll(struct software_nd_sequence *sequence,
    const struct software_nd_sequence_input *input);
int software_nd_sequence_finish(struct software_nd_sequence *sequence, int status);
#endif
