/* One sensor capture, one development per bracket frame. The stock FILM
 * SIMULATION BKT plan clones the reference capture twice; each clone here
 * gets its slot's film and custom setting. The stock processing group holds
 * three frames, so CURRENT SETTINGS plus two slots is the bracket. */
#include "api.h"
#include "fm_event.h"
#include "fm_features.h"
#include "x70mod.h"
#include <string.h>
#include "../recipes/recipes.h"
#include "x70_still_passes.h"
#include "custom_settings_bkt.h"

/* Set while the CUSTOM SETTINGS BKT drive mode is the selected mode; stock
 * FILM SIMULATION BKT keeps its three frames. */
X70_SHARED int FM_customSettingsBkt_drive;

/* The frame count for the next shot: CURRENT SETTINGS plus the filled
 * slots, at most the stock group of three. */
unsigned int FM_customSettingsBkt_frames(void)
{
    int count, frame, slot;
    if (!FM_customSettingsBkt_drive) return 3;
    count = FM_customSettingsBkt_frameCount();
    for (frame = 1; frame < count; ++frame) {
        slot = FM_customSettingsBkt_frameSlot((unsigned int)frame);
        if (slot > 0 && !FM_customSettingsBkt_slotSettings(slot)) return 1;
    }
    if (count < 1) count = 1;
    return (unsigned int)(count > 3 ? 3 : count);
}

#define STATE_HANDLES 0x40a0
#define STATE_SETTINGS 0x4094
#define STATE_WORK 0x4098
#define STATE_TEMPLATE 0x409c
#define STATE_DIMENSION 0x4848
extern unsigned char record_controller_state[];
extern unsigned char ui_input_settings[];
struct record_snapshot_option_pair { int first[3]; int second[2]; };
extern struct record_snapshot_option_pair record_snapshot_options;
/* The stock handle configuration reads a settings snapshot, not the live
 * input block. One apply at a time on the capture path. */
static unsigned char settings_snapshot[0x73c];
static unsigned char base_snapshot[0x73c];
/* Diagnostics for the capture guide: the stock settings pointer, our live
 * input settings and the requested handle count. */
X70_SHARED unsigned int FM_customSettingsBkt_probe[4];

void FM_customSettingsBkt_allocate_handles(unsigned int requested)
{
    unsigned int frame, count;
    struct record_snapshot_option_pair options;
    int slot;
    const unsigned char *prepared;
    FM_customSettingsBkt_probe[3] = *(volatile unsigned char *)(record_controller_state + 0x40b4);
    record_allocate_capture_handles(requested);
    FM_customSettingsBkt_probe[0] = *(unsigned int *)(record_controller_state + STATE_SETTINGS);
    FM_customSettingsBkt_probe[1] = (unsigned int)ui_input_settings;
    FM_customSettingsBkt_probe[2] = requested;
    if (!FM_customSettingsBkt_drive) return;
    if (!*(void **)(record_controller_state + STATE_SETTINGS)) return;
    memcpy(base_snapshot, *(void **)(record_controller_state + STATE_SETTINGS), sizeof base_snapshot);
    options = record_snapshot_options;
    count = FM_customSettingsBkt_frames();
    for (frame = 1; frame < count; ++frame) {
        void *handle;
        slot = FM_customSettingsBkt_frameSlot(frame);
        prepared = slot > 0 ? FM_customSettingsBkt_slotSettings(slot) : 0;
        if (!prepared) continue;
        handle = *(void **)(record_controller_state + STATE_HANDLES + 4 * frame);
        if (!handle) continue;
        memcpy(settings_snapshot, prepared, sizeof settings_snapshot);
        record_apply_handle_configuration((int)settings_snapshot,
            *(int *)(record_controller_state + STATE_WORK),
            (int)options.first, (int)options.second,
            (unsigned char)conversion_read_value_0d(),
            *(int *)(record_controller_state + STATE_DIMENSION),
            configuration_read_65c(), configuration_read_678(),
            configuration_read_664());
        rec_merge_work_resources((struct rec_work_resources *)handle,
            *(struct rec_work_resources **)(record_controller_state + STATE_TEMPLATE), 0);
    }
    record_apply_handle_configuration((int)base_snapshot,
        *(int *)(record_controller_state + STATE_WORK),
        (int)options.first, (int)options.second,
        (unsigned char)conversion_read_value_0d(),
        *(int *)(record_controller_state + STATE_DIMENSION),
        configuration_read_65c(), configuration_read_678(),
        configuration_read_664());
}

static unsigned char clone_saved_settings[0x73c];
static unsigned char clone_saved_input[0x73c];
/* Still runs developed in the current bracket series (see run_capture). */
X70_SHARED static unsigned int bracket_runs;

