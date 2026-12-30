/* Prepared pairs are read by Cardio and published by the UI task. Native
 * processing only observes complete recipe banks from the current SD card.
 * What touches the camera is the provider's (fm_luts_provider.h). */
#if XPP_THUMB_MODS
#pragma no_long_calls
#endif
#include <string.h>
#include "fm_camera_state.h"
#include "fm_cardio_events.h"
#include "fm_film_live_recipe.h"
#include "fm_film_lut_reader.h"
#include "film_sims.h"
#include "fm_lut_catalog_access.h"
#include "../include/fm_lut_engine.h"
#include "../include/fm_lut_live_companion.h"
#include "../include/fm_luts_events.h"
#include "../include/fm_luts_provider.h"
#include "render_settings.h"
#include "fm_cardio.h"
#include "x70_checksum.h"
#include "x70_lifetime.h"
#include "x70mod.h"
#include "x70_settings.h"
#include "x70_menu.h"
#include "fm_card_film_lut.h"
#include "fm_caches.h"

extern int x70_menu_post(void (*)(void));
extern unsigned int FM_Cardio_mediaEpochSeen(void);

enum { RETRY_MS = 30, LATE_TABLE_MS = 1000, LATE_TABLE_READS = 5 };
enum LoadPhase { IDLE, RECIPE, START_TABLE, TABLE, START_LIVE_TABLE, LIVE_TABLE };
enum { PLAY_IDLE, PLAY_PENDING, PLAY_READY, PLAY_FAILED };

enum { LIVE_WORDS = sizeof(struct FM_FilmLiveRecipe) / sizeof(unsigned int) };
_Static_assert(sizeof(struct FM_FilmLiveRecipe) % sizeof(unsigned int) == 0, "Live snapshot words");
union LutLiveWords {
    struct FM_FilmLiveRecipe values;
    unsigned int words[LIVE_WORDS];
};

/* The recipe a bank develops with is the provider's (FM_LutsProvider_buildRecipe). */
struct LutBank {
    char path[LUT_PATH_BYTES];
    unsigned int epoch, dr, fingerprint;
    enum FM_FilmStillMode mode;
    unsigned int live_revision;
    unsigned int live[LIVE_WORDS];
    unsigned int companion_revision, neutral_revision, companion_users;
    /* The recipe's checksum, and the reads left for a live table that could
     * not be read together with it (0: present, or unusable). */
    unsigned int crc, late_reads;
};

static X70_SHARED struct LutBank banks[FM_PREPARED_LUT_COUNT];
enum { DMA_LINE = 64, COMPANION_WRITER = 1, COMPANION_USER = 2, LIVE_START_ATTEMPTS = 30 };
union CompanionRead {
    struct FM_LutLiveCompanion file;
    /* Cardio reserves a terminator. Read at least one surplus byte to
     * distinguish an exact file from an otherwise valid oversized prefix. */
    char bytes[(sizeof(struct FM_LutLiveCompanion) + 1 + DMA_LINE) & ~(DMA_LINE - 1)];
};
#if defined(FM_XT20_BULK_REGION)
static union CompanionRead companions[FM_PREPARED_LUT_COUNT]
    X70_DATA_REGION_BULK(lut_live_companions) __attribute__((aligned(DMA_LINE)));
#else
static union CompanionRead companions[FM_PREPARED_LUT_COUNT]
    X70_DATA_REGION_ZERO(lut_live_companions) __attribute__((aligned(DMA_LINE)));
#endif
static unsigned int companion_sequence, pinned_bank;
/* Selectors are one-based so zero means unpublished. */
static X70_SHARED unsigned int active_bank, preview_bank, shown_preview, stock_preview;
static unsigned int visible_epoch, post_pending, retry_armed;
unsigned int lut_engine_save_needed, lut_engine_settings_ready;
static unsigned int request_revision, retired_tables, failed_revision, accepted_preview;
/* An early load (before the catalog has listed the LUT) failed in this epoch.
 * Only the choice restored from the settings file loads early (its request
 * revision); a LUT chosen by hand waits for the catalog. */
static unsigned int early_failed, startup_revision;
static char requested[LUT_PATH_BYTES], focused[LUT_PATH_BYTES];
static char play_path[LUT_PATH_BYTES];
static X70_SHARED unsigned int play_bank, play_fingerprint, play_token;
static unsigned int play_sequence, play_state, play_range;
static int force_provia;
static struct x70_timer timer;
static struct FM_FilmLutRead reader;
static X70_SHARED struct FM_CardioJob job;
static X70_SHARED char text[FILM_TEXT_SIZE] __attribute__((aligned(64)));
static struct film_user parsed;
static struct FM_FilmLiveRecipe parsed_live;
static struct FM_FilmStillRecipe parsed_still;
static struct {
    enum LoadPhase phase;
    unsigned int revision, bank, epoch, dr, crc, early;
    unsigned int nodes_crc, live_starts, late, play;
    char path[LUT_PATH_BYTES], folder[40], name[13];
} load;

settings_lut_t lut_engine_settings;
static settings_lut_t incoming, queued, writing;
static unsigned int incoming_lock, incoming_ready;
static unsigned int full_preview;
unsigned int lut_engine_max_still_precision;
unsigned int lut_engine_opacity_effective = 100u;
static void (*preview_start)(void);
static struct x70_settings_file section;

_Static_assert(LUT_PATH_BYTES == sizeof(settings_lut_active_t), "LUT path size");
_Static_assert(FILM_USER_LAST < FM_PREPARED_LUT_FIRST, "Reserved film identities");

static int valid_path(const char *path)
{
    unsigned int length = 0, group = 0;
    if (!path || !*path) return 0;
    for (; *path; ++path) {
        unsigned char c = *path;
        if (c == '\\' && !group && length) {
            group = length;
            length = 0;
            continue;
        }
        if (++length > 8 || c < 0x21 || c >= 0x7f || strchr("\"*+,./:;<=>?[\\]|", c))
            return 0;
    }
    return length != 0;
}

static unsigned int table_id(unsigned int bank)
{
    return FM_PREPARED_LUT_FIRST + bank - 1;
}

