#ifndef SOFTWARE_ND_CONTEXT_H
#define SOFTWARE_ND_CONTEXT_H
enum software_nd_context_phase {
    ND_CONTEXT_IDLE, ND_CONTEXT_DRAIN, ND_CONTEXT_DISABLE,
    ND_CONTEXT_REPLAY, ND_CONTEXT_REPLAYING, ND_CONTEXT_ERROR,
    ND_CONTEXT_AWAY, ND_CONTEXT_RETURN, ND_CONTEXT_RESUMING
};
enum software_nd_context_action {
    ND_CONTEXT_WAIT, ND_CONTEXT_CANCEL, ND_CONTEXT_OFF, ND_CONTEXT_FORWARD,
    ND_CONTEXT_RESUME
};
struct software_nd_context {
    unsigned int phase,key,down,pending;
    int error;
};
struct software_nd_context_input {
    unsigned int active,arming,capturing,saving,aborting,selected;
    int disable_status;
    unsigned int away,ready,compatible,changed;
    int enable_status;
    unsigned int transitioning;
};
int software_nd_context_begin(struct software_nd_context *,unsigned int key);
int software_nd_context_poll(struct software_nd_context *,const struct software_nd_context_input *);
int software_nd_context_result(struct software_nd_context *,unsigned int action,int status);
void software_nd_context_released(struct software_nd_context *);
void software_nd_context_forwarded(struct software_nd_context *);
#endif
