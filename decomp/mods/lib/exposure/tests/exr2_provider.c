/* The X-E2S part with stock's side of its calls. */
#include "../exr2/movie_shutter.c"
#include "provider.h"
#include <stdlib.h>

__typeof__(ui_input_settings) ui_input_settings;
static struct { unsigned char before[0x136]; unsigned short f_number; } display;
__typeof__(ov48u_record_state) ov48u_record_state = (void *)&display;
static int fixed_iso, light;

int ui_setting_get_current_profile_value_forward(int setting, int profile)
{
    (void)profile;
    return setting == SETTING_MOVIE_ISO ? fixed_iso : -1;
}
void adjustment_copy_auxiliary_profile_keys(struct ProfileKeyPair *keys, int profile, int selector)
{
    (void)profile, (void)selector;
    keys->second = 1;
}
unsigned int configuration_read_byte_wrapper(unsigned int key) { return key == 1 ? GAIN_LIMIT / 10 : 0; }
void profile_set_shared_signed_word2a0(int handle, int value) { (void)handle; light = value; }

/* Stock's choice stands: the wrapper changes it after this. */
int adjustment_apply_profile_selection_policy(int profile, unsigned int item, int level, unsigned int upper,
    short *tv, short *gain, int remaining, int compensation, unsigned int kind, int option, int force_policy,
    int forced, int mode, int final_selector, int override, int policy, int alternate, int initial_selector,
    int state, int tail, unsigned short *code, unsigned char *selected)
{
    (void)profile, (void)item, (void)level, (void)upper, (void)tv, (void)gain, (void)remaining, (void)compensation,
    (void)kind, (void)option, (void)force_policy, (void)forced, (void)mode, (void)final_selector, (void)override,
    (void)policy, (void)alternate, (void)initial_selector, (void)state, (void)tail, (void)code, (void)selected;
    return 0;
}

static void apply(const struct stock *stock)
{
    static const int modes[] = {33, 34, 35, 36, 0x2c}, rates[] = {24, 25, 30, 50, 60};
    unsigned int i;
    ui_input_settings.record_mode = modes[stock->mode];
    ui_input_settings.iso = fixed_iso = stock->fixed_iso;
    ui_input_settings.movie_fps_word = 0;
    for (i = 0; i < sizeof rates / sizeof *rates; ++i)
        if (rates[i] == stock->frame_rate) ui_input_settings.movie_fps_word = i + 1;
}

void provider_decide(const struct stock *stock, short *tv, short *gain)
{
    unsigned short code = 0;
    unsigned char selected = 0;
    apply(stock);
    solver_shutter(0, 0, 0, 0, tv, gain, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, &code, &selected);
    /* Stock's refresh passes the held row through the hook again. Its hold
     * owes nothing, and must not put that in place of the solver's. */
    movie_shutter(0, 0, 0, 0, tv, gain, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, &code, &selected);
}

/* Tv - gain - corrections + Av is the same at any aperture. */
void provider_publish(const struct stock *stock, int need)
{
    const int value = need + FM_Exposure_apertureValue(stock->f_number) - LIVE_TO_MOVIE;
    apply(stock);
    display.f_number = stock->f_number;
    published(0, value);
    if (light != value) abort();
}
