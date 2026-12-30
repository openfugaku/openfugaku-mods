/* The selected firmware's UI mode and REC operation status, read through the
 * fields generate.py checks for each build. Only X-Processor II and 5 locate
 * both; elsewhere a caller does not link. */
#ifndef FM_NATIVE_STATE_H
#define FM_NATIVE_STATE_H
enum { FM_NATIVE_STATE_REC = 3, FM_NATIVE_STATE_PLAY = 4 };
/* Numbered as on the X70 on every body: REC 3, playback 4, SET-UP from REC 5
 * and from playback 6 (the X20 counts from 2); 0 before the UI starts. */
int FM_NativeState_mode(void);
/* 1 in REC with no operation in progress. */
int FM_NativeState_recIdle(void);
unsigned int FM_NativeState_recOperation(void);
#endif
