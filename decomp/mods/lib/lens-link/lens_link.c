#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 10 && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif

#include "fm_lens_link_provider.h"

FM_EVENT_DEFINE(FM_LensLinkPolicy)

static bool has_policy(void)
{
    const FM_Subscriber *first = __start_fm_ev_FM_LensLinkPolicy;
    const FM_Subscriber *end = __stop_fm_ev_FM_LensLinkPolicy;
    return first != end && first + 1 == end;
}

uint32_t FM_LensLink_hooks(void)
{
    return has_policy() ? FM_LensLinkProvider_hooks() : 0;
}

static void copy_bytes(uint8_t *to, const uint8_t *from, size_t size)
{
    for (size_t i = 0; i < size; ++i)
        to[i] = from[i];
}

/* Event data is copied under the lock and borrowed by the handler after it. */
struct delivery {
    struct FM_LensLinkPolicy event;
    struct FM_LensLinkDecision decision;
    uint8_t identity[FM_LENS_LINK_IDENTITY_CAPACITY];
};

static void capture(struct delivery *delivery, const struct FM_LensLinkState *state,
                    enum FM_LensLinkEvent kind)
{
    delivery->event.kind = kind;
    delivery->event.mount = state->mount;
    delivery->event.identity = delivery->identity;
    delivery->event.identity_length = state->identity_length;
    copy_bytes(delivery->identity, state->identity, state->identity_length);
    delivery->event.decision = &delivery->decision;
}

static void deliver(struct delivery *delivery)
{
    if (!delivery->event.identity_length || !has_policy())
        return;
    delivery->event.hooks = FM_LensLinkProvider_hooks();
    delivery->event.firmware_id = FM_LensLinkProvider_firmwareId();
    FM_LensLinkPolicy_emit(&delivery->event);
}

static void invalidate(struct FM_LensLinkState *state)
{
    state->identity_length = 0;
    state->requested = 0;
    state->active = 0;
    state->page_revision = 0;
    state->sample_sequence = 0;
    state->sample_valid = false;
    /* The old request still owns the transport's one completion slot. */
    state->pending_current = false;
}

void FM_LensLink_reset(void)
{
    struct delivery ended = {0};
    struct FM_LensLinkState *state = FM_LensLinkProvider_state();
    unsigned int token = FM_LensLinkProvider_enter();
    capture(&ended, state, FM_LENS_LINK_ENDED);
    invalidate(state);
    FM_LensLinkProvider_leave(token);
    deliver(&ended);
}

void FM_LensLink_identified(const uint8_t *bytes, size_t size)
{
    struct delivery ended = {0}, identified = {0};
    struct FM_LensLinkState *state = FM_LensLinkProvider_state();
    unsigned int token = FM_LensLinkProvider_enter();
    capture(&ended, state, FM_LENS_LINK_ENDED);
    invalidate(state);
    if (bytes && size && size <= sizeof(state->identity) && state->mount.value != UINT32_MAX) {
        ++state->mount.value;
        copy_bytes(state->identity, bytes, size);
        state->identity_length = size;
        capture(&identified, state, FM_LENS_LINK_IDENTIFIED);
    }
    FM_LensLinkProvider_leave(token);
    deliver(&ended);
    deliver(&identified);

    uint32_t fixes = identified.decision.fixes;
    if (!fixes || (fixes & ~identified.event.hooks))
        return;
    token = FM_LensLinkProvider_enter();
    if (state->identity_length && state->mount.value == identified.event.mount.value &&
        (!(fixes & FM_LENS_STARTUP_PAGE) || !state->page_revision)) {
        state->requested = fixes;
        if (!(fixes & FM_LENS_STARTUP_PAGE))
            state->active = fixes;
    }
    FM_LensLinkProvider_leave(token);
}

bool FM_LensLink_mountCurrent(FM_LensMount mount)
{
    struct FM_LensLinkState *state = FM_LensLinkProvider_state();
    unsigned int token = FM_LensLinkProvider_enter();
    bool current = state->identity_length && state->mount.value == mount.value;
    FM_LensLinkProvider_leave(token);
    return current;
}

bool FM_LensLink_readIdentity(FM_LensMount *mount, uint8_t *bytes, size_t capacity,
                              size_t *size)
{
    if (!size || !mount)
        return false;
    struct FM_LensLinkState *state = FM_LensLinkProvider_state();
    unsigned int token = FM_LensLinkProvider_enter();
    *size = state->identity_length;
    bool copied = bytes && *size && capacity >= *size;
    mount->value = copied ? state->mount.value : 0;
    if (copied)
        copy_bytes(bytes, state->identity, *size);
    FM_LensLinkProvider_leave(token);
    return copied;
}