static unsigned int current_bank(const unsigned int *source)
{
    unsigned int bank = __atomic_load_n(source, __ATOMIC_ACQUIRE);
    return bank && banks[bank - 1].epoch == FM_Cardio_mediaEpochSeen() ? bank : 0;
}

static int rec_idle(void)
{
    return FM_LutsProvider_recIdle();
}

int lut_engine_base_dr(void)
{
    return FM_LutsProvider_baseRange();
}

int lut_engine_active(void)
{
    return current_bank(&active_bank) != 0 && FM_LutsProvider_baseFilmSelected();
}

/* The catalog's first scan waits while this is 1 (bounded there), so the
 * engine's reads at power-on, the live table's retries included, do not
 * queue behind the whole scan. */
int FM_LutEngine_startupLoading(void)
{
    if (early_failed) return 0;
    if (!lut_engine_settings_ready) return 1;
    if (request_revision != startup_revision) return 0;   /* chosen by hand */
    unsigned int bank = current_bank(&active_bank);
    return lut_engine_settings.active[0] && (!bank || banks[bank - 1].late_reads);
}

static void answer_startup_loading(const struct FM_LutEngineStartupLoadingAsked *asked)
{
    *asked->loading = FM_LutEngine_startupLoading();
    *asked->answered = 1;
}
FM_ON(FM_LutEngineStartupLoadingAsked, answer_startup_loading);

int FM_LutEngine_previewFull(void)
{
    return __atomic_load_n(&full_preview, __ATOMIC_ACQUIRE);
}

void lut_engine_sync_preview_choice(void)
{
    int full = lut_engine_settings_ready && lut_engine_settings.preview == SETTINGS_LUT_PREVIEW_FULL;
    __atomic_store_n(&full_preview, full, __ATOMIC_RELEASE);
    if (full && preview_start) preview_start();
}

void FM_LutEngine_registerPreview(void (*start)(void))
{
    preview_start = start;
}

int FM_LutEngine_stillMax(void)
{
    return __atomic_load_n(&lut_engine_max_still_precision, __ATOMIC_RELAXED);
}

const char *lut_engine_held(void) { return lut_engine_settings.held; }

const char *lut_engine_slot(unsigned int slot)
{
    return slot < lut_engine_settings.slots.n ? lut_engine_settings.slots.items[slot] : "";
}

int lut_engine_locks(enum lut_engine_row row)
{
    return (unsigned int)row <= LUT_ROW_SHADOW_TONE && lut_engine_active();
}

int FM_LutEngine_developBank(int stored_base, int still)
{
    unsigned int bank = 0;
    if (!FM_LutsProvider_inRec()) return 0;
    if (!still && __atomic_load_n(&stock_preview, __ATOMIC_ACQUIRE)) return 0;
    if (!still) bank = current_bank(&preview_bank);
    if (!bank && stored_base) bank = current_bank(&active_bank);
    return (int)bank;
}

static unsigned int live_bank(void)
{
    if (!FM_LutsProvider_inRec() || __atomic_load_n(&stock_preview, __ATOMIC_ACQUIRE)) return 0;
    unsigned int index = current_bank(&preview_bank);
    if (!index && FM_LutsProvider_liveBaseFilm()) index = current_bank(&active_bank);
    return index;
}

int FM_LutEngine_liveSnapshot(struct FM_FilmLiveRecipe *out)
{
    unsigned int index = live_bank();
    if (!index) return 0;

    const struct LutBank *bank = &banks[index - 1];
    unsigned int revision = __atomic_load_n(&bank->live_revision, __ATOMIC_ACQUIRE);
    const unsigned int present = __builtin_offsetof(struct FM_FilmLiveRecipe, present) / sizeof(unsigned int);
    if ((revision & 1u) || !__atomic_load_n(&bank->live[present], __ATOMIC_RELAXED)) return 0;
    if (out) {
        union LutLiveWords snapshot;
        for (unsigned int i = 0; i < LIVE_WORDS; ++i)
            snapshot.words[i] = __atomic_load_n(&bank->live[i], __ATOMIC_RELAXED);
        *out = snapshot.values;
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return revision == __atomic_load_n(&bank->live_revision, __ATOMIC_RELAXED);
}

int lut_engine_parse_override(const char *entry, const char *path, unsigned int *opacity_out)
{
    size_t len = strlen(path);
    if (strncmp(entry, path, len) != 0 || entry[len] != '=') return 0;
    const char *p = entry + len + 1u;
    if (*p < '0' || *p > '9') return 0;
    unsigned int v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10u + (unsigned int)(*p++ - '0');
        if (v > 100u) return 0;
    }
    if (*p != '\0') return 0;
    *opacity_out = lut_engine_clamp_opacity(v);
    return 1;
}

unsigned int FM_LutEngine_opacityForPath(const char *path)
{
    if (!path || !*path) return 100u;
    const settings_lut_per_lut_opacity_t *list = &lut_engine_settings.per_lut_opacity;
    unsigned int n = list->n < 10u ? (unsigned int)list->n : 10u;
    unsigned int op = 100u;
    for (unsigned int i = 0; i < n; ++i)
        if (lut_engine_parse_override(list->items[i], path, &op)) return op;
    return 100u;
}

static void release_companion(unsigned int index)
{
    __atomic_sub_fetch(&banks[index - 1].companion_users, COMPANION_USER, __ATOMIC_RELEASE);
}

static int retain_companion(unsigned int index)
{
    struct LutBank *bank = &banks[index - 1];
    if (!(__atomic_fetch_add(&bank->companion_users, COMPANION_USER,
                            __ATOMIC_ACQUIRE) & COMPANION_WRITER))
        return 1;
    release_companion(index);
    return 0;
}

FM_EVENT_DEFINE(FM_Lv3dProductUnpinned);

enum { LIVE_EFFECTS_TAG = 0x00080000u };
static unsigned int pinned_live_effects;

