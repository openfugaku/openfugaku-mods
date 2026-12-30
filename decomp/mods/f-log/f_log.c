/* F-Log RECORDING: movies in F-Log, photos as they were. The curve, matrix
 * and exposure are lib/development's; this mod keeps the choice, asks for
 * PROVIA under the log and names the recording's mode in its metadata. */
#include "f_log.h"
#include "fm_action_declare.h"
#include "fm_development_movie_log.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_films.h"
#include "fm_menu_declare.h"
#include "fm_movie_metadata.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "../lib/settings/generated/f_log.generated.h"

#if FM_DEVELOPMENT_MOVIE_LOG
#ifdef FM_XT20_STOCK_MENU
#define F_LOG_LABEL "F-LOG RECORDING"
#else
#define F_LOG_LABEL "F-Log RECORDING"
#endif

FM_FEATURE("F-LOG RECORDING");

FM_NATIVE_SETTINGS_SHARED volatile int f_log_enabled;
FM_NATIVE_SETTINGS_SHARED volatile unsigned int f_log_requested, f_log_completed;
FM_NATIVE_SETTINGS_SHARED volatile int f_log_request_status;
FM_NATIVE_SETTINGS_SHARED static int requested_enabled;

bool f_log_on(void)
{
    return f_log_enabled && !FM_FEATURE_HIDDEN();
}

void f_log_set_enabled(int enabled)
{
    f_log_enabled = !!enabled;
    FM_Development_setMovieLog(f_log_on());
}

/* ---- When it shows. ---- */

/* Stock movie entry can retain the running live pipeline instead of copying
 * the full parameter bank after the mode changes. Queue the refresh on the UI
 * task after either side of the still/movie transition is published. */
int f_log_mode_refresh_status;
static void movie_mode_changed(const struct FM_FilmMovieModeChanged *event)
{
    (void)event;
    if (f_log_on())
        f_log_mode_refresh_status = x70_menu_post(FM_Development_refreshMovieLog);
}
FM_ON(FM_FilmMovieModeChanged, movie_mode_changed);

static void features_changed(void)
{
    FM_Development_setMovieLog(f_log_on());
    (void)x70_menu_post(FM_Development_refreshMovieLog);
}
FM_ON(FM_FeaturesChanged, features_changed);

/* ---- The recording. ---- */

static bool blocks_film(void) { return f_log_on(); }

static bool select_film(unsigned int stored, FM_FilmId *film)
{
    (void)stored;
    if (!f_log_on()) return false;
    *film = 0; /* PROVIA */
    return true;
}

static void f_log_ask_for_film(void)
{
    FM_NATIVE_SETTINGS_SHARED static FM_FilmMovieRequest request = {
        .priority = 20, .select = select_film, .blocked = blocks_film, .blocked_text = "FORCED F-LOG"
    };
    (void)FM_Films_requestMovie(&request);
}
FM_ON(FM_BootScreenOn, f_log_ask_for_film);

static void recording_asked(const struct FM_MovieRecordingQuery *query)
{
    if (f_log_on()) *query->f_log = true;
}
FM_ON(FM_MovieRecordingQuery, recording_asked);

/* ---- The row and its preference. ---- */

static int decode(const char *text, int length)
{
    settings_f_log_t candidate;
    if (json_parse_settings_f_log_with_len(text, length, &candidate)) return -22;
    f_log_set_enabled(candidate.recording);
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    settings_f_log_t current;
    current.recording = f_log_enabled != 0;
    return json_emit_settings_f_log(&current, 0, writer);
}

static void settings_applied(int used)
{
    (void)used;
    FM_Films_movieRequestChanged();
    (void)x70_menu_post(FM_Development_refreshMovieLog);
}

static char settings_buffer[128];
FM_NATIVE_SETTINGS_SECTION(f_log_settings, WHEN_READY, "f_log",
                           decode, encode, settings_buffer, sizeof settings_buffer, settings_applied);

extern const struct x70_menu_item f_log_recording_item;
static const struct FM_ActionChoiceDeclaration choices[] = {{"OFF", 0}, {"ON", 1}};
static void changed(uint32_t item, int value)
{
    (void)item;
    f_log_set_enabled(value);
    FM_Films_movieRequestChanged();
    FM_Development_refreshMovieLog();
    (void)x70_menu_redraw_after_choice_close(&f_log_recording_item);
}
FM_ACTION(f_log_recording, .label = F_LOG_LABEL, .value = &f_log_enabled,
          FM_CHOICES(choices), .changed = changed, .settings = &f_log_settings);
FM_MENU(f_log_recording, VALUE(f_log_recording));
FM_MENU_ATTACH(f_log_recording, IN(movie));

/* ---- The USB entry. ---- */

static void apply_requested(void)
{
    f_log_set_enabled(requested_enabled);
    FM_Development_refreshMovieLog();
    f_log_request_status = 0;
    __sync_synchronize();
    f_log_completed = f_log_requested;
}

__attribute__((section(".text.x70mod_runtime")))
unsigned int f_log_request_enabled(unsigned int enabled)
{
    unsigned int sequence;
    if (f_log_requested != f_log_completed) return 0;
    sequence = f_log_requested + 1;
    if (!sequence) sequence = 1;
    requested_enabled = !!enabled;
    f_log_request_status = 0;
    f_log_requested = sequence;
    __sync_synchronize();
    f_log_request_status = x70_menu_post(apply_requested);
    if (f_log_request_status) f_log_completed = sequence;
    /* Return 1 selects asynchronous USB completion in stock firmware. */
    return 0;
}
#endif
