#include "context.h"
int software_nd_context_begin(struct software_nd_context *s,unsigned int key)
{
    if(!s || (key!=11 && key!=23 && key!=51))return -22;
    if(s->phase!=ND_CONTEXT_IDLE)return -16;
    *s=(struct software_nd_context){.phase=ND_CONTEXT_DRAIN,.key=key,.down=1};
    return 0;
}
static int issue(struct software_nd_context *s,unsigned int action)
{ s->pending=action;return (int)action; }
static int fail(struct software_nd_context *s,int status)
{ s->phase=ND_CONTEXT_ERROR;s->error=status<0?status:-5;return s->error; }
int software_nd_context_poll(struct software_nd_context *s,const struct software_nd_context_input *in)
{
    if(!s || !in)return -22;
    if(s->phase==ND_CONTEXT_ERROR)return s->error;
    if(s->pending)return ND_CONTEXT_WAIT;
    if(s->phase==ND_CONTEXT_DRAIN) {
        /* A committed JPEG finishes normally; an earlier stack is discarded.
         * Native ownership must drain before parameters or context change. */
        if(in->saving || in->transitioning || in->aborting)return ND_CONTEXT_WAIT;
        if(in->active)return issue(s,ND_CONTEXT_CANCEL);
        if(in->arming || in->capturing)return ND_CONTEXT_WAIT;
        if(in->selected)return issue(s,ND_CONTEXT_OFF);
        s->phase=ND_CONTEXT_REPLAY;
    }
    if(s->phase==ND_CONTEXT_DISABLE) {
        if(in->disable_status==-115)return ND_CONTEXT_WAIT;
        /* A stock parameter change can start between draining and the
         * posted disable. While ND still owns the settings, that refusal
         * happened before restoration. Keep the key and drain again. */
        if(in->disable_status==-16 && in->selected) {
            if(in->ready)s->phase=ND_CONTEXT_DRAIN;
            return ND_CONTEXT_WAIT;
        }
        if(in->disable_status)return fail(s,in->disable_status);
        if(in->selected || in->active || in->arming || in->capturing)return fail(s,-16);
        s->phase=ND_CONTEXT_REPLAY;
    }
    if(s->phase==ND_CONTEXT_AWAY && in->away)s->phase=ND_CONTEXT_RETURN;
    if(s->phase==ND_CONTEXT_RETURN && in->ready) {
        if(!in->compatible || (s->key==23 && in->changed)) {
            *s=(struct software_nd_context){0};return ND_CONTEXT_WAIT;
        }
        return issue(s,ND_CONTEXT_RESUME);
    }
    if(s->phase==ND_CONTEXT_RESUMING) {
        if(in->enable_status==-115)return ND_CONTEXT_WAIT;
        if(in->enable_status)return fail(s,in->enable_status);
        /* A selected invalid exposure has no capture allocation until S1. */
        if(!in->selected)return fail(s,-16);
        *s=(struct software_nd_context){0};return ND_CONTEXT_WAIT;
    }
    if(s->phase==ND_CONTEXT_REPLAY && !s->down)return issue(s,ND_CONTEXT_FORWARD);
    return ND_CONTEXT_WAIT;
}
int software_nd_context_result(struct software_nd_context *s,unsigned int action,int status)
{
    if(!s || !action || s->pending!=action)return -22;
    s->pending=0;
    if(status)return fail(s,status);
    if(action==ND_CONTEXT_OFF)s->phase=ND_CONTEXT_DISABLE;
    else if(action==ND_CONTEXT_FORWARD)s->phase=ND_CONTEXT_REPLAYING;
    else if(action==ND_CONTEXT_RESUME)s->phase=ND_CONTEXT_RESUMING;
    return 0;
}
void software_nd_context_released(struct software_nd_context *s)
{ if(s)s->down=0; }
void software_nd_context_forwarded(struct software_nd_context *s)
{ if(s && s->phase==ND_CONTEXT_REPLAYING)s->phase=ND_CONTEXT_AWAY; }