unsigned int FM_Lv3dProduct_request(unsigned int *neutral_revision,
                                    unsigned int (*effects_request)(unsigned int *))
{
    if (FM_LutsProvider_movieDrive()) return 0;
    unsigned int bank_index = live_bank();
    if (bank_index) {
        if (FM_LutEngine_previewFull()) {
            unsigned int op = __atomic_load_n(&lut_engine_opacity_effective, __ATOMIC_ACQUIRE);
            if (op) {
                struct LutBank *bank = &banks[bank_index - 1];
                unsigned int revision = __atomic_load_n(&bank->companion_revision, __ATOMIC_ACQUIRE);
                if (revision) {
                    *neutral_revision = __atomic_load_n(&bank->neutral_revision, __ATOMIC_RELAXED);
                    if (revision == __atomic_load_n(&bank->companion_revision, __ATOMIC_ACQUIRE))
                        return (revision & 0x7ffffu) | (op << 20);
                }
            }
        }
        return 0;
    }
    return effects_request ? effects_request(neutral_revision) : 0;
}

const unsigned int *FM_Lv3dProduct_pin(unsigned int revision,
                                      const unsigned int *(*effects_pin)(unsigned int))
{
    if (revision & LIVE_EFFECTS_TAG) {
        if (!effects_pin) return 0;
        const unsigned int *nodes = effects_pin(revision);
        if (nodes) pinned_live_effects = 1;
        return nodes;
    }
    unsigned int index = live_bank();
    unsigned int op = revision >> 20;
    unsigned int bank_rev = revision & 0x7ffffu;
    if (!bank_rev || !op || !index || !retain_companion(index)) return 0;
    if ((__atomic_load_n(&banks[index - 1].companion_revision, __ATOMIC_ACQUIRE) & 0x7ffffu) != bank_rev) {
        release_companion(index);
        return 0;
    }
    pinned_live_effects = 0;
    pinned_bank = index;
    return companions[index - 1].file.nodes;
}

int FM_Lv3dProduct_copy(unsigned int revision, unsigned int *out)
{
    unsigned int index = live_bank();
    if ((revision & LIVE_EFFECTS_TAG) || !index || !retain_companion(index)) return 0;
    const int same = (__atomic_load_n(&banks[index - 1].companion_revision, __ATOMIC_ACQUIRE) & 0x7ffffu) == (revision & 0x7ffffu);
    if (same) memcpy(out, companions[index - 1].file.nodes, sizeof companions[0].file.nodes);
    release_companion(index);
    return same;
}

void FM_Lv3dProduct_unpin(void)
{
    if (pinned_live_effects) {
        pinned_live_effects = 0;
        const struct FM_Lv3dProductUnpinned unpinned = { 0 };
        FM_Lv3dProductUnpinned_emit(&unpinned);
        return;
    }
    release_companion(pinned_bank);
}

int FM_LutEngine_neutralSnapshot(unsigned int revision, struct FM_LutLiveBase *base)
{
    unsigned int index = live_bank(), neutral;
    unsigned int companion = FM_Lv3dProduct_request(&neutral, 0);
    if (!index || !companion || (companion & LIVE_EFFECTS_TAG) || neutral != revision || !retain_companion(index)) return 0;
    int valid = (__atomic_load_n(&banks[index - 1].companion_revision, __ATOMIC_ACQUIRE) & 0x7ffffu) == (companion & 0x7ffffu);
    if (valid) *base = companions[index - 1].file.base;
    release_companion(index);
    return valid;
}

unsigned int FM_LutEngine_bankFingerprint(int bank)
{
    return (unsigned int)(bank - 1) < FM_PREPARED_LUT_COUNT ? banks[bank - 1].fingerprint : 0;
}

int FM_LutEngine_conversionBank(unsigned int fingerprint)
{
    if (!fingerprint) return 0;
    if (!FM_LutsProvider_inRec()) {
        unsigned int play = current_bank(&play_bank);
        if (play && fingerprint == banks[play - 1].fingerprint) return (int)play;
    }
    unsigned int bank = current_bank(&active_bank);
    return bank && fingerprint == banks[bank - 1].fingerprint ? (int)bank : 0;
}

unsigned int FM_LutEngine_conversionRequest(const char *path, int dr)
{
    if (FM_LutsProvider_inRec() || !valid_path(path) ||
        (dr != 100 && dr != 200 && dr != 400)) {
        play_token = 0;
        play_state = PLAY_FAILED;
        return 0;
    }
    unsigned int token = ++play_sequence;
    if (!token) token = ++play_sequence;
    play_token = token;
    play_state = PLAY_PENDING;
    play_fingerprint = 0;
    play_range = (unsigned int)dr;
    strcpy(play_path, path);
    unsigned int bank = current_bank(&play_bank);
    if (bank && banks[bank - 1].dr == (unsigned int)FM_LutEngine_entryBaseAt(
            FM_LutCatalog_findEntry(path), dr) &&
        !strcmp(path, banks[bank - 1].path) && banks[bank - 1].fingerprint) {
        play_fingerprint = banks[bank - 1].fingerprint;
        play_state = PLAY_READY;
        return token;
    }
    lut_engine_post_step();
    return token;
}

int FM_LutEngine_conversionStatus(unsigned int token, unsigned int *fingerprint)
{
    if (fingerprint) *fingerprint = 0;
    if (!token || token != play_token) return -1;
    if (play_state == PLAY_READY) {
        if (fingerprint) *fingerprint = play_fingerprint;
        return 1;
    }
    return play_state == PLAY_PENDING ? 0 : -1;
}

void FM_LutEngine_conversionCancel(void)
{
    play_token = 0;
    play_state = PLAY_IDLE;
    play_fingerprint = 0;
    if (play_bank) __atomic_store_n(&play_bank, 0, __ATOMIC_RELEASE);
}

static void step(void);
static void timer_fired(void);
static void publish(unsigned int bank, int commit);

static void retry(unsigned int delay)
{
    if (__sync_bool_compare_and_swap(&retry_armed, 0, 1) &&
        x70_timer_start(&timer, X70_TIMER_ONESHOT, delay, timer_fired) != 0)
        __sync_lock_release(&retry_armed);
}

__attribute__((target("general-regs-only")))
void lut_engine_post_step(void)
{
    if (__atomic_exchange_n(&post_pending, 1, __ATOMIC_ACQ_REL))
        return;
    if (x70_menu_post(step) < 0) {
        __atomic_store_n(&post_pending, 0, __ATOMIC_RELEASE);
        retry(RETRY_MS);
    }
}