static void clone_with(unsigned int index)
{
    void *capture;
    int slot = FM_customSettingsBkt_frameSlot(index);
    int film = slot > 0 ? FM_customSettingsBkt_slotFilm(slot) : -1;
    const unsigned char *prepared = slot > 0 ? FM_customSettingsBkt_slotSettings(slot) : 0;
    void *settings = *(void **)(record_controller_state + STATE_SETTINGS);
    if (prepared && settings) {
        memcpy(clone_saved_settings, settings, sizeof clone_saved_settings);
        memcpy(clone_saved_input, ui_input_settings, sizeof clone_saved_input);
        memcpy(settings, prepared, sizeof clone_saved_settings);
        memcpy(ui_input_settings, prepared, sizeof clone_saved_input);
    }
    record_current_clone_reference_capture();
    if (prepared && settings) {
        memcpy(settings, clone_saved_settings, sizeof clone_saved_settings);
        memcpy(ui_input_settings, clone_saved_input, sizeof clone_saved_input);
    }
    capture = record_current_capture(record_current_selected_capture_index(0));
    if (film >= 0) *(unsigned int *)((unsigned char *)capture + 0x50c) = (unsigned int)film;
}

/* Replaces the first stock clone call. Stock FILM SIMULATION BKT advances
 * its three film values here; a custom frame must use its own slot film. */
void FM_customSettingsBkt_clone_first(void)
{
    if (!FM_customSettingsBkt_drive) {
        record_current_clone_reference_capture();
        return;
    }
    bracket_runs = 0;
    if (FM_customSettingsBkt_frames() <= 1) return;
    clone_with(1);
}

/* Replaces the second stock clone call: the original capture and the first
 * clone already exist, so this makes the last one. */
void FM_customSettingsBkt_clone_frames(void)
{
    unsigned int index;
    for (index = 2; index != FM_customSettingsBkt_frames(); ++index)
        clone_with(index);
}

unsigned int FM_customSettingsBkt_finish_count(unsigned int stock)
{
    return FM_customSettingsBkt_drive ? FM_customSettingsBkt_frames() : stock;
}

unsigned int FM_customSettingsBkt_plane_count(void)
{
    return FM_customSettingsBkt_frames();
}

/* Stock develops a bracket's frames one at a time, in capture order, each
 * through one still run (fm_still_run_events.h). The compression stage's
 * capture number cannot key them: stock starts a frame's run from the
 * metadata task (metadata_start_compression, called by stream_dispatch_job
 * 0x01ccdaf4) and records its capture number later, in the REC background
 * task's compression stage (0x011beba4, record_prepare_capture_compression),
 * and the frames share two planes. Count the series' runs instead. */
X70_SHARED unsigned int FM_customSettingsBkt_developmentProbe[8];
X70_SHARED unsigned int FM_customSettingsBkt_developmentTrace[32];

static unsigned int run_capture(const struct FM_StillRunStarting *starting)
{
    if (starting->encoded_again || bracket_runs >= FM_customSettingsBkt_frames()) return 0;
    return ++bracket_runs;
}

static void development_apply(const struct FM_StillRunStarting *starting)
{
    unsigned int capture, frame;
    const struct recipe *recipe = 0;
    unsigned int total, result = 0;
    if (!FM_customSettingsBkt_drive || FM_FEATURE_HIDDEN()) return;
    capture = run_capture(starting);
    total = FM_customSettingsBkt_developmentProbe[0]++;
    FM_customSettingsBkt_developmentProbe[6] = (unsigned int)starting->pixels;
    if (capture) {
        ++FM_customSettingsBkt_developmentProbe[1];
        frame = capture - 1;
        recipe = FM_customSettingsBkt_frameRecipe(frame);
        if (recipe) {
            result = (unsigned int)recipes_development_begin(recipe);
            if (!result) ++FM_customSettingsBkt_developmentProbe[2];
        }
    }
    if (total < 8) {
        unsigned int entry = 1 + 4 * total;
        FM_customSettingsBkt_developmentTrace[entry] = (unsigned int)starting->pixels;
        FM_customSettingsBkt_developmentTrace[entry + 1] = capture;
        FM_customSettingsBkt_developmentTrace[entry + 2] = (unsigned int)recipe;
        FM_customSettingsBkt_developmentTrace[entry + 3] = result;
    }
}

static void development_restore(const struct FM_StillRunFinished *finished)
{
    (void)finished;
    if (recipes_development_active()) {
        (void)recipes_development_end();
        ++FM_customSettingsBkt_developmentProbe[3];
    }
}

FM_ON(FM_StillRunStarting, development_apply);
FM_ON(FM_StillRunFinished, development_restore);

FM_HOOK_BL((unsigned int)&record_current_prepare_capture_operation + 0x128,
            FM_customSettingsBkt_clone_first);
FM_HOOK_BL((unsigned int)&record_current_prepare_capture_operation + 0x12c,
            FM_customSettingsBkt_clone_frames);
/* After the stock plan allocates its work resources, give each development
 * its slot's whole custom setting. Frame 0 keeps the live settings. */
FM_HOOK_CALL(record_select_capture_handles, record_allocate_capture_handles, 1,
              FM_customSettingsBkt_allocate_handles);
