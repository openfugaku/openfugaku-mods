#include "fm_event.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_features.h"
#include "x70mod.h"
#include "x70_settings.h"
#include "settings.h"

static const struct FM_ActionChoiceDeclaration animation_choices[] = {
    {"off", 0}, {"on", 1},
};
FM_ACTION(menu_animations, .label = "MENU ANIMATIONS", .value = &menu_animations_enabled,
          FM_CHOICES(animation_choices), .settings = &animation_settings);
FM_MENU(menu_animations, VALUE(menu_animations));
FM_MENU_ATTACH(menu_animations, IN(screen_setup), ORDER(12));
static void start_animation_settings(void) { x70_settings_start(&animation_settings, 300); }
FM_ON(FM_BootScreenOn, start_animation_settings);

/* Shared overlay48 animation and menu state, verified for X-E2 4.11. */
struct menu_animation_state {
    int enabled;
    unsigned int flags;
    unsigned short milliseconds, duration;
    short curve;
    unsigned short padding;
    int mode, repeat;
    unsigned short frame;
    unsigned short clip_x, clip_y, clip_width, clip_height, padding2;
    void (*complete)(void);
};
struct menu_animation_owner {
    unsigned char reserved[0x1bc];
    int active, kind;
};
extern struct menu_animation_state ov48b_callback_state;
extern struct menu_animation_owner overlay_animation_state;
extern int ov48b_advance_animation(void);
extern void ov48b_animate_position(unsigned short);
extern int ov48b_apply_animation(void);
extern void overlay_reset_grid_notice(void);
extern void ov48b_run_animation_update(void);
extern int overlay_begin_grid_notice(int);
extern void overlay_draw_resource_with_callback(int, int, int, int, short,
    unsigned short, short, int, int, short, short, unsigned short,
    unsigned short, int);

/* Diagnostic evidence for the temporary test build. */
volatile unsigned int instant_menu_completions;
volatile unsigned int instant_menu_direct_starts;
volatile unsigned int instant_iso_direct_starts;
volatile unsigned int instant_confirmation_completions;
volatile unsigned int instant_value_list_exits;

void instant_menu_start(int first, int second, int axis, int start, short end,
    unsigned short milliseconds, short curve, int mode, int repeat,
    short clip_x, short clip_y, unsigned short clip_width,
    unsigned short clip_height, int completion)
{
    if (FM_MenuAnimations_reduceMotion() && overlay_animation_state.active == 7 &&
        overlay_animation_state.kind == 7 && first == 1 && second == 2 &&
        axis == 1 && start == 0 && end == 0 && milliseconds == 0x118 &&
        curve == 0 && mode == 1 && repeat == 0 && completion != 0) {
        instant_confirmation_completions++;
        ((void (*)(void))completion)();
        return;
    }
    /* The value list's owner state differs per body (X70: 1/2 opening,
     * 1/3 closing; X100T 1.11: 1/1 and 3/1); the call itself is the same. */
    if (FM_MenuAnimations_reduceMotion() &&
        overlay_animation_state.active == 1 &&
        overlay_animation_state.kind == FM_MENU_ANIMATIONS_ISO_OPEN_KIND && first == 1 && second == 1 &&
        axis == 1 && start == 0x1a4 && end == 0 && milliseconds == 0xf0 &&
        repeat == 0 && completion == (int)overlay_reset_grid_notice) {
        instant_iso_direct_starts++;
        overlay_reset_grid_notice();
        return;
    }
    if (FM_MenuAnimations_reduceMotion() &&
        overlay_animation_state.active == FM_MENU_ANIMATIONS_ISO_EXIT_ACTIVE &&
        overlay_animation_state.kind == FM_MENU_ANIMATIONS_ISO_EXIT_KIND && first == 1 && second == 1 &&
        axis == 1 && start == 0 && end == 0x1a4 && milliseconds == 0x78 &&
        curve == -2 && mode == 1 && repeat == 0 &&
        completion == (int)overlay_reset_grid_notice) {
        instant_value_list_exits++;
        overlay_reset_grid_notice();
        return;
    }
    if (FM_MenuAnimations_reduceMotion() && overlay_animation_state.active == 4 &&
        overlay_animation_state.kind == 5 && first == 1 && second == 1 &&
        axis == 1 && start == 0x26c && end == 0 && repeat == 0 &&
        completion == (int)overlay_reset_grid_notice) {
        instant_menu_direct_starts++;
        overlay_reset_grid_notice();
        return;
    }
    overlay_draw_resource_with_callback(first, second, axis, start, end,
        milliseconds, curve, mode, repeat, clip_x, clip_y, clip_width,
        clip_height, completion);
}

FM_HOOK_CALL(overlay_begin_grid_notice, overlay_draw_resource_with_callback, 1, instant_menu_start);

int instant_menu_advance(void)
{
    struct menu_animation_state *animation = &ov48b_callback_state;
    struct menu_animation_owner *owner = &overlay_animation_state;
    if (FM_MenuAnimations_reduceMotion() && animation->enabled && animation->flags == 1 && animation->repeat == 0 &&
        animation->frame > 0 && animation->frame < animation->duration && owner->active == 4 &&
        (owner->kind == 5 || owner->kind == 6) &&
        animation->complete == overlay_reset_grid_notice) {
        void (*complete)(void) = animation->complete;
        int updated;
        ov48b_animate_position(animation->duration);
        updated = ov48b_apply_animation();
        instant_menu_completions++;
        complete();
        return updated;
    }
    return ov48b_advance_animation();
}

FM_HOOK_CALL(ov48b_run_animation_update, ov48b_advance_animation, 1, instant_menu_advance);

FM_FEATURE("MENU ANIMATIONS");
