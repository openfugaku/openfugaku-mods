#ifndef SOFTWARE_ND_CAPTURE_H
#define SOFTWARE_ND_CAPTURE_H
int software_nd_begin(unsigned int stops);
unsigned int software_nd_duration_ms(void);
int software_nd_end(void);
int software_nd_capture_active(void);
int software_nd_publish_lock(void);
int software_nd_prepare_exposure(void);
int software_nd_publish_exposure(void);
/* The selection or the capture owner changed: hand the frames' exposure to
 * the camera again. */
void software_nd_share_exposure(void);
void software_nd_user_restore_failed(int status);
int software_nd_candidate_tv(unsigned int stops,int *tv);
int software_nd_select_exposure(unsigned int stops);
void software_nd_user_metered(int status,unsigned int stops);
void software_nd_user_cancel_planning(void);
int software_nd_user_arming_active(void);
extern unsigned int software_nd_user_selected;
int software_nd_sequence_start(unsigned int duration_ms);
int software_nd_user_enable(unsigned int stops);
int software_nd_user_disable(void);
/* Hand stock a shutter key event the input filter lets pass. */
int software_nd_user_emit(unsigned int event);
void software_nd_user_restoring(int borrowed);
int software_nd_user_restore_ready(void);
int software_nd_user_capture_ready(void);
void software_nd_user_capture_finished(void);
#endif
