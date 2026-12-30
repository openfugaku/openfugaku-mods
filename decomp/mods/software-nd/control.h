#ifndef SOFTWARE_ND_CONTROL_H
#define SOFTWARE_ND_CONTROL_H
/* Stable choice order shared by every presentation: OFF, AUTO, ND2/4/8/16. */
enum software_nd_control_phase {
    ND_CONTROL_IDLE,ND_CONTROL_DRAIN,ND_CONTROL_DISABLING,
    ND_CONTROL_CONFIGURE,ND_CONTROL_ENABLE,ND_CONTROL_ENABLING,ND_CONTROL_ERROR
};
struct software_nd_control {
    unsigned int selected,strength,phase,generation,applied,token;
    int error;
};
extern struct software_nd_control software_nd_control;
int software_nd_control_choose(unsigned int choice);
/* Drain ND ownership, then execute a native mode selection on the UI task. */
int software_nd_control_leave(void (*apply)(const void *,unsigned int),const void *context,unsigned int key);
void software_nd_settings_changed(void);
unsigned int software_nd_control_choice(void);
unsigned int software_nd_control_persistent_choice(void);
int software_nd_control_closing(void);
/* A native mode handoff has finished publishing its record settings. */
int software_nd_control_idle(void);
int software_nd_control_requested(unsigned int token,int status);
int software_nd_control_completed(unsigned int token);
/* ND ended outside this controller: by a stock DRIVE choice, or a mode change. */
void software_nd_control_context_changed(int stock);
int software_nd_user_capability(void);
#endif
