#include <stdint.h>
#include "fm_event.h"
#include "fm_still_passes.h"
#include "api.h"
#include "x70mod.h"
#include "../include/fm_film_exr2.h"
#include "ui/record/ui_input_settings.h"
#include "fm_ui_input.h"
extern struct shared_ui_input_settings ui_input_settings;
X70_SHARED static int stills_film, have_stills_film;
void ui_input_select_backup(int index);

static void resolve_selection(int value,int *out)
{
    FM_FilmId film;
    *out=value;
    if (ui_input_settings.record_mode==0x2c && FM_FilmEngine_askMovie((unsigned int)value,&film)) *out=(int)film;
}
void film_movie_publish_fsim(int value)
{
    int effective;
    resolve_selection(value,&effective);
    ui_input_set_fsim(effective);
}
void film_movie_publish_stills_fsim(int value)
{
    stills_film=value;
    have_stills_film=1;
    if (ui_input_settings.record_mode!=0x2c) {
        ui_input_set_fsim(value);
    } else film_movie_publish_fsim(value);
}
static void before_mode(int previous, int mode)
{
    if (previous!=0x2c && mode==0x2c) {
        stills_film=FM_UI_INPUT(fsim);
        have_stills_film=1;
    }
}
/* Stock restores the mode before the code a subscriber reaches is loaded: nobody is told until ScreenOn. */
static void (*told)(int previous, int mode);
static void tell(int previous, int mode)
{
    FM_FilmMovieModeChanged_emit(&(struct FM_FilmMovieModeChanged){previous == 0x2c, mode == 0x2c});
}
static void started(void)
{
    told = tell;
    if (ui_input_settings.record_mode == 0x2c) tell(0, 0x2c);
}
FM_ON(FM_BootScreenOn, started);
static void after_mode(int previous, int mode)
{
    if (previous == 0x2c) {
        if (mode == 0x2c) return;
        if (have_stills_film && FM_FilmEngine_hasMovieSource()) ui_input_set_fsim(stills_film);
    } else if (mode != 0x2c) {
        return;
    }
    if (told) told(previous, mode);
}
void film_movie_publish_record_mode(int mode)
{
    int previous=ui_input_settings.record_mode;
    before_mode(previous,mode);
    ui_input_set_record_mode(mode);
    after_mode(previous,ui_input_settings.record_mode);
}
void film_movie_select_backup(int index)
{
    /* The swap's mode is read after it: the backup snapshot's offset is the
     * body's struct size (X70 0x73c, X100T 0x728). The still film is taken
     * before it, for a swap into movie mode. */
    int previous=ui_input_settings.record_mode;
    int film=FM_UI_INPUT(fsim);
    ui_input_select_backup(index);
    if (previous!=0x2c && ui_input_settings.record_mode==0x2c) {
        stills_film=film;
        have_stills_film=1;
    }
    after_mode(previous,ui_input_settings.record_mode);
}
void film_movie_restore_snapshot(void *destination, const void *source)
{
    int previous=ui_input_settings.record_mode;
    ui_copy_input_snapshot(destination,source);
    after_mode(previous,ui_input_settings.record_mode);
}
bool FM_FilmExr2_hasMovie(void) { return true; }
void FM_FilmEngine_refreshMovie(void)
{
    if (ui_input_settings.record_mode!=0x2c) return;
    ui_apply_available_fsim(ui_input_settings.record_mode);
    ui_apply_record_params_after_avout();
}

FM_HOOK_CALL(ui_apply_available_fsim, ui_input_set_fsim, 1, film_movie_publish_fsim);
FM_HOOK_CALL(ui_reconcile_record_setting_availability, ui_input_set_fsim, 1, film_movie_publish_fsim);
FM_HOOK_CALL(ui_initialize_record_settings, ui_input_set_fsim, 1, film_movie_publish_stills_fsim);
FM_HOOK_CALL(ui_apply_setting, ui_input_set_fsim, 1, film_movie_publish_stills_fsim);
FM_HOOK_CALL(ui_apply_record_mode_settings, ui_input_set_record_mode, 1, film_movie_publish_record_mode);
FM_HOOK_CALL(ui_prepare_record_mode_settings, ui_input_set_record_mode, 1, film_movie_publish_record_mode);
/* 00902ac4: EBFFFFDB BL ui_input_select_backup, the memcpy-based mode restore. */
FM_HOOK_CALL(ui_input_swap_state, ui_input_select_backup, 1, film_movie_select_backup);

/* 0104ede0: EBE2AA4C BL ui_copy_input_snapshot restores the saved movie input. */
FM_HOOK_CALL(ui_restore_input_snapshot_after_eddc_override, ui_copy_input_snapshot, 1, film_movie_restore_snapshot);