bool FM_LensLink_startupPage(uint8_t *private_copy, size_t size)
{
    struct delivery startup = {0};
    struct FM_LensLinkState *state = FM_LensLinkProvider_state();
    unsigned int token = FM_LensLinkProvider_enter();
    state->sample_valid = false;
    state->pending_current = false;
    bool needs_page = (state->requested & FM_LENS_STARTUP_PAGE) != 0;
    if (needs_page)
        state->active = 0;
    if (state->page_revision == UINT32_MAX) {
        state->requested = 0;
        FM_LensLinkProvider_leave(token);
        return false;
    }
    uint32_t revision = ++state->page_revision;
    if (needs_page)
        capture(&startup, state, FM_LENS_LINK_STARTUP);
    FM_LensLinkProvider_leave(token);
    if (!needs_page)
        return false;
    startup.event.page = private_copy;
    startup.event.page_length = size;
    if (private_copy && size)
        deliver(&startup);
    token = FM_LensLinkProvider_enter();
    bool accepted = false;
    if (state->mount.value == startup.event.mount.value && state->identity_length &&
        state->page_revision == revision) {
        if (startup.decision.page_accepted) {
            state->active = state->requested;
            accepted = true;
        } else {
            state->requested = 0;
        }
    }
    FM_LensLinkProvider_leave(token);
    return accepted;
}

static bool active(uint32_t hook)
{
    struct FM_LensLinkState *state = FM_LensLinkProvider_state();
    unsigned int token = FM_LensLinkProvider_enter();
    bool enabled = (state->active & hook) != 0;
    if (hook == FM_LENS_STATUS_POLL && state->pending)
        enabled = false;
    FM_LensLinkProvider_leave(token);
    return enabled;
}

bool FM_LensLink_shouldPoll(void)
{
    return active(FM_LENS_STATUS_POLL);
}

bool FM_LensLink_shouldCompletePreparation(void)
{
    return active(FM_LENS_FINISH_PREPARATION);
}

bool FM_LensLink_beginStatus(void)
{
    struct FM_LensLinkState *state = FM_LensLinkProvider_state();
    unsigned int token = FM_LensLinkProvider_enter();
    bool reserved = !state->pending;
    if (reserved) {
        state->pending = true;
        state->pending_current = (state->active & FM_LENS_STATUS_REPLY) != 0;
    }
    FM_LensLinkProvider_leave(token);
    return reserved;
}

void FM_LensLink_endStatus(bool reply_ok, const uint8_t *reply, size_t size,
                           bool aperture_valid, uint32_t native_value)
{
    struct delivery status = {0};
    struct FM_LensLinkState *state = FM_LensLinkProvider_state();
    unsigned int token = FM_LensLinkProvider_enter();
    if (state->pending && state->pending_current) {
        capture(&status, state, FM_LENS_LINK_STATUS);
        status.event.reply = reply;
        status.event.reply_length = reply ? size : 0;
        status.event.reply_ok = reply_ok && reply && size;
        if ((state->active & FM_LENS_STATUS_REPLY) && status.event.reply_ok && aperture_valid) {
            state->sample_valid = state->sample_sequence != UINT32_MAX;
            if (state->sample_valid) {
                state->native_sample = native_value;
                status.event.aperture.mount = state->mount;
                status.event.aperture.sequence = ++state->sample_sequence;
            }
        }
    }
    state->pending = false;
    state->pending_current = false;
    FM_LensLinkProvider_leave(token);
    deliver(&status);
}

static bool visit_sample(FM_LensMount mount, uint32_t sequence,
                         void (*visit)(uint32_t, void *), void *context)
{
    struct FM_LensLinkState *state = FM_LensLinkProvider_state();
    unsigned int token = FM_LensLinkProvider_enter();
    bool valid = visit && state->sample_valid && state->mount.value == mount.value &&
                 (!sequence || state->sample_sequence == sequence);
    if (valid)
        visit(state->native_sample, context);
    FM_LensLinkProvider_leave(token);
    return valid;
}

bool FM_LensLink_visitSample(FM_ReportedAperture sample,
                             void (*visit)(uint32_t, void *), void *context)
{
    return sample.sequence && visit_sample(sample.mount, sample.sequence, visit, context);
}

bool FM_LensLink_visitLatest(FM_LensMount mount,
                             void (*visit)(uint32_t, void *), void *context)
{
    return visit_sample(mount, 0, visit, context);
}
