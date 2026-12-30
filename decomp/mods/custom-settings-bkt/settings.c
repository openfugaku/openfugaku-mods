/* The four bracketing slots are references to custom setting files. They live
 * in FUJIMOD/SETTINGS.JSN and are cleared when the referenced file disappears
 * or is hidden. */
#include "fm_work.h"
#include "fm_menu_events.h"
#include <string.h>
#include "fm_event.h"
#include "fm_cardio_events.h"
#include "fm_cardio.h"
#include "x70mod.h"
#include "x70_settings.h"
#include "x70_spare_memory.h"
#include "../recipes/recipes.h"
#include "../lib/settings/generated/custom_settings_bkt.generated.h"
#include "custom_settings_bkt.h"

struct FM_CustomSettingsBkt_State FM_customSettingsBkt_state;
extern unsigned char ui_input_settings[];
/* Stock's post-apply refresh: copies the profile's values into the input
 * block the capture request is built from. The recipe scope restores both. */
extern void ui_caller_0107f668_helper_3(void);
X70_SHARED int FM_customSettingsBkt_prefetched;
/* Each slot's recipe applied once, so capture never needs the one-file
 * working decode slot to hold several recipes at the same time. The applied
 * input snapshot and the recipe itself stay together: the recipes cache is
 * not guaranteed to keep four arbitrary files resident. Leased only while
 * CUSTOM SETTINGS BKT is the drive mode. */
struct slot_storage { unsigned char settings[0x73c]; struct recipe recipe; };
#define SLOT_SETTINGS_BYTES (FM_CUSTOM_SETTINGS_BKT_SLOTS * sizeof(struct slot_storage))
X70_SHARED static struct slot_storage *slot_settings;
X70_SHARED unsigned int FM_customSettingsBkt_slotStorage;
X70_SHARED static unsigned char slot_ready[FM_CUSTOM_SETTINGS_BKT_SLOTS];
/* The slot's file was read since the slot was invalidated. */
X70_SHARED static unsigned char slot_requested[FM_CUSTOM_SETTINGS_BKT_SLOTS];
X70_SHARED static int slot_film[FM_CUSTOM_SETTINGS_BKT_SLOTS];

static char buffer[512];
static int loading;

static int save_requested(void)
{
    if (!FM_customSettingsBkt_settings.registered) return 0;
    struct FM_NativeSettingsTicket ticket = {0};
    FM_NativeSettingsRequestSave(&FM_customSettingsBkt_settings, &ticket);
    const struct FM_SettingsTicketResult result = FM_NativeSettingsAskTicket(&ticket);
    FM_NativeSettingsReleaseTicket(&ticket);
    return result.state == FM_SETTINGS_SAVE_PENDING || result.state == FM_SETTINGS_SAVE_SAVED;
}

static int slot_index(const char *file)
{
    int index;
    if (!file || !file[0] || !recipes_status.ready) return -1;
    index = recipes_find_file(file);
    if (index < 0 || index >= recipes_status.count) return -1;
    if (recipes_is_hidden(index) || !recipes_catalog_file(index)) return -1;
    return index;
}

const unsigned char *FM_customSettingsBkt_slotSettings(int slot)
{
    if (!slot_settings || slot < 1 || slot > FM_CUSTOM_SETTINGS_BKT_SLOTS ||
        !slot_ready[slot - 1]) return 0;
    __sync_synchronize();
    return slot_settings[slot - 1].settings;
}

const struct recipe *FM_customSettingsBkt_slotRecipe(int slot)
{
    if (!slot_settings || slot < 1 || slot > FM_CUSTOM_SETTINGS_BKT_SLOTS ||
        !slot_ready[slot - 1]) return 0;
    __sync_synchronize();
    return &slot_settings[slot - 1].recipe;
}

int FM_customSettingsBkt_slotFilm(int slot)
{
    return slot >= 1 && slot <= FM_CUSTOM_SETTINGS_BKT_SLOTS && slot_ready[slot - 1]
        ? slot_film[slot - 1] : -1;
}

static void invalidate_slot(int slot)
{
    slot_ready[slot] = slot_requested[slot] = 0;
    slot_film[slot] = -1;
}

static void resync_run(void);
FM_WORK_DEFINE(resync, resync_run, FM_PHASE_OVERLAYS);
static void prefetch_run(void);
FM_WORK_DEFINE(prefetch, prefetch_run, FM_PHASE_OVERLAYS);

