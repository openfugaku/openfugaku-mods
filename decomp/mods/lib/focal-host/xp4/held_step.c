#include "include/target/fm_focal_host_held_step.h"
#include "x70_menu.h"

static void (*volatile held)(void);

static int queue_full(int result) { return result == -5 || result == -16; }

void FM_FocalHostXp4_postHeldStep(void)
{
    void (*step)(void);
    if (!held) return;
    step = __sync_lock_test_and_set(&held, 0);
    if (step && x70_menu_post(step)) held = step;
}

int FM_FocalHostXp4_postStep(void (*step)(void))
{
    int result;
    FM_FocalHostXp4_postHeldStep();
    result = x70_menu_post(step);
    if (!result || !queue_full(result)) return result;
    return __sync_bool_compare_and_swap(&held, 0, step) || held == step ? 0 : result;
}
