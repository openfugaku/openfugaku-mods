/* lib/settings' JSON document workspace: one block of the graphics-pool reservation
 * (lib/memory/xp4/graphics), taken by the first document helper (json.c). */
#ifndef SETTINGS_WORKSPACE_H
#define SETTINGS_WORKSPACE_H
#define SETTINGS_WORKSPACE_POOL 1
/* The mods' block of the pool is reserved; nothing starts before it is. */
int FM_SettingsWorkspace_ready(void);
/* Zero when the block cannot be taken now. */
void *FM_SettingsWorkspace_take(unsigned int bytes);
#endif