void FM_customSettingsBkt_resync(void)
{
    int slot, dirty = 0;
    /* The custom setting catalog is built on the card boot after ours. */
    if (!recipes_status.ready) {
        (void)FM_Work_scheduleAfter(&resync, 100);
        return;
    }
    for (slot = 0; slot != FM_CUSTOM_SETTINGS_BKT_SLOTS; ++slot) {
        const char *file = FM_customSettingsBkt_state.file[slot];
        int index = slot_index(file);
        FM_customSettingsBkt_state.index[slot] = index;
        if (file[0] && index < 0) {
            FM_customSettingsBkt_state.file[slot][0] = 0;
            dirty = 1;
        }
    }
    FM_customSettingsBkt_state.generation = recipes_status.generation;
    FM_customSettingsBkt_state.ready = 1;
    if (dirty && !loading && FM_customSettingsBkt_settings.registered)
        FM_NativeSettingsRequestSave(&FM_customSettingsBkt_settings, 0);
}

void FM_customSettingsBkt_driveChanged(int active)
{
    int slot;
    const int changed = FM_customSettingsBkt_drive != active;
    FM_customSettingsBkt_drive = active;
    if (changed) FM_MenuChanged_emit();
    if (active) {
        if (!slot_settings) {
            FM_MEMORY_PLAN(slots, "custom-settings-bkt/slots", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES,
                           "drive=CUSTOM-SETTINGS-BKT", FM_PLAN_DEVICE, SLOT_SETTINGS_BYTES, 32, 1);
            slot_settings = FM_PLAN_RESERVE(slots, SLOT_SETTINGS_BYTES);
            FM_customSettingsBkt_slotStorage = (unsigned int)slot_settings;
            if (slot_settings) {
                for (slot = 0; slot != FM_CUSTOM_SETTINGS_BKT_SLOTS; ++slot)
                    invalidate_slot(slot);
                FM_customSettingsBkt_prefetched = 0;
            }
        }
        if (slot_settings) {
            (void)FM_Work_schedule(&resync);
        }
        return;
    }
    for (slot = 0; slot != FM_CUSTOM_SETTINGS_BKT_SLOTS; ++slot) invalidate_slot(slot);
    FM_customSettingsBkt_prefetched = 0;
    if (slot_settings) {
        x70_spare_memory_release(slot_settings);
        slot_settings = 0;
        FM_customSettingsBkt_slotStorage = 0;
    }
}

int FM_customSettingsBkt_slot(int slot)
{
    if (slot < 1 || slot > FM_CUSTOM_SETTINGS_BKT_SLOTS) return -1;
    if (!FM_customSettingsBkt_state.ready ||
        FM_customSettingsBkt_state.generation != recipes_status.generation)
        FM_customSettingsBkt_resync();
    return FM_customSettingsBkt_state.index[slot - 1];
}

const struct recipes_file *FM_customSettingsBkt_slotFile(int slot)
{
    int index = FM_customSettingsBkt_slot(slot);
    return index >= 0 ? recipes_catalog_file(index) : 0;
}

int FM_customSettingsBkt_frameCount(void)
{
    int count = 1; /* CURRENT SETTINGS is always the first JPEG. */
    while (FM_customSettingsBkt_frameSlot((unsigned int)count) > 0) ++count;
    return count;
}

int FM_customSettingsBkt_frameSlot(unsigned int frame)
{
    int slot;
    unsigned int position = 0;
    if (frame == 0) return 0;
    for (slot = 0; slot != FM_CUSTOM_SETTINGS_BKT_SLOTS; ++slot) {
        if (!FM_customSettingsBkt_state.file[slot][0]) continue;
        if (FM_customSettingsBkt_slot(slot + 1) < 0) continue;
        if (++position == frame) return slot + 1;
    }
    return -1;
}

const struct recipe *FM_customSettingsBkt_frameRecipe(unsigned int frame)
{
    int slot = FM_customSettingsBkt_frameSlot(frame);
    if (slot <= 0) return 0;
    return FM_customSettingsBkt_slotRecipe(slot);
}

int FM_customSettingsBkt_assign(int slot, const char *file)
{
    unsigned int length;
    if (slot < 1 || slot > FM_CUSTOM_SETTINGS_BKT_SLOTS || !file) return -22;
    length = (unsigned int)strlen(file);
    if (!length || length > 12 || slot_index(file) < 0) return -2;
    if (!FM_customSettingsBkt_state.ready) FM_customSettingsBkt_resync();
    memcpy(FM_customSettingsBkt_state.file[slot - 1], file, length + 1);
    FM_customSettingsBkt_state.index[slot - 1] = slot_index(file);
    invalidate_slot(slot - 1);
    (void)FM_Work_schedule(&prefetch);
    return save_requested() ? 0 : -4;
}

int FM_customSettingsBkt_remove(int slot)
{
    if (slot < 1 || slot > FM_CUSTOM_SETTINGS_BKT_SLOTS) return -22;
    FM_customSettingsBkt_state.file[slot - 1][0] = 0;
    FM_customSettingsBkt_state.index[slot - 1] = -1;
    invalidate_slot(slot - 1);
    return save_requested() ? 0 : -4;
}

