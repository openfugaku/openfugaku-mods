/* The camera's mode, set by framing_check.c. */
enum { FM_CAMERA_STATE_REC = 3 };
extern int camera_mode;
static inline int FM_CameraState_mode(void) { return camera_mode; }
