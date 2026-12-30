#include "api.h"
#include "fm_menu_shadow_choices.h"
#include "fm_playback_buttons.h"
#include "menu_xp5_registry_choices_target.generated.h"
#include "playback.h"

extern bool FM_PlaybackButtons_prepare(void) __attribute__((weak));
extern unsigned int FM_PlaybackButtons_assignment(void) __attribute__((weak));
extern bool FM_PlaybackButtons_enabled(void) __attribute__((weak));

typedef int (*ReadSetting)(int, int);

extern int FM_PlaybackButtons_stockDispatch(void);
extern void FM_PlaybackButtons_cancelTimer(void);
extern int FM_PlaybackButtons_stockMap(unsigned int, int, int, int);

static void set_scene(uint16_t value)
{
    *(volatile uint16_t *)(uintptr_t)XE5_PLAYBACK_SCENE = value;
}

enum {
    PLAYBACK_SINGLE_IMAGE = 4,
    PLAYBACK_ROTATE_SCENE = 0x41,
    PLAYBACK_TRIM_SCENE = 0x42,
    PLAYBACK_INSTAX_SCENE = 0x9f,
};

static uint16_t playback_state(void)
{
    return *(const volatile uint16_t *)(uintptr_t)XE5_PLAYBACK_SCENE;
}

static int start_scene(unsigned int scene)
{
    volatile uint16_t *events = (volatile uint16_t *)(uintptr_t)
        XE5_PLAYBACK_SCENE_EVENT_TABLE;
    int (*dispatch)(unsigned int) = (int (*)(unsigned int))
        XE5_PLAYBACK_SCENE_DISPATCH;

    /* The stock menu wrappers select event zero for Menu/OK. A button
     * shortcut already has its own event, so enter the same native scene
     * without replacing the global input event or its edge flags. */
    events[scene] = 0;
    return dispatch(scene);
}

static int trim(void)
{
    return start_scene(PLAYBACK_TRIM_SCENE);
}

static int rotate(void)
{
    return start_scene(PLAYBACK_ROTATE_SCENE);
}

static int instax(void)
{
    return start_scene(PLAYBACK_INSTAX_SCENE);
}

static const struct FM_PlaybackActions actions = {
    .trim = trim,
    .rotate = rotate,
    .rotate_query = (int (*)(void))XE5_PLAYBACK_ROTATE_QUERY,
    .rotate_update = (void (*)(void))XE5_PLAYBACK_ROTATE_UPDATE,
    .ui_mode = (void (*)(int))XE5_PLAYBACK_UI_MODE,
    .instax_mode = (void (*)(int))XE5_PLAYBACK_INSTAX_MODE,
    .instax = instax,
    .set_scene = set_scene,
    .stock = FM_PlaybackButtons_stockDispatch,
};

/* Read the two records by symbol from the loaded runtime image. */
struct PlaybackButtonTrace {
    uint32_t entries;
    uint32_t key;
    uint32_t lock;
    uint32_t blocked;
    uint32_t actions;
    int32_t result;
    uint32_t state;
};

volatile struct PlaybackButtonTrace FM_PlaybackButtons_fnTrace;
volatile struct PlaybackButtonTrace FM_PlaybackButtons_bluetoothTrace;

static bool action_allowed(volatile struct PlaybackButtonTrace *trace)
{
    ReadSetting read = (ReadSetting)XE5_PLAYBACK_SETTING_READ;
    unsigned int lock = read(0x6f8, 0);
    unsigned int blocked =
        *(const volatile uint32_t *)(uintptr_t)XE5_PLAYBACK_BLOCKED;
    trace->lock = lock;
    trace->blocked = blocked;
    trace->state = playback_state();
    return lock == 0 && blocked != 1;
}

int FM_PlaybackButtons_instaxRowMode(int setting, int index)
{
    int mode = menu_setting_get_raw(setting, index);
    if (mode != 3)
        return mode;
    bool enabled = FM_PlaybackButtons_enabled && FM_PlaybackButtons_enabled();
    return FM_PlaybackButtons_instaxAvailabilityMode(mode, enabled,
        (int (*)(int))XE5_PLAYBACK_INSTAX_USB_STATE_TEST);
}

int FM_PlaybackButtons_dispatch(void)
{
    ReadSetting read = (ReadSetting)XE5_PLAYBACK_SETTING_READ;
    volatile struct PlaybackButtonTrace *trace = &FM_PlaybackButtons_fnTrace;
    ++trace->entries;
    trace->key = UINT32_MAX;
    if (FM_PlaybackButtons_enabled && FM_PlaybackButtons_enabled()) {
        unsigned int key = read(FM_PLAYBACK_SETTING, 0);
        trace->key = key;
        if (FM_PlaybackButtons_customKey(key)) {
            if (!action_allowed(trace) || trace->state != PLAYBACK_SINGLE_IMAGE)
                return 0;
            ++trace->actions;
            int result = FM_PlaybackButtons_runCustom(&actions, key);
            trace->result = result;
            return result;
        }
    }
    return actions.stock();
}

int FM_PlaybackButtons_release(void)
{
    volatile struct PlaybackButtonTrace *trace = &FM_PlaybackButtons_bluetoothTrace;
    ++trace->entries;
    trace->key = UINT32_MAX;
    FM_PlaybackButtons_cancelTimer();
    if (FM_PlaybackButtons_prepare && FM_PlaybackButtons_prepare()) {
        unsigned int key = FM_PlaybackButtons_assignment();
        trace->key = key;
        if (action_allowed(trace) &&
            (FM_PlaybackButtons_stockKey(key) || (FM_PlaybackButtons_customKey(key) && trace->state == PLAYBACK_SINGLE_IMAGE))) {
            ++trace->actions;
            int result = FM_PlaybackButtons_runBluetooth(&actions, key);
            trace->result = result;
            if (result)
                return result;
        }
    }
    return 1;
}

int FM_PlaybackButtons_map(unsigned int setting, int value, int mode, int kind)
{
    volatile uint32_t *status = (volatile uint32_t *)(uintptr_t)
        XE5_PLAYBACK_MAP_STATUS;
    if (FM_PlaybackButtons_identityKey(setting, value) &&
        FM_PlaybackButtons_enabled && FM_PlaybackButtons_enabled())
        return FM_PlaybackButtons_mapIdentity(value, mode, kind, status);
    if (setting == MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_1) {
        const struct fm_menu_shadow_choice *choice = FM_PlaybackButtons_choice(menu_cursor);
        if (choice) {
            int row = (unsigned int)value < choice->count ? value : -1;
            return FM_PlaybackButtons_mapIdentity(row, mode, kind, status);
        }
    }
    return FM_PlaybackButtons_stockMap(setting, value, mode, kind);
}

struct fm_menu_node *FM_PlaybackButtons_menuNode(struct fm_menu_node *node,
                                                 const struct fm_menu_node *active)
{
    const struct fm_menu_node *parent = (const struct fm_menu_node *)(uintptr_t)
        XE5_PLAYBACK_BUTTON_MENU;
    const struct fm_menu_node *fn = (const struct fm_menu_node *)(uintptr_t)
        XE5_PLAYBACK_PICKER;
    return FM_PlaybackButtons_mapNode(node, active, parent, fn);
}
