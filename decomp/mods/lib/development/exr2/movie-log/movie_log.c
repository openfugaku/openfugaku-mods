/* The live film bank carries the F-Log words while the camera is in movie
 * mode (README.md). Its input gain is unity, so the dynamic range is held at
 * DR100, and the exposure is offset for the curve's middle gray. */
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "film_live_override.h"
#include "film_live_bank.h"
#include "../../include/fm_development_movie_log.h"
#include "ui/record/ui_input_settings.h"
#include "exposure.generated.h"
#include "f_log_processing.generated.h"
#include "profile.generated.h"

enum { MOVIE_MODE = 0x2c };

extern struct shared_ui_input_settings ui_input_settings;
/* The UI task writes it and the live publisher reads it, on another core. */
X70_SHARED static volatile int movie_log;
int FM_Development_movieLogStatus;

void FM_Development_setMovieLog(bool on)
{
    movie_log = on;
    __asm__ volatile("dmb" ::: "memory");
}

int FM_Development_movieLogActive(void)
{
    return movie_log && ui_input_settings.record_mode == MOVIE_MODE;
}

void FM_Development_refreshMovieLog(void)
{
    if (ui_input_settings.record_mode == MOVIE_MODE)
        ui_apply_available_dynamic_range(ui_input_settings.record_mode);
    image_register_restore_hardware_stages(0,
        (1u<<17) | (1u<<18) | (1u<<20) | (1u<<21) | (1u<<22) | (1u<<24) | (1u<<27) | (1u<<29));
}

static unsigned int word(unsigned int location, unsigned int stock)
{
    unsigned int i;
    for (i = 0; i < sizeof(f_log_processing)/sizeof(f_log_processing[0]); ++i)
        if (location == FILM_LIVE_BANK_START + f_log_processing[i].offset)
            return (stock & ~f_log_processing[i].mask) | f_log_processing[i].value;
    for (i = 0; i < sizeof(x70_flog_words)/sizeof(x70_flog_words[0]); ++i)
        if (location == FILM_LIVE_BANK_START + x70_flog_words[i].offset)
            return (stock & ~x70_flog_words[i].mask) | x70_flog_words[i].value;
    return stock;
}

static int dynamic_range(int requested, int *effective)
{
    (void)requested;
    if (!FM_Development_movieLogActive()) return 0;
    *effective = 1;
    return 1;
}

/* `record_mode` is the queued snapshot's: live view may already have left it. */
static int exposure_compensation(int record_mode, int requested, int *effective)
{
    if (!movie_log || record_mode != MOVIE_MODE) return 0;
    *effective = requested + F_LOG_EXPOSURE_COMPENSATION_CENTI_EV;
    return 1;
}

static void initialize(void)
{
    static X70_SHARED struct film_live_override_state state;
    static const struct film_live_override policy = {
        .priority = 20, .active = FM_Development_movieLogActive, .word = word,
        .dynamic_range = dynamic_range, .exposure_compensation = exposure_compensation};
    FM_Development_movieLogStatus = film_register_live_override(&policy, &state);
}
FM_ON(FM_BootSettings, initialize);
