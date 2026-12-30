#ifndef ACTIONS_HOST_H
#define ACTIONS_HOST_H

#include "fm_actions.h"

enum { HOST_VALUE = 20, HOST_HELD = 10 };
enum { HOST_INSTANCE = 17, HOST_OFF = 41, HOST_ON = 42 };

struct HostValue {
    FM_ActionRevision revision;
    uint64_t instance;
    FM_ActionToken pending;
    FM_ActionSession restoring;
    uint32_t committed, shown, requested, stand_in;
    unsigned int descriptions, options, saves;
    bool disabled, refuse, defer, defer_cancel, context_lost, hide_extension, collide_native;
};

struct HostExtension {
    const char *name, *alias;
    uint32_t stand_in, shown;
    bool active;
    unsigned int cleared, applied;
};

struct HostHeld {
    const char *name;
    uint64_t instance;
    bool deny;
    unsigned int count;
    enum FM_ActionHold phases[4];
};

extern struct HostValue host_value;
extern struct HostHeld host_held;
struct FM_ActionExtender host_extension(struct HostExtension *, const char *target);
void host_finish(enum FM_ActionCompletion);
void host_restore(void);

#endif
