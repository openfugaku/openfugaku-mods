#include "sequence.h"

int software_nd_sequence_begin(struct software_nd_sequence *s, unsigned int frames,
    const struct software_nd_sequence_input *in)
{
    /* The target owner admits the request using native S1/lock completion.
     * Display pages describe rendering, not capture permission. */
    if (!s || !in || frames < 1 || frames > 16 || (frames & (frames - 1))) return -22;
    if (s->phase && s->phase != ND_SEQUENCE_COMPLETE) return -16;
    s->target=frames; s->frames=0; s->error=0; s->attempts=0;
    s->requests=in->requests; s->processed=in->processed;
    s->views=in->views;
    s->phase=ND_SEQUENCE_CAPTURE;
    return 0;
}
int software_nd_sequence_poll(struct software_nd_sequence *s,
    const struct software_nd_sequence_input *in)
{
    if (!s || !in) return -22;
    if (in->error) { s->error=in->error; s->phase=ND_SEQUENCE_ERROR; }
    if (s->phase==ND_SEQUENCE_ERROR) return s->error;
    if (s->phase==ND_SEQUENCE_CAPTURE && in->requests!=s->requests) {
        if (in->requests-s->requests!=1) { s->error=-5; s->phase=ND_SEQUENCE_ERROR; return -5; }
        s->requests=in->requests; s->phase=ND_SEQUENCE_REVIEW;
        return ND_SEQUENCE_RELEASE;
    }
    if (s->phase==ND_SEQUENCE_REVIEW && in->processed!=s->processed &&
        (in->page==0xa2 || in->page==0xa4 || in->page==0xa6)) {
        s->processed=in->processed; s->views=in->views;
        unsigned int first=s->frames==0;
        if (in->accepted<s->frames || in->accepted>s->frames+1 || !in->accepted ||
            in->accepted>s->target) {s->error=-5;s->phase=ND_SEQUENCE_ERROR;return -5;}
        s->frames=in->accepted;
        ++s->attempts;
        if (s->attempts>=4*s->target && s->frames!=s->target) {
            s->error=-61;s->phase=ND_SEQUENCE_ERROR;return -61;
        }
        /* A resolved zero-stop plan saves the native first review directly.
         * Its final BACK command must be owned as SAVE, not user cancel. */
        s->phase=s->target==1 ? ND_SEQUENCE_SAVE : ND_SEQUENCE_VIEW;
        return first || s->frames==s->target ? ND_SEQUENCE_ACCEPT : ND_SEQUENCE_RETRY;
    }
    if (s->phase==ND_SEQUENCE_VIEW && in->views!=s->views) {
        s->views=in->views;
        s->phase=s->frames==s->target ? ND_SEQUENCE_SAVE : ND_SEQUENCE_SHOOTING;
    }
    if (s->phase==ND_SEQUENCE_SHOOTING && in->page==0x4a) {
        s->processed=in->processed; 
        s->phase=ND_SEQUENCE_CAPTURE;
        return ND_SEQUENCE_NEXT;
    }
    if (s->phase==ND_SEQUENCE_SAVE && in->ui_idle && in->page==0x4a) {
        s->phase=ND_SEQUENCE_FINISHING;
        return ND_SEQUENCE_FINISH;
    }
    return ND_SEQUENCE_WAIT;
}
int software_nd_sequence_finish(struct software_nd_sequence *s, int status)
{
    if (!s || s->phase!=ND_SEQUENCE_FINISHING) return -22;
    s->error=status;
    s->phase=status ? ND_SEQUENCE_ERROR : ND_SEQUENCE_COMPLETE;
    return status;
}