static void timer_fired(void)
{
    timer.running = 0;
    __sync_lock_release(&retry_armed);
    lut_engine_post_step();
}

__attribute__((target("general-regs-only")))
static void refresh(void)
{
    FM_LutsProvider_refreshLive();
}

void lut_engine_refresh_opacity(void)
{
    refresh();
}

__attribute__((target("general-regs-only")))
void FM_LutEngine_previewStock(int enabled)
{
    unsigned int show = enabled != 0;
    if (__atomic_exchange_n(&stock_preview, show, __ATOMIC_ACQ_REL) != show)
        refresh();
}

static void retire(unsigned int bank)
{
    if (bank) retired_tables |= 1u << (bank - 1);
}

static void deselect(void)
{
    unsigned int old = __atomic_exchange_n(&active_bank, 0, __ATOMIC_ACQ_REL);
    retire(old);
    refresh();
}

__attribute__((target("general-regs-only")))
static void hide_preview(void)
{
    unsigned int preview = __atomic_exchange_n(&preview_bank, 0, __ATOMIC_ACQ_REL);
    __atomic_store_n(&shown_preview, 0, __ATOMIC_RELEASE);
    if (preview) {
        if (preview != accepted_preview && preview != current_bank(&active_bank)) retire(preview);
        refresh();
    }
}

static void release_accepted_preview(void)
{
    unsigned int bank = accepted_preview;
    accepted_preview = 0;
    if (bank != current_bank(&active_bank) && bank != current_bank(&preview_bank)) retire(bank);
}

int FM_LutEngine_entryBaseAt(const struct lut_entry *entry, int dr)
{
    if (entry && entry->bases == LUT_BASE_DR100) return 100;
    if (entry && entry->bases == LUT_BASE_DR400) return 400;
    return dr == 400 ? 400 : 100;
}

int FM_LutEngine_entryBase(const struct lut_entry *entry)
{
    return FM_LutEngine_entryBaseAt(entry, lut_engine_base_dr());
}

int FM_LutEngine_previewHasData(const struct lut_entry *entry)
{
    if (!entry || !preview_start) return 0;
    unsigned int dr = (unsigned int)FM_LutEngine_entryBase(entry);
    unsigned int epoch = FM_Cardio_mediaEpochSeen();
    for (unsigned int i = 0; i < FM_PREPARED_LUT_COUNT; ++i) {
        const struct LutBank *bank = &banks[i];
        if (bank->epoch == epoch && bank->dr == dr && !strcmp(bank->path, entry->path) &&
            __atomic_load_n(&bank->companion_revision, __ATOMIC_ACQUIRE))
            return 1;
    }
    return 0;
}

static int selectable(const struct lut_entry *entry)
{
    return entry && entry->status == LUT_READY && entry->bases;
}

static void request(const char *path, int apply, int force)
{
    strcpy(apply ? requested : focused, path);
    if (apply) {
        release_accepted_preview();
        force_provia = force;
    }
    ++request_revision;
    lut_engine_post_step();
}

int lut_engine_apply(const char *path)
{
    if (!lut_engine_settings_ready || !FM_LutsProvider_inRec() || !valid_path(path)) return -22;
    const struct lut_entry *entry = FM_LutCatalog_findEntry(path);
    if (!selectable(entry)) return -22;
    unsigned int op = FM_LutEngine_opacityForPath(path);
    if (lut_engine_settings.opacity != op) {
        lut_engine_settings.opacity = op;
        lut_engine_save_needed = 1;
    }
    __atomic_store_n(&lut_engine_opacity_effective, op, __ATOMIC_RELEASE);
    request(path, 1, 1);
    unsigned int preview = current_bank(&preview_bank);
    if (preview && banks[preview - 1].dr == (unsigned int)FM_LutEngine_entryBase(entry) &&
        !strcmp(path, banks[preview - 1].path))
        accepted_preview = preview;
    return 0;
}

int lut_engine_preview(const char *path)
{
    if (!FM_LutsProvider_inRec() || !valid_path(path) || !selectable(FM_LutCatalog_findEntry(path)))
        return -22;
    if (strcmp(path, focused)) {
        __atomic_store_n(&lut_engine_opacity_effective, FM_LutEngine_opacityForPath(path), __ATOMIC_RELEASE);
        hide_preview();
        request(path, 0, 0);
    }
    if (failed_revision == request_revision) return -22;
    return lut_engine_preview_shown();
}

int lut_engine_preview_shown(void)
{
    unsigned int bank = current_bank(&preview_bank);
    return FM_LutsProvider_inRec() && bank && __atomic_load_n(&shown_preview, __ATOMIC_ACQUIRE) == bank;
}

void FM_LutEngine_bankBuilt(int built)
{
    unsigned int bank = current_bank(&preview_bank);
    if (bank && (int)bank == built)
        __atomic_store_n(&shown_preview, bank, __ATOMIC_RELEASE);
}

__attribute__((target("general-regs-only")))
void lut_engine_preview_end(void)
{
    if (!focused[0]) return;
    focused[0] = 0;
    __atomic_store_n(&lut_engine_opacity_effective,
                     lut_engine_clamp_opacity((unsigned int)lut_engine_settings.opacity),
                     __ATOMIC_RELEASE);
    hide_preview();
    /* Confirmation can end the picker while its accepted apply is pending. */
    if (!requested[0]) ++request_revision;
    lut_engine_post_step();
}

void lut_engine_leave(void)
{
    lut_engine_preview_end();
    requested[0] = 0;
    force_provia = 0;
    release_accepted_preview();
    ++request_revision;
    if (lut_engine_settings.active[0]) {
        lut_engine_settings.active[0] = 0;
        lut_engine_save_needed = 1;
    }
    deselect();
    lut_engine_post_step();
}

/* The provider reports the stock row applies of the film and of D-RANGE. */
void FM_LutEngine_filmApplied(void)
{
    if (FM_LutsProvider_inRec() && (lut_engine_settings.active[0] || requested[0]))
        lut_engine_leave();
}

void FM_LutEngine_rangeApplied(void)
{
    if (FM_LutsProvider_inRec() && (lut_engine_settings.active[0] || focused[0])) {
        ++request_revision;
        retry(RETRY_MS);
    }
}

