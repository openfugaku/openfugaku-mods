/* The host's stock state: idle REC (../boot_load_check.c). */
extern int host_mode;
#define FUJIMOD_NATIVE_MODE_ADDRESS (&host_mode)
#define FUJIMOD_NATIVE_CREC_INDEX 0
#define FUJIMOD_NATIVE_REC_MODE 3u
#define FUJIMOD_NATIVE_REC_IDLE(status) ((status)==4u||(status)==5u||(status)==23u)
