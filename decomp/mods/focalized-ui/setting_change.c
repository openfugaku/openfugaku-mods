/* lib/bindings announces an applied setting; Focal draws its plate. */
#include "focal_banners.h"
#include "focal_ui.h"
#include "fujimod_bindings.h"
#include "q_value.h"
#include "setting_change.h"
#include "session_platform.h"
#include "shooting_layer.h"

#define PLATE_WIDTH 180
#define PLATE_HEIGHT 96
#define PLATE_ALPHA 128 /* 50% black */
#define SHOW_MS 2000
#define CHANGE_TOPIC "setting-change"

/* The last announced value, for tools: the banner's props are private. */
X70_SHARED volatile unsigned int Focalized_observedSettingChange;
X70_SHARED volatile unsigned int Focalized_observedSettingChangeKey;
/* How many changes a plate presented: a tool tells a new one from the last. */
X70_SHARED volatile unsigned int Focalized_observedSettingChanges;

struct Focalized_SettingChange {
    unsigned int setting, key;
};

static void setting_change_plate(const void *opaque)
{
    const struct Focalized_SettingChange *change = opaque;
    struct Focalized_QArtwork art[2];
    Focalized_qValueArtwork(change->setting, change->key, art);
    if (!art[0].kind && !art[1].kind) return;
    FOCAL_COMPONENT(SettingChangePlate) {
        CLAY(FOCAL_ID("setting-change-plate"), {
            .layout = {
                .sizing = {CLAY_SIZING_FIXED(PLATE_WIDTH),
                           CLAY_SIZING_FIXED(PLATE_HEIGHT)},
                .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER},
            },
            .backgroundColor = {0, 0, 0, PLATE_ALPHA},
        }) {
            FOCALIZED_Q_VALUE(.art = art,
                              .color = {255, 255, 255, 255}, .index = 0);
        }
    }
}

int Focalized_settingChanged(unsigned int setting, unsigned int key)
{
    const struct Focalized_SettingChange change = {setting, key};
    const struct Focal_Banner banner = {
        .topic = CHANGE_TOPIC,
        .placement = FOCAL_BANNER_COLUMN,
        .duration_ms = SHOW_MS,
        .component = setting_change_plate,
        .props = &change,
        .props_bytes = sizeof change,
    };
    int result;
    Focalized_observedSettingChange = setting;
    Focalized_observedSettingChangeKey = key;
    result = Focal_bannerRaise(&banner);
    if (result == 0) ++Focalized_observedSettingChanges;
    return result;
}

static void binding_changed(const struct FM_BindingChanged *change)
{
    /* Stock applies its startup settings before the session registers; those
     * are not user changes to announce. */
    if (Focalized_startingUp()) return;
    if (!Focalized_shootingLayerShown()) return;
    if (Focalized_settingChanged(change->setting, change->key) == 0)
        FM_bindingChangePresented();
}
FM_ON(FM_BindingChanged, binding_changed);