static void capture_settings(void *destination) { *(settings_lut_t *)destination = lut_engine_settings; }

static int encode_settings(const void *snapshot, struct x70_json_writer *writer)
{
    return json_emit_settings_lut(snapshot, 0, writer);
}

static int decode(const char *text, int length)
{
    settings_lut_t value = {0};
    if (json_parse_settings_lut_with_len(text, length, &value) ||
        (value.active[0] && !valid_path(value.active)) ||
        (value.held[0] && !valid_path(value.held)))
        return -22;
    for (unsigned int i = 0; i < value.slots.n; ++i)
        if (value.slots.items[i][0] && !valid_path(value.slots.items[i])) return -22;
    for (unsigned int i = 0; i < value.per_lut_opacity.n; ++i) {
        const char *eq = strchr(value.per_lut_opacity.items[i], '=');
        if (!eq || eq == value.per_lut_opacity.items[i] || (size_t)(eq - value.per_lut_opacity.items[i]) >= LUT_PATH_BYTES)
            return -22;
    }
    if (!__sync_bool_compare_and_swap(&incoming_lock, 0, 1)) return -16;
    incoming = value;
    incoming_ready = 1;
    __sync_lock_release(&incoming_lock);
    return 1;
}

static void applied(int result)
{
    if (result > 0) lut_engine_post_step();
}

static const struct FM_NativeSettingsCapture capture = {
    &queued, &writing, sizeof lut_engine_settings, capture_settings, encode_settings
};

static struct x70_settings_file section X70_SHARED =
    X70_SETTINGS_SECTION("lut", decode, 0, 0, 0, applied, .capture = &capture);

/* Stock copies the current profile on an ordinary recall. A pinned recipe
 * owns that copy and calls this once its preview is committed. */
void FM_LutEngine_recallSlot(unsigned int slot)
{
    if (slot >= 7 || !FM_LutsProvider_inRec() || !lut_engine_settings_ready) return;
    const char *path = lut_engine_slot(slot);
    lut_engine_leave();
    if (*path) {
        unsigned int op = slot < lut_engine_settings.slot_opacity.n
            ? lut_engine_clamp_opacity((unsigned int)lut_engine_settings.slot_opacity.items[slot])
            : FM_LutEngine_opacityForPath(path);
        lut_engine_settings.opacity = op;
        __atomic_store_n(&lut_engine_opacity_effective, op, __ATOMIC_RELEASE);
        request(path, 1, 0);
    }
}

/* The current settings were stored into custom slot 0..6. */
void FM_LutEngine_slotStored(int slot)
{
    if ((unsigned int)slot >= 7 || !FM_LutsProvider_inRec() || !lut_engine_settings_ready) return;
    const char *path = lut_engine_active() ? lut_engine_settings.active : "";
    unsigned int op = lut_engine_active() ? FM_LutEngine_opacity() : 100u;
    int path_same = !strcmp(path, lut_engine_slot((unsigned int)slot));
    int op_same = (unsigned int)slot < (unsigned int)lut_engine_settings.slot_opacity.n &&
        lut_engine_settings.slot_opacity.items[slot] == op;
    if (path_same && op_same) return;
    strcpy(lut_engine_settings.slots.items[slot], path);
    lut_engine_settings.slots.n = 7;
    for (unsigned int i = (unsigned int)lut_engine_settings.slot_opacity.n; i < 7u; ++i)
        lut_engine_settings.slot_opacity.items[i] = 100u;
    lut_engine_settings.slot_opacity.items[slot] = op;
    lut_engine_settings.slot_opacity.n = 7;
    lut_engine_save_needed = 1;
    lut_engine_post_step();
}

static void publish(unsigned int bank, int commit)
{
    if (commit) {
        int change_film = force_provia && !FM_LutsProvider_baseFilmSelected();
        force_provia = 0;
        if (change_film) FM_LutsProvider_selectBaseFilm();
        if (!FM_LutsProvider_baseFilmSelected()) {
            release_accepted_preview();
            retire(bank);
            requested[0] = 0;
            failed_revision = request_revision;
            return;
        }
        FM_LutsProvider_clearFilmChoice();
        if (strcmp(lut_engine_settings.active, banks[bank - 1].path) || strcmp(lut_engine_settings.held, banks[bank - 1].path))
            lut_engine_save_needed = 1;
        strcpy(lut_engine_settings.active, banks[bank - 1].path);
        strcpy(lut_engine_settings.held, lut_engine_settings.active);
        requested[0] = 0;
        focused[0] = 0;
        unsigned int old = __atomic_exchange_n(&active_bank, bank, __ATOMIC_ACQ_REL);
        release_accepted_preview();
        hide_preview();
        if (old != bank) retire(old);
        if (change_film) {
            FM_LutsProvider_publishFilmChange();
            x70_menu_refresh_checkpoint();
        }
    } else {
        __atomic_store_n(&preview_bank, bank, __ATOMIC_RELEASE);
    }
    refresh();
}

static void prepare_names(const char *path)
{
    const char *stem = strchr(path, '\\');
    strcpy(load.folder, "FUJIMOD\\LUTS");
    if (stem) {
        unsigned int end = strlen(load.folder);
        memcpy(load.folder + end, "\\", 1);
        memcpy(load.folder + end + 1, path, (unsigned int)(stem - path));
        load.folder[end + 1 + (unsigned int)(stem - path)] = 0;
        ++stem;
    } else stem = path;
    strcpy(load.name, stem);
    strcat(load.name, load.dr == 400 ? ".JS4" : ".JSN");
}

static void fail(void)
{
    int play = load.play;
    retire(load.bank);
    load.phase = IDLE;
    load.play = 0;
    if (play) {
        play_state = PLAY_FAILED;
        play_fingerprint = 0;
        return;
    }
    if (load.early) early_failed = 1;   /* wait for the catalog instead */
    else failed_revision = load.revision;
}

