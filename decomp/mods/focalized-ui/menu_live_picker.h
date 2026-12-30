#ifndef FOCALIZED_MENU_LIVE_PICKER_H
#define FOCALIZED_MENU_LIVE_PICKER_H

/* A live picker shows a value directly over the live image. The body
 * answers what the menu tree does not carry: the picker's title, each
 * option's strip artwork and card text, its footer hints, whether stock's
 * BACK keeps the choice, and the shift grid its options open. The menu
 * previews and applies the choice through the row's action. */

#include "LivePicker.h"
#include "fm_menu.h"

struct Focal_ShiftGrid;
struct fujimod_action;
struct x70_menu_node;

struct Focalized_WhiteBalanceTemperature {
    const struct fujimod_action *choices;
    const struct x70_menu_node *node;
    void (*option)(const struct Focalized_WhiteBalanceTemperature *, uint32_t key,
                   struct Focal_PickerOption *out);
    int (*apply)(uint32_t key);
    int (*commit)(void);
};

/* Optional variants of the first stock option. The second action owns
 * preview and persistence. The camera sees only the original option. */
struct Focalized_LiveVariants {
    const char *action;
    unsigned int before_icon, after_icon;
};
extern const struct Focalized_LiveVariants Focalized_autoWb;
void Focalized_autoWbSummary(struct FM_MenuNode *node);

/* A rail can stage a horizontal choice within its focused mode. */
struct Focalized_LiveRail {
    void (*choices)(unsigned int key, struct Focal_RailChoices *out);
    void (*adjust)(unsigned int key, int direction);
};

struct Focalized_MenuLivePickerBody {
    /* A detail view owns its own editors and preview. A shooting shortcut
     * follows action children, accepts on S1 and may defer writes until OK. */
    enum {
        FOCALIZED_LIVE_DETAIL,
        FOCALIZED_SHORTCUT_PREVIEW,
        FOCALIZED_SHORTCUT_CONFIRM,
    } interaction;
    const struct Focalized_LiveRail *rail;
    /* Render from the full action option, including caption and artwork. */
    void (*choice)(FM_MenuId row, const struct FM_ActionOption *, struct Focal_PickerOption *);

    const struct Focalized_LiveVariants *variants;
    unsigned int title;      /* text resource, or 0 to use the menu node's title */
    /* The option with `key` as the card shows it. Its `opens` says the
     * option opens `shift`. Null uses the action's caption as a text chip. */
    void (*option)(FM_MenuId row, uint32_t key, struct Focal_PickerOption *out);
    /* Its artwork alone, for a wheel row; null reads the whole option. */
    void (*visual)(FM_MenuId row, uint32_t key, struct Focal_PickerOption *out);
    unsigned int hints[2];   /* text resources, in the footer's order; 0s for none */
    /* OK and RIGHT open it from an option that `opens`, when set. */
    const struct Focal_ShiftGrid *shift;
    int (*temperature)(FM_MenuId row, uint32_t key,
                       struct Focalized_WhiteBalanceTemperature *out);
    /* BACK keeps the previewed choice instead of restoring it. */
    unsigned char accept_on_back;
    /* The stock wheel marks the focused choice without a separate saved checkmark. */
    unsigned char focus_marker_only;
    /* The wheel as the X Processor 4 bodies draw it (LivePicker.h). */
    unsigned char marks;
    /* The option with `key` opens a screen stock draws (CUSTOM WHITE
     * BALANCE): the picker hands it over instead of previewing it, after
     * ending the preview it holds. Null: no option does. */
    int (*hands_off)(FM_MenuId row, uint32_t key);
    /* Show that screen; 0 when it could not be shown. */
    int (*hand_off)(FM_MenuId row, uint32_t key);
    /* Optional editor for an option. It draws in place of the wheel while open. */
    int (*open_editor)(unsigned int key);
    int (*editor)(void);
    /* Optional: 1 once when that editor goes on to `shift`, and its return
     * when BACK leaves the grid it opened. */
    int (*editor_opens_shift)(void);
    void (*editor_resume)(void);
    /* Draw the focused option under the wheel without changing the action. */
    void (*preview_underlay)(uint32_t key);
};

/* The live picker row "row" opens, or 0 when it opens none. */
const struct Focalized_MenuLivePickerBody *Focalized_menuLivePicker(FM_MenuId row);

void Focalized_stockShortcutOption(const struct x70_menu_node *table,
                                    const struct FM_ActionOption *option,
                                    struct Focal_PickerOption *out);

/* Read the shooting picker's presentation for a native setting option. */
int Focalized_stockPickerOption(unsigned int setting, uint32_t key,
                                struct Focal_PickerOption *out);

#endif
