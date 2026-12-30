/* The native state words the X-Processor II gate reads, as host variables. */
#ifndef NATIVE_STATE_TARGET_H
#define NATIVE_STATE_TARGET_H
struct host_frame_policy { int field_ce08; };
extern struct host_frame_policy frame_policy;
#define FUJIMOD_NATIVE_MODE_ADDRESS (&frame_policy.field_ce08)
#define FUJIMOD_NATIVE_CREC_INDEX 70
#define FUJIMOD_NATIVE_REC_IDLE(status) ((status)==4u||(status)==5u||(status)==23u)
#endif