static void finish_load(unsigned int nodes_crc, int commit)
{
    struct LutBank *bank = &banks[load.bank - 1];
    strcpy(bank->path, load.path);
    bank->epoch = load.epoch;
    bank->dr = load.dr;
    union LutLiveWords live = {.values = parsed_live};
    __atomic_add_fetch(&bank->live_revision, 1, __ATOMIC_ACQ_REL);
    for (unsigned int i = 0; i < LIVE_WORDS; ++i)
        __atomic_store_n(&bank->live[i], live.words[i], __ATOMIC_RELAXED);
    __atomic_add_fetch(&bank->live_revision, 1, __ATOMIC_RELEASE);

    /* Bind the selected recipe bytes and any companion to its mode, base and path.
     * Reserve zero (absent) and the sign bit (MakerNote callback result). */
    const unsigned int identity[] = {load.crc, nodes_crc, bank->mode, bank->dr};
    unsigned int fingerprint = x70_crc32(identity, sizeof identity);
    fingerprint = x70_crc32_update(fingerprint, bank->path, strlen(bank->path));
    bank->fingerprint = fingerprint & 0x7fffffffu;
    if (!bank->fingerprint) bank->fingerprint = 1;
    if (load.play) {
        unsigned int bank_id = load.bank;
        load.phase = IDLE;
        load.play = 0;
        if (load.revision == play_token) {
            play_fingerprint = bank->fingerprint;
            __atomic_store_n(&play_bank, bank_id, __ATOMIC_RELEASE);
            play_state = PLAY_READY;
        } else retire(bank_id);
        return;
    }
    load.phase = IDLE;
    publish(load.bank, commit);
}

/* The live table's step is over: publish the LUT, or, when the table came
 * after its LUT, only show what is published now. */
static void finish_live_table(int commit)
{
    if (!load.late) {
        finish_load(load.nodes_crc, commit);
        return;
    }
    load.phase = IDLE;
    refresh();
}

static void release_writer(void)
{
    __atomic_fetch_and(&banks[load.bank - 1].companion_users, ~COMPANION_WRITER, __ATOMIC_RELEASE);
}

static int use_still_base(struct FM_LutLiveCompanion *file, const struct LutBank *bank)
{
    if (bank->mode == FM_FILM_STILL_HARDWARE || !FM_LutsProvider_plainRecipe((int)load.bank))
        return 1;
    /* A prepared residual can use the same matrix, curves and nodes as the
     * still path. This avoids applying the STANDARD preview's fitted color
     * matrix before trying to recover the input colors in the residual. */
    if (!FM_CardFilmLut_copy(table_id(load.bank), file->nodes)) return 0;
    FM_LutsProvider_recipeBase((int)load.bank, &file->base);
    return 1;
}

