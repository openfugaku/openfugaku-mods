/* Stock commits its settings profile to NAND only in its POWER shutdown. A
 * restart that powers off without it (a USB restart, the queue's restart
 * guard) loses every stock setting changed since the last POWER off. */
#ifndef FM_RESTART_SETTINGS_H
#define FM_RESTART_SETTINGS_H

/* From then on, such a restart commits the profile as POWER would first. */
void FM_RestartSettingsKeep(void);

#endif
