#ifndef FM_PLAYBACK_BUTTONS_H
#define FM_PLAYBACK_BUTTONS_H

#include <stdint.h>
#include <stdbool.h>

#include "fm_playback_assignments.h"
struct FM_PlaybackActions {
    int (*trim)(void);
    int (*rotate)(void);
    int (*rotate_query)(void);
    void (*rotate_update)(void);
    void (*ui_mode)(int);
    void (*instax_mode)(int);
    int (*instax)(void);
    void (*set_scene)(uint16_t);
    int (*stock)(void);
};

extern unsigned int FM_PlaybackButtons_override;
bool FM_PlaybackButtons_identityKey(unsigned int setting, int value);
int FM_PlaybackButtons_runCustom(const struct FM_PlaybackActions *, unsigned int key);
int FM_PlaybackButtons_runBluetooth(const struct FM_PlaybackActions *, unsigned int key);

int FM_PlaybackButtons_instaxAvailabilityMode(int mode, bool enabled, int (*usb_state)(int));

struct fm_menu_node;
struct fm_menu_shadow_choice;
const struct fm_menu_shadow_choice *FM_PlaybackButtons_choice(const struct fm_menu_node *active);
struct fm_menu_node *FM_PlaybackButtons_lookupNode(int index, const struct fm_menu_node *active);
const struct fm_menu_node *FM_PlaybackButtons_listInfoNode(int index, int setting);
struct fm_menu_node *FM_PlaybackButtons_menuNode(struct fm_menu_node *node,
    const struct fm_menu_node *active);
void FM_PlaybackButtons_writeMenuSetting(const struct fm_menu_node *active,
    int setting, int option, int bank, void (*stock_write)(int, int, int));
int FM_PlaybackButtons_mapIdentity(int value, int mode, int kind, volatile uint32_t *status);
struct fm_menu_node *FM_PlaybackButtons_mapNode(struct fm_menu_node *node,
    const struct fm_menu_node *active, const struct fm_menu_node *parent,
    const struct fm_menu_node *fn);

#endif
