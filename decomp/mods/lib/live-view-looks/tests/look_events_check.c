#include "fm_live_view_looks.h"
#include <assert.h>

struct x70_chrome_config { int effect; };
struct x70_tone_settings { int vignette; };

static int changes, asked;
static int chrome_result = 1, tone_result = 1;

static void look_changed(void)
{
    ++changes;
}
FM_ON(FM_LiveViewLookChanged, look_changed);

static void look_asked(const struct FM_LiveViewLookAsked *ask)
{
    ++asked;
    *ask->chrome_key = 0x11;
    *ask->has_chrome = chrome_result;
    *ask->tone_mono = 1;
    *ask->tone_key = 0x22;
    *ask->has_tone = tone_result;
}
FM_ON(FM_LiveViewLookAsked, look_asked);

int main(void)
{
    struct x70_chrome_config chrome = {0};
    struct x70_tone_settings tone = {0};
    unsigned int chrome_key = 0, tone_key = 0;
    int chrome_has = 0, tone_has = 0, tone_mono = 0;
    const struct FM_LiveViewLookAsked ask = {
        &chrome, &chrome_key, &chrome_has, &tone, &tone_mono, &tone_key, &tone_has,
    };
    FM_LiveViewLookChanged_emit();
    assert(changes == 1);
    FM_LiveViewLookAsked_emit(&ask);
    assert(asked == 1 && chrome_has == 1 && tone_has == 1 && chrome_key == 0x11 &&
           tone_key == 0x22 && tone_mono == 1);
    chrome_result = 0;
    tone_result = 0;
    FM_LiveViewLookAsked_emit(&ask);
    assert(asked == 2 && chrome_has == 0 && tone_has == 0);
    return 0;
}