static int decode(const char *text, int length)
{
    settings_custom_settings_bkt_t candidate;
    int slot;
    if (json_parse_settings_custom_settings_bkt_with_len(text, (size_t)length, &candidate))
        return -22;
    loading = 1;
    memcpy(FM_customSettingsBkt_state.file[0], candidate.slot1, 13);
    memcpy(FM_customSettingsBkt_state.file[1], candidate.slot2, 13);
    for (slot = 0; slot != FM_CUSTOM_SETTINGS_BKT_SLOTS; ++slot) {
        FM_customSettingsBkt_state.file[slot][12] = 0;
        FM_customSettingsBkt_state.index[slot] = -1;
        invalidate_slot(slot);
    }
    FM_customSettingsBkt_state.ready = 0;
    loading = 0;
    FM_customSettingsBkt_resync();
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    settings_custom_settings_bkt_t candidate;
    json_defaults_settings_custom_settings_bkt(&candidate);
    memcpy(candidate.slot1, FM_customSettingsBkt_state.file[0], 13);
    memcpy(candidate.slot2, FM_customSettingsBkt_state.file[1], 13);
    return json_emit_settings_custom_settings_bkt(&candidate, 0, writer);
}

struct x70_settings_file FM_customSettingsBkt_settings = X70_SETTINGS_SECTION(
    "custom_settings_bkt", decode, encode, buffer, sizeof buffer, 0);

static void resync_run(void)
{
    FM_customSettingsBkt_resync();
    /* Let the settings and catalog writes leave the card before decoding. */
    if (FM_customSettingsBkt_drive && slot_settings)
        (void)FM_Work_schedule(&prefetch);
}

/* One card decode at a time: keep asking until every slot's whole setting is
 * resident, so a shutter press never develops a stale live setting. */
static void prefetch_run(void)
{
    int slot, missing = 0, resident = 0;
    if (!FM_customSettingsBkt_drive || !slot_settings) {
        FM_customSettingsBkt_prefetched = 0;
        return;
    }
    if (!FM_Cardio_ready() || FM_Cardio_busy()) {
        (void)FM_Work_scheduleAfter(&prefetch, 200);
        return;
    }
    for (slot = 0; slot != FM_CUSTOM_SETTINGS_BKT_SLOTS; ++slot) {
        int index = FM_customSettingsBkt_state.index[slot];
        if (index < 0) continue;
        if (slot_ready[slot]) { ++resident; continue; }
        {
            const struct recipe *recipe = recipes_recipe(index);
            if (!recipe) {
                if (slot_requested[slot]) {
                    if (recipes_load(index) == -4) continue; /* that read gave no recipe */
                } else if (recipes_request(index) >= 0) {
                    slot_requested[slot] = 1;
                }
                missing = 1;
                break;
            }
            if (recipes_scope_begin(recipe) < 0) { missing = 1; break; }
            ui_caller_0107f668_helper_3();
            memcpy(slot_settings[slot].settings, ui_input_settings,
                   sizeof slot_settings[slot].settings);
            slot_settings[slot].recipe = *recipe;
            slot_film[slot] = recipes_film_code(recipe);
            recipes_scope_end();
            __sync_synchronize();
            slot_ready[slot] = 1;
            ++resident;
        }
    }
    FM_customSettingsBkt_prefetched = resident;
    if (missing) {
        /* Drive the recipes card state machine even when its own timer work
         * is waiting behind the decode it just started. */
        recipes_tick();
        recipes_wake();
        (void)FM_Work_scheduleAfter(&prefetch, 100);
    }
}

static void background(void)
{
    (void)FM_Work_scheduleAfter(&resync, 500);
}
FM_ON(FM_BootBackground, background);

static void settings_changed(const struct FM_SettingsChanged *event)
{
    int slot;
    if (event->file == &recipes_settings || event->file == &recipes_marks_settings) {
        for (slot = 0; slot != FM_CUSTOM_SETTINGS_BKT_SLOTS; ++slot) invalidate_slot(slot);
        (void)FM_Work_schedule(&resync);
    }
}
FM_ON(FM_SettingsChanged, settings_changed);
static void card_changed(void)
{
    int slot;
    for (slot = 0; slot != FM_CUSTOM_SETTINGS_BKT_SLOTS; ++slot) invalidate_slot(slot);
    (void)FM_Work_schedule(&resync);
}
FM_ON(FM_CardChanged, card_changed);

static void initialize(void)
{
    (void)x70_settings_start(&FM_customSettingsBkt_settings, 100);
}
FM_ON(FM_BootScreenOn, initialize);
