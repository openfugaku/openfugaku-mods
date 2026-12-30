#ifndef SOFTWARE_ND_ABORT_H
#define SOFTWARE_ND_ABORT_H
enum software_nd_abort_phase {
    ND_ABORT_IDLE, ND_ABORT_RELEASE, ND_ABORT_DRAIN, ND_ABORT_VIEW,
    ND_ABORT_RESTORE, ND_ABORT_DONE,
    ND_ABORT_ERROR
};
enum software_nd_abort_action {
    ND_ABORT_WAIT, ND_ABORT_RELEASE_KEYS, ND_ABORT_RETAKE,
    ND_ABORT_DISCARD_RETAINED, ND_ABORT_FREE, ND_ABORT_FINISHED
};
struct software_nd_abort_input {
    unsigned int page, ui_idle, native_phase, objects, views;
    unsigned int processing, retained, processed_ready, capture_tokens;
    int restore_ready;
};
struct software_nd_abort {
    unsigned int phase, pending, views;
    int reason, error;
};
int software_nd_abort_begin(struct software_nd_abort *, int reason);
int software_nd_abort_poll(struct software_nd_abort *, const struct software_nd_abort_input *);
int software_nd_abort_result(struct software_nd_abort *, unsigned int action, int status);
int software_nd_cancel(int reason);
int software_nd_abort_active(void);
#endif