static void advance_live_table(int commit)
{
    struct LutBank *bank = &banks[load.bank - 1];
    union CompanionRead *buffer = &companions[load.bank - 1];
    if (load.phase == START_LIVE_TABLE) {
        if (FM_Cardio_busy()) return;
        unsigned int free = 0;
        if (!__atomic_compare_exchange_n(&bank->companion_users, &free, COMPANION_WRITER,
                                         0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
        FM_Caches_transfer(buffer->bytes, sizeof buffer->bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
        if (!FM_Cardio_read(&job, load.folder, load.name, buffer->bytes, sizeof buffer->bytes)) {
            load.phase = LIVE_TABLE;
            return;
        }
        /* Cardio refuses a start while all its banks are taken, as at
         * power-on. Retry. A refusal that persists publishes the LUT with
         * the STANDARD preview, and late_table() brings the table after. */
        if (load.late || ++load.live_starts < LIVE_START_ATTEMPTS) {
            release_writer();
            return;
        }
        bank->late_reads = LATE_TABLE_READS;
    } else {
        if (FM_Cardio_transferPending()) return;
        FM_Caches_transfer(buffer->bytes, sizeof buffer->bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
        if (job.state != FM_CARDIO_DONE ||
            !FM_LutLiveCompanion_valid(&buffer->file, job.length, load.crc)) {
            /* A read that failed may succeed later. A file that was read and
             * does not belong to this LUT stays unusable. */
            if (job.state == FM_CARDIO_DONE) bank->late_reads = 0;
            else if (!load.late) bank->late_reads = LATE_TABLE_READS;
            release_writer();
            finish_live_table(commit);
            return;
        }
        if (!use_still_base(&buffer->file, bank)) return;
        unsigned int revision = ++companion_sequence;
        if (!revision) revision = ++companion_sequence;
        unsigned int neutral = FM_LutsProvider_matchingNeutral(&buffer->file.base);
        unsigned int other = load.bank == 1 ? 1 : 0;
        const struct LutBank *previous = &banks[other];
        if (!neutral && previous->epoch == load.epoch && previous->companion_revision &&
            !memcmp(&buffer->file.base, &companions[other].file.base, sizeof buffer->file.base))
            neutral = previous->neutral_revision;
        __atomic_store_n(&bank->neutral_revision, neutral ? neutral : revision, __ATOMIC_RELAXED);
        __atomic_store_n(&bank->companion_revision, revision, __ATOMIC_RELEASE);
        bank->late_reads = 0;
    }
    release_writer();
    finish_live_table(commit);
}

static void start_live_table(void)
{
    load.live_starts = 0;
    strcpy(load.name + strlen(load.name) - 3, load.dr == 400 ? "LV4" : "LVN");
    load.phase = START_LIVE_TABLE;
}

/* Read the live table of a LUT that had to be published without it, so FULL
 * starts by itself. 1 while there is something left to do. */
static int late_table(unsigned int index)
{
    struct LutBank *bank = &banks[index - 1];
    if (load.phase != IDLE) {
        if (!load.late || load.bank != index) return 0;
        if (!rec_idle()) return 1;
        advance_live_table(1);
        return load.phase != IDLE || bank->late_reads;
    }
    if (!bank->late_reads || !preview_start) return 0;
    if (!rec_idle() || FM_Cardio_busy() || !FM_Cardio_ready()) return 1;
    --bank->late_reads;
    load.revision = request_revision;
    load.epoch = bank->epoch;
    load.bank = index;
    load.dr = bank->dr;
    load.crc = bank->crc;
    load.early = 0;
    load.late = 1;
    strcpy(load.path, bank->path);
    prepare_names(load.path);
    start_live_table();
    return 1;
}

static void finish_still(unsigned int nodes_crc, int commit)
{
    if (load.play || !parsed_live.present || !preview_start) {
        finish_load(nodes_crc, commit);
        return;
    }
    load.nodes_crc = nodes_crc;
    start_live_table();
}

static int loader_idle(void)
{
    return load.play ? !FM_LutsProvider_inRec() : rec_idle();
}

static void advance(int commit)
{
    if (load.phase == START_LIVE_TABLE || load.phase == LIVE_TABLE) {
        advance_live_table(commit);
        return;
    }
    unsigned int id = table_id(load.bank);
    if (load.phase == RECIPE) {
        if (job.state != FM_CARDIO_DONE) { fail(); return; }
        memset(&parsed, 0, sizeof parsed);
        int result = FM_FilmDocument_parsePrepared(&parsed, text, job.length, &parsed_still, &parsed_live);
        if (result == -16) return;
        if (result) { fail(); return; }
        load.crc = x70_crc32(text, (unsigned int)job.length);
        struct LutBank *bank = &banks[load.bank - 1];
        bank->mode = parsed_still.mode;
        bank->crc = load.crc;
        FM_LutsProvider_buildRecipe((int)load.bank, &parsed, &parsed_still);
        if (bank->mode == FM_FILM_STILL_HARDWARE) {
            finish_still(0, commit);
            return;
        }
        strcpy(load.name + strlen(load.name) - 3, load.dr == 400 ? "LU4" : "LUT");
        load.phase = START_TABLE;
    }
    if (load.phase == START_TABLE) {
        if (!loader_idle() || FM_Cardio_busy()) return;
        int result = FM_FilmLutRead_start(&reader, &job, load.folder, load.name);
        if (result < 0) fail();
        else if (result) load.phase = TABLE;
        return;
    }
    if (!loader_idle()) return;
    int result = FM_FilmLutRead_finish(&reader, &job, id, load.crc);
    if (!result) return;
    if (result < 0) { fail(); return; }
    finish_still(FM_FilmLutRead_nodesCrc(id), commit);
}

static void cleanup_retired(void)
{
    for (unsigned int i = 0; i < FM_PREPARED_LUT_COUNT; ++i)
        if ((retired_tables & (1u << i)) && FM_FilmLut_forget(FM_PREPARED_LUT_FIRST + i))
            retired_tables &= ~(1u << i);
}

static void fail_play(void)
{
    play_state = PLAY_FAILED;
    play_fingerprint = 0;
    load.phase = IDLE;
    load.play = 0;
}

static void step_play(unsigned int epoch)
{
    if (load.phase != IDLE) {
        advance(0);
        if (play_state == PLAY_PENDING) retry(RETRY_MS);
        return;
    }
    if (play_state != PLAY_PENDING) return;
    const struct lut_entry *entry = FM_LutCatalog_findEntry(play_path);
    if (!selectable(entry)) {
        if (FM_LutCatalog_loading()) retry(RETRY_MS);
        else fail_play();
        return;
    }
    unsigned int base = (unsigned int)FM_LutEngine_entryBaseAt(entry, (int)play_range);
    if (!(entry->bases & (base == 400 ? LUT_BASE_DR400 : LUT_BASE_DR100))) {
        fail_play();
        return;
    }
    unsigned int bank = current_bank(&play_bank);
    if (bank && banks[bank - 1].dr == base && !strcmp(play_path, banks[bank - 1].path)) {
        play_fingerprint = banks[bank - 1].fingerprint;
        play_state = PLAY_READY;
        return;
    }
    if (retired_tables) cleanup_retired();
    if (retired_tables || FM_Cardio_busy() || !FM_Cardio_ready()) {
        retry(RETRY_MS);
        return;
    }
    unsigned int active = current_bank(&active_bank);
    unsigned int target = active == 1 ? 2 : 1;
    if (current_bank(&preview_bank) == target) {
        __atomic_store_n(&preview_bank, 0, __ATOMIC_RELEASE);
        __atomic_store_n(&shown_preview, 0, __ATOMIC_RELEASE);
    }
    if (accepted_preview == target) accepted_preview = 0;
    if (current_bank(&play_bank) == target) __atomic_store_n(&play_bank, 0, __ATOMIC_RELEASE);
    if (!FM_FilmLut_forget(table_id(target))) {
        retry(RETRY_MS);
        return;
    }
    retired_tables &= ~(1u << (target - 1));
    load.revision = play_token;
    load.epoch = epoch;
    load.bank = target;
    load.dr = base;
    load.early = 0;
    load.late = 0;
    load.play = 1;
    banks[target - 1].late_reads = 0;
    __atomic_store_n(&banks[target - 1].companion_revision, 0, __ATOMIC_RELEASE);
    strcpy(load.path, play_path);
    prepare_names(load.path);
    if (FM_Cardio_read(&job, load.folder, load.name, text, sizeof text) == 0)
        load.phase = RECIPE;
    retry(RETRY_MS);
}

static void step(void)
{
    __atomic_store_n(&post_pending, 0, __ATOMIC_RELEASE);
    unsigned int epoch = FM_Cardio_mediaEpochSeen();
    if (visible_epoch != epoch) {
        visible_epoch = epoch;
        early_failed = 0;
        lut_engine_settings_ready = 0;
        __atomic_store_n(&lut_engine_max_still_precision, 0, __ATOMIC_RELAXED);
        __atomic_store_n(&lut_engine_opacity_effective, 100u, __ATOMIC_RELEASE);
        lut_engine_sync_preview_choice();
        lut_engine_save_needed = 0;
        requested[0] = focused[0] = 0;
        ++request_revision;
        release_accepted_preview();
        hide_preview();
        deselect();
    }
    if (__sync_bool_compare_and_swap(&incoming_lock, 0, 1)) {
        if (incoming_ready) {
            lut_engine_settings = incoming;
            incoming_ready = 0;
            lut_engine_settings_ready = 1;
            __atomic_store_n(&lut_engine_max_still_precision, lut_engine_settings.still_max, __ATOMIC_RELAXED);
            __atomic_store_n(&lut_engine_opacity_effective,
                             lut_engine_clamp_opacity((unsigned int)lut_engine_settings.opacity),
                             __ATOMIC_RELEASE);
            lut_engine_sync_preview_choice();
            strcpy(requested, lut_engine_settings.active);
            /* A saved active LUT is a committed film choice. The native
             * profile may still contain the film used before that choice. */
            force_provia = requested[0] != 0;
            startup_revision = ++request_revision;
        }
        __sync_lock_release(&incoming_lock);
    }
    int in_rec = FM_LutsProvider_inRec();
    if (in_rec) {
        if (play_bank) __atomic_store_n(&play_bank, 0, __ATOMIC_RELEASE);
        if (play_state != PLAY_IDLE) {
            play_state = PLAY_IDLE;
            play_token = 0;
            play_fingerprint = 0;
        }
    }
    int busy = FM_Cardio_busy();
    if (job.state == FM_CARDIO_BUSY) goto again;
    unsigned int wanted_revision = load.play ? play_token : request_revision;
    if (load.phase != IDLE && ((!in_rec && !load.play) ||
        load.revision != wanted_revision || load.epoch != epoch)) {
        if (load.phase == LIVE_TABLE && FM_Cardio_transferPending()) goto again;
        if (!FM_FilmLutRead_discard(&reader)) goto again;
        if (load.phase == LIVE_TABLE) release_writer();
        load.phase = IDLE;
        load.play = 0;
    }
    if (rec_idle() || (!in_rec && (play_state == PLAY_PENDING || load.play)))
        cleanup_retired();
    if (lut_engine_save_needed && lut_engine_settings_ready) {
        FM_NativeSettingsRequestSave(&section, 0);
        lut_engine_save_needed = 0;
    }
    if (!in_rec) {
        step_play(epoch);
        return;
    }
    if (!lut_engine_settings_ready) return;
    unsigned int active = current_bank(&active_bank);
    int commit = requested[0] || !focused[0];
    const char *path = requested[0] ? requested : commit ? lut_engine_settings.active : focused;
    if (!*path) {
        if (retired_tables && rec_idle()) goto again;
        return;
    }
    const struct lut_entry *entry = FM_LutCatalog_findEntry(path);
    /* At power-on the catalog checks every LUT on the card before it lists
     * any (about a minute on the camera). The saved choice is loaded at
     * once with the base of the current DR; the load checks the files
     * itself. If that fails, the choice waits for the catalog as before. */
    int early = !selectable(entry) && commit && !early_failed &&
                request_revision == startup_revision && FM_LutCatalog_loading();
    if (!selectable(entry) && !early) {
        if (FM_LutCatalog_loading()) goto again;
        return;
    }
    unsigned int dr = early ? (unsigned int)lut_engine_base_dr()
                            : (unsigned int)FM_LutEngine_entryBase(entry);
    unsigned int preview = current_bank(&preview_bank);
    if (!commit && active && !strcmp(path, banks[active - 1].path) && banks[active - 1].dr == dr) {
        if (preview != active) {
            hide_preview();
            publish(active, 0);
        }
        return;
    }
    unsigned int cached = commit ? active : preview;
    if (cached && banks[cached - 1].dr == dr && !strcmp(path, banks[cached - 1].path)) {
        if (requested[0]) publish(cached, 1);
        if (commit && late_table(cached)) retry(load.phase == IDLE ? LATE_TABLE_MS : RETRY_MS);
        return;
    }
    if (!rec_idle() || retired_tables) goto again;
    if (load.phase != IDLE) {
        if (load.dr != dr || strcmp(load.path, path)) ++request_revision;
        else advance(commit);
        if (load.phase == IDLE && failed_revision != request_revision && commit)
            lut_engine_post_step();
        goto again;
    }
    if (failed_revision == request_revision) {
        if (requested[0]) requested[0] = 0;
        return;
    }
    unsigned int inactive = active == 1 ? 2 : 1;
    if (commit && accepted_preview) {
        const struct LutBank *accepted = &banks[accepted_preview - 1];
        if (accepted->epoch == epoch && accepted->dr == dr && !strcmp(accepted->path, path)) {
            publish(accepted_preview, 1);
            lut_engine_post_step();
            return;
        }
        release_accepted_preview();
        if (retired_tables) goto again;
    }
    if (commit && preview && banks[preview - 1].dr == dr && !strcmp(path, banks[preview - 1].path)) {
        publish(preview, 1);
        lut_engine_post_step();
        return;
    }
    if (busy || !FM_Cardio_ready()) goto again;
    hide_preview();
    if (retired_tables) goto again;
    load.revision = request_revision;
    load.epoch = epoch;
    load.bank = inactive;
    load.dr = dr;
    load.early = (unsigned int)early;
    load.late = 0;
    load.play = 0;
    banks[inactive - 1].late_reads = 0;
    __atomic_store_n(&banks[inactive - 1].companion_revision, 0, __ATOMIC_RELEASE);
    strcpy(load.path, path);
    prepare_names(path);
    if (FM_Cardio_read(&job, load.folder, load.name, text, sizeof text) == 0)
        load.phase = RECIPE;
again:
    retry(RETRY_MS);
}

static void start(void)
{
    visible_epoch = FM_Cardio_mediaEpochSeen();
    (void)x70_settings_start(&section, 300);
}
FM_ON(FM_BootScreenOn, start);

static void card_completed(const struct FM_CardJobCompleted *event)
{
    if (event->job == &job) lut_engine_post_step();
}
FM_ON(FM_CardJobCompleted, card_completed);

static void card_changed(void) { lut_engine_post_step(); }
FM_ON(FM_CardChanged, card_changed);

/* Step on a mode or REC-idle change only; the snapshot also republishes on
 * shooting phases, where a step would only repeat the current recipe. */
static void mode_changed(void)
{
    static unsigned int seen = ~0u;
    const FM_CameraStateSnapshot snap = FM_CameraState_read();
    const unsigned int mode = snap.valid & FM_CAMERA_STATE_MODE ? snap.values.mode : 0xffu;
    const unsigned int idle = snap.valid & FM_CAMERA_STATE_REC_IDLE ? snap.values.recIdle : 0xffu;
    const unsigned int now = mode | idle << 8;
    if (now == seen) return;
    seen = now;
    lut_engine_post_step();
}
FM_ON(FM_CameraStateChanged, mode_changed);
