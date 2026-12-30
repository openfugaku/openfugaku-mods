/* Shooting without sounds, lamps, flash and shutter curtain, for as long as the
 * camera runs. A held key switches it. No stock setting is written. */
#ifndef FM_QUIET_SHOOTING_H
#define FM_QUIET_SHOOTING_H

/* 1 while it is on. From any task. 0 after every start. */
int FM_QuietShooting_on(void);

#endif
