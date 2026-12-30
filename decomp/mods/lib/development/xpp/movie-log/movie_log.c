/* The F-Log words of the live color unit, published through the native color
 * descriptor copier while the camera is in movie mode; still capture keeps
 * the stock shadow and film blocks (README.md). */
#include "fm_event.h"
#include "x70mod.h"
#include "film_live_override.h"
#include "xpp_live_color.h"
#include "../../include/fm_development_movie_log.h"
#include "profile.generated.h"

enum { MOVIE_MODE = 0x2c };

extern char movie_drive[];
X70_SHARED static volatile int movie_log;

void FM_Development_setMovieLog(bool on) { movie_log = on; }

int FM_Development_movieLogActive(void)
{
    return movie_log && (unsigned char)movie_drive[0] == MOVIE_MODE;
}

void FM_Development_refreshMovieLog(void) { (void)film_live_request_refresh(); }

static unsigned int word(unsigned int location, unsigned int stock)
{
    unsigned int i;

    if (!FM_Development_movieLogActive())
        return stock;
    for (i = 0; i < FLOG_WORD_COUNT; ++i)
        if (flog_words[i].location == location)
            return (stock & ~flog_words[i].mask) | flog_words[i].value;
    return stock;
}

static void initialize(void)
{
    static X70_SHARED struct film_live_override_state state;
    static const struct film_live_override policy = {
        .priority = 30, .active = FM_Development_movieLogActive, .word = word};
    (void)film_register_live_override(&policy, &state);
}
FM_ON(FM_BootSettings, initialize);
