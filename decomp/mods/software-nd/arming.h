#ifndef SOFTWARE_ND_ARMING_H
#define SOFTWARE_ND_ARMING_H

enum software_nd_arm_phase {
    ND_ARM_IDLE, ND_ARM_HALF, ND_ARM_LOCK, ND_ARM_READY,
    ND_ARM_CAPTURE, ND_ARM_RESTORE, ND_ARM_ERROR, ND_ARM_CANCEL_LOCK,
    ND_ARM_METER, ND_ARM_CANCEL_METER
};
enum software_nd_arm_action {
    ND_ARM_WAIT, ND_ARM_PUBLISH_LOCK, ND_ARM_START, ND_ARM_PUBLISH_RESTORE,
    ND_ARM_RESTORED
};
struct software_nd_arming {
    unsigned int phase, generation, half_token, settings_token;
    unsigned int half_down, full_requested;
    int error;
};
int software_nd_arm_half(struct software_nd_arming *, unsigned int generation);
int software_nd_arm_requested(struct software_nd_arming *, unsigned int token, int status);
int software_nd_arm_completed(struct software_nd_arming *, unsigned int token, unsigned int generation);
int software_nd_arm_meter(struct software_nd_arming *);
int software_nd_arm_metered(struct software_nd_arming *,unsigned int generation,int status);
int software_nd_arm_full(struct software_nd_arming *);
int software_nd_arm_release(struct software_nd_arming *);
int software_nd_arm_settings_requested(struct software_nd_arming *, unsigned int token, int status);
int software_nd_arm_settings_completed(struct software_nd_arming *, unsigned int token, unsigned int generation);
int software_nd_arm_restore(struct software_nd_arming *);
int software_nd_arm_invalidate(struct software_nd_arming *);
#endif
