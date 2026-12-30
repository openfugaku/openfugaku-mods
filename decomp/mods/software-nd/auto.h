#ifndef SOFTWARE_ND_AUTO_H
#define SOFTWARE_ND_AUTO_H
#include "planner.h"
enum software_nd_auto_phase {ND_AUTO_IDLE,ND_AUTO_PUBLISH,ND_AUTO_SETTINGS,
    ND_AUTO_FEEDBACK,ND_AUTO_READY,ND_AUTO_CANCELED,ND_AUTO_ERROR};
enum software_nd_auto_action {ND_AUTO_WAIT,ND_AUTO_APPLY,ND_AUTO_RESOLVED,ND_AUTO_RESTORE};
struct software_nd_auto {
    unsigned int phase,generation,mask,index,token,baseline,manual,selected;
    unsigned int cancel,finalizing,finalizations;
    int error,tv[SOFTWARE_ND_CANDIDATES];
    struct software_nd_feedback candidates[SOFTWARE_ND_CANDIDATES];
};
int software_nd_auto_begin(struct software_nd_auto *,unsigned int generation,
    int manual,unsigned int mask,const int tv[SOFTWARE_ND_CANDIDATES]);
int software_nd_auto_requested(struct software_nd_auto *,unsigned int token,int status);
int software_nd_auto_completed(struct software_nd_auto *,unsigned int token,
    unsigned int generation,unsigned int feedback_counter);
int software_nd_auto_feedback(struct software_nd_auto *,unsigned int generation,
    unsigned int counter,int tv,int status,int residual);
int software_nd_auto_cancel(struct software_nd_auto *,int reason);
/* Target's UI-task adapter. */
extern struct software_nd_auto software_nd_auto;
int software_nd_auto_start(unsigned int generation,int manual);
int software_nd_auto_active(void);
void software_nd_auto_stop(int reason);
int software_nd_auto_settings_requested(unsigned int token,int status);
void software_nd_auto_settings_completed(unsigned int token,unsigned int generation);
#endif
