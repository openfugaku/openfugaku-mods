#include <assert.h>
#include "fm_setting_bracket.h"

int main(void)
{
    const unsigned char slots[] = {3, 0, 8, 7, 1, 2};
    struct FM_BracketSettings plan = FM_SettingBracket_plan(true, slots, 2, 7);
    assert(plan.on && plan.count == 2);
    assert(plan.later[0] == 2 && plan.later[1] == FM_BRACKET_SHOT_SETTINGS);
    for (int i = 2; i < FM_BRACKET_MAX_LATER; ++i)
        assert(plan.later[i] == FM_BRACKET_SHOT_SETTINGS);
    /* More frames than a shot has, and a custom setting the body lacks. */
    plan = FM_SettingBracket_plan(false, slots, 6, 7);
    assert(!plan.on && plan.count == FM_BRACKET_MAX_LATER);
    assert(plan.later[2] == FM_BRACKET_SHOT_SETTINGS && plan.later[3] == 6 && plan.later[4] == 0);
    return 0;
}
