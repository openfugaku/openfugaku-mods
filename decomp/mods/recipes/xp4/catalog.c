/* Catalog, parse and slot names for the X-T3 recipes (recipes_xp4.h, README.md).
 *
 * Scan: lib/settings publishes this mod's SETTINGS.JSN section once the SD card's document
 * is read (FM_SettingsChanged, also after an SD card change), which is the SD card-ready event
 * here: a one-shot timer then lists FUJIMOD\CSETTING\*.JSN, then FUJIMOD\RECIPES\*.JSN,
 * with lib/cardio, and reads each file once to cache its display name. Every step is one
 * SD card job; the job's completion (FM_CardJobCompleted) arms the timer for the next step.
 * Nothing polls and nothing writes. (The X-T3 build has no FM_CardChanged or FM_Work.)
 *
 * Parse: the generated recipe schema (lib/settings). The schema already bounds color,
 * sharpness and NR to -4..+4, highlight and shadow to -2..+4 in half steps, wb shift to
 * +-9 and Kelvin to 2500..10000, so a file outside those bounds is refused whole (-22),
 * never clamped. Half-step tones are refused too (the X-T3 has whole steps). FX Blue and
 * clarity are parsed for the color-chrome and clarity mods. Controls the X-T3 has no
 * setting for (halation, borders, ISO, exposure compensation, ...) are read by the schema and ignored: this parser does not check
 * custom setting owners (that check lives in the X70 reader, ../format.c), so an unowned
 * value is not an error. The schema fills what a file omits with its default (DR 100,
 * WB auto, grain, color chrome and FX Blue off, clarity and tones 0), and those defaults are applied: a recipe
 * is a complete set. */
#include "x70mod.h"
#include "fm_work.h"
#include <string.h>
#include "recipes_xp4.h"
#include "../upgrade.h"
#include "fm_event.h"
#include "fm_cardio_events.h"
#include "x70_lifetime.h"
#include "fm_cardio.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "fm_recipe_codes.h"
#include "fm_recipe_document.h"
#include "fm_recipe_listing.h"
#include "fm_recipe_places.h"

#define XP4_PROCESSOR "xprocessor4"
#define TEXT_SIZE (RECIPES_XP4_FILE_MAX + 2) /* 2048-byte files, 1-byte oversize sentinel, NUL */
#define START_RETRIES 50        /* 100 ms apart: another user holds the SD card queue or the JSON workspace */

__attribute__((weak)) void FM_Log_text(const char *text, unsigned int value);
static unsigned int oversize_count;

static void log_oversize(const char *file, unsigned int bytes)
{
    ++oversize_count;
    if (FM_Log_text) {
        char msg[48];
        static const char prefix[] = "recipes: too large: ";
        int i = 0, j = 0;
        while (prefix[i]) { msg[i] = prefix[i]; ++i; }
        while (file && file[j] && i < (int)sizeof msg - 1) msg[i++] = file[j++];
        msg[i] = 0;
        FM_Log_text(msg, bytes);
    }
}

/* ---- Text helpers ------------------------------------------------------ */

static int upper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

static void stem(char *out, const char *file)
{
    int i = 0;
    while (file[i] && file[i] != '.' && i < RECIPES_XP4_NAME_MAX) { out[i] = (char)upper(file[i]); ++i; }
    out[i] = 0;
}

/* The menu label of a recipe: printable ASCII, uppercase, at most 31 characters, outer
 * spaces trimmed; the file stem when nothing is left. */
static void label(char *out, const char *raw, const char *file)
{
    int n = 0, i;
    for (i = 0; raw[i] && n < RECIPES_XP4_NAME_MAX; ++i) {
        unsigned char c = (unsigned char)raw[i];
        if (c < 32 || c > 126) continue;
        if (c == ' ' && n == 0) continue;
        out[n++] = (char)upper(c);
    }
    while (n && out[n - 1] == ' ') --n;
    out[n] = 0;
    if (!n) stem(out, file);
}

/* ---- Parse --------------------------------------------------------------- */

/* One bounded workspace for the schema check and the parse; not reentrant. */
static settings_recipe_t value X70_JSON_FILE_BUFFER(recipes_value);

static int tone_steps(double tone, signed char *out)
{
    int half = x70_json_to_int(tone * 2.0);
    if (RECIPES_XP4_TONE_SCALE == 1 && (half & 1)) return 0;
    *out = (signed char)(half * RECIPES_XP4_TONE_SCALE / 2);
    return 1;
}

int RecipesXp4_parse(RecipesXp4_Recipe *out, const char *file, const char *text, int length)
{
    RecipesXp4_Recipe r;
    int n;
    if (!out || !file || !FM_RecipeFile_valid(file)) return -22;
    n = FM_RecipeDocument_read(XP4_PROCESSOR, text, length, FM_RECIPE_KNOWN_FIELDS, &value);
    if (n < 0) return n == -16 ? -16 : -22;

    memset(&r, 0, sizeof r);
    label(r.name, value.name, file);
    strcpy(r.file, file);
    FM_RecipeFile_upper(r.file);
    r.film_key = RECIPES_XP4_FILM_NONE;
    if (value.film_simulation[0] && strlen(value.film_simulation) < sizeof r.film_name) {
        strcpy(r.film_name, value.film_simulation);
        r.film_key = (short)FM_RecipeCode_film(r.film_name);
        r.present |= RecipesXp4_FILM;
    }
    switch (value.dynamic_range) {
    case SETTINGS_RECIPE_DYNAMIC_RANGE_DR_AUTO: r.dr = 0; r.present |= RecipesXp4_DR; break;
    case SETTINGS_RECIPE_DYNAMIC_RANGE_DR_100: r.dr = 100; r.present |= RecipesXp4_DR; break;
    case SETTINGS_RECIPE_DYNAMIC_RANGE_DR_200: r.dr = 200; r.present |= RecipesXp4_DR; break;
    case SETTINGS_RECIPE_DYNAMIC_RANGE_DR_400: r.dr = 400; r.present |= RecipesXp4_DR; break;
    default: break;
    }
    if (value.white_balance.mode != SETTINGS_RECIPE_WHITE_BALANCE_MODE_UNSET) {
        r.wb = (unsigned char)(value.white_balance.mode - 1);
        r.present |= RecipesXp4_WB | RecipesXp4_SHIFT;
        if (r.wb == RecipesXp4_WB_KELVIN) {
            r.kelvin = (unsigned short)value.white_balance.kelvin;
            r.present |= RecipesXp4_KELVIN;
        }
        r.shift_r = (signed char)value.white_balance.shift_red;
        r.shift_b = (signed char)value.white_balance.shift_blue;
    }
    r.color = (signed char)value.color;
    r.sharpness = (signed char)value.sharpness;
    r.nr = (signed char)value.noise_reduction;
    if (!tone_steps(value.highlight, &r.highlight) || !tone_steps(value.shadow, &r.shadow)) return -22;
    r.present |= RecipesXp4_COLOR | RecipesXp4_SHARPNESS | RecipesXp4_NR | RecipesXp4_HIGHLIGHT | RecipesXp4_SHADOW;
    if (value.grain.roughness != SETTINGS_RECIPE_GRAIN_ROUGHNESS_UNSET) {
        r.grain = (unsigned char)(value.grain.roughness - 1);   /* OFF 0, WEAK 1, STRONG 2 */
        r.grain_large = value.grain.size == SETTINGS_RECIPE_GRAIN_SIZE_LARGE;
        r.present |= RecipesXp4_GRAIN;
    }
    if (value.color_chrome_effect != SETTINGS_RECIPE_COLOR_CHROME_EFFECT_UNSET) {
        r.chrome = (unsigned char)(value.color_chrome_effect - 1);
        r.present |= RecipesXp4_CHROME;
    }
    if (value.color_chrome_fx_blue != SETTINGS_RECIPE_COLOR_CHROME_FX_BLUE_UNSET) {
        r.chrome_blue = (unsigned char)(value.color_chrome_fx_blue - SETTINGS_RECIPE_COLOR_CHROME_FX_BLUE_OFF);
        r.present |= RecipesXp4_CHROME_BLUE;
    }
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    if (value.d_range_priority != SETTINGS_RECIPE_D_RANGE_PRIORITY_UNSET) {
        r.dr_priority = (unsigned char)(value.d_range_priority - SETTINGS_RECIPE_D_RANGE_PRIORITY_OFF);
        r.present |= RecipesXp4_DR_PRIORITY;
    }
#endif
    r.clarity = (signed char)value.clarity;     /* the schema bounds it to -5..+5 */
    r.present |= RecipesXp4_CLARITY;
    *out = r;
    return 0;
}

/* ---- Catalog ------------------------------------------------------------- */

enum { MODE_NONE, MODE_CLAIM, MODE_SCAN_PENDING, MODE_SCAN, MODE_LOAD_PENDING, MODE_LOAD };
enum { STEP_LIST, STEP_READ };

static RecipesXp4_Ref refs[RECIPES_XP4_MAX] X70_DATA_REGION_LATE(recipes_refs);
static char names[RECIPES_XP4_MAX][RECIPES_XP4_NAME_MAX + 1] X70_DATA_REGION_LATE(recipes_names);
static int count;
/* The list the last successful scan published; the chooser draws from it only, so it stays put
 * while a rescan rebuilds refs, names and count. */
static RecipesXp4_Ref cached_refs[RECIPES_XP4_MAX] X70_DATA_REGION_LATE(recipes_cached_refs);
static char cached_names[RECIPES_XP4_MAX][RECIPES_XP4_NAME_MAX + 1] X70_DATA_REGION_LATE(recipes_cached_names);
static int cached_count;
/* A finished scan waits here for the UI task to copy it into the cached list; no scan starts
 * meanwhile, so refs and names stay the finished catalog until the copy. */
static volatile int publish_pending;
static int publish_count;
static volatile int scan_state;         /* 0 idle, 1 scanning, 2 ready, negative errno */
static volatile int mode;
static int step, issued, read_index, retries;
static volatile int start_pending;
static struct x70_timer timer;
static unsigned int scan_epoch;
/* The listing entries during a scan and the file text during a read or load. */
static union { struct FM_CardioEntry entries[RECIPES_XP4_MAX]; char text[TEXT_SIZE]; } work X70_DATA_REGION_LATE(recipes_work);
static X70_SHARED struct FM_CardioJob job;
static struct FM_RecipeListing listing = {&job, work.entries, RECIPES_XP4_MAX, "*.JSN", 0, false};
static RecipesXp4_Recipe loaded;
static char loading_file[13];
static unsigned char loading_folder;
static RecipesXp4_LoadDone pending_done;
static RecipesXp4_ScanDone scan_listener;

void RecipesXp4_catalogOnScanned(RecipesXp4_ScanDone listener) { scan_listener = listener; }

static void timer_run(void);
/* Run the next step on the stock timer task after ms (restarting a pending delay). */
static int wake(unsigned int ms) { return x70_timer_start(&timer, X70_TIMER_ONESHOT, ms, timer_run); }

static void trigger_rescan(void)
{
    if (mode == MODE_NONE && !publish_pending && FM_Cardio_ready() &&
        __sync_bool_compare_and_swap(&start_pending, 0, 1)) {
        if (wake(1)) start_pending = 0;
    }
}

static int catalog_stale(int st)
{
    /* Stale means the epoch differs from the one the last scan started in (scan_epoch), so a
     * reader starts one rescan per epoch. A failed scan (negative) is reported as it is: only an
     * explicit scan retries it. */
    if (st == 2) return !FM_Cardio_ready() || FM_Cardio_mediaEpoch() != scan_epoch;
    return 0;
}

int RecipesXp4_catalogState(void)
{
    int st = scan_state;
    if (catalog_stale(st)) {
        trigger_rescan();
        return 0;
    }
    /* Never scanned (the boot scan was refused and no settings event followed): a reader starts one. */
    if (st == 0) trigger_rescan();
    return st;
}
void RecipesXp4_catalogRefresh(void) { (void)RecipesXp4_catalogState(); }
int RecipesXp4_catalogCount(void) { return RecipesXp4_catalogState() == 2 ? count : 0; }
/* UI task: copy the finished scan into the cached list the chooser draws, then allow the next scan. */
void RecipesXp4_catalogPublish(void)
{
    if (!publish_pending) return;
    memcpy(cached_refs, refs, sizeof(refs[0]) * (unsigned int)publish_count);
    memcpy(cached_names, names, sizeof(names[0]) * (unsigned int)publish_count);
    cached_count = publish_count;
    __sync_synchronize();
    publish_pending = 0;
}
/* The list the last successful scan published; never starts a scan or touches cardio. */
int RecipesXp4_catalogCachedCount(void) { return cached_count; }
const RecipesXp4_Ref *RecipesXp4_catalogCachedRef(int index)
{ return index >= 0 && index < cached_count ? &cached_refs[index] : 0; }
const char *RecipesXp4_catalogCachedName(int index)
{ return index >= 0 && index < cached_count ? cached_names[index] : 0; }
int RecipesXp4_catalogCachedFind(const char *file)
{
    int i;
    if (!file) return -1;
    for (i = 0; i < cached_count; ++i) if (FM_RecipeName_equal(cached_refs[i].file, file)) return i;
    return -1;
}

const RecipesXp4_Ref *RecipesXp4_catalogRef(int index)
{
    int n = RecipesXp4_catalogCount();
    if (index < 0) index += n;
    return index >= 0 && index < n ? &refs[index] : 0;
}

/* The cached display name of entry i (the file's "name" as a label, else its stem), or 0
 * out of range. */
const char *RecipesXp4_catalogName(int index)
{
    int n = RecipesXp4_catalogCount();
    if (index < 0) index += n;
    return index >= 0 && index < n ? names[index] : 0;
}

int RecipesXp4_catalogFind(const char *file)
{
    int i, n = RecipesXp4_catalogCount();
    if (!file) return -1;
    for (i = 0; i < n; ++i) if (FM_RecipeName_equal(refs[i].file, file)) return i;
    return -1;
}

/* Sorted by file name. */
static void sort_entries(void)
{
    int i, j;
    for (i = 1; i < count; ++i) {
        RecipesXp4_Ref ref = refs[i];
        char name[RECIPES_XP4_NAME_MAX + 1];
        memcpy(name, names[i], sizeof name);
        for (j = i - 1; j >= 0 && strcmp(refs[j].file, ref.file) > 0; --j) {
            refs[j + 1] = refs[j];
            memcpy(names[j + 1], names[j], sizeof name);
        }
        refs[j + 1] = ref;
        memcpy(names[j + 1], name, sizeof name);
    }
}

/* Add the listed folder; a name already listed (CSETTING is listed first) is kept. */
static void merge_listing(void)
{
    int i;
    for (i = 0; i < job.count && i < RECIPES_XP4_MAX && count < RECIPES_XP4_MAX; ++i) {
        const struct FM_CardioEntry *e = FM_RecipeListing_file(&listing, i);
        char file[FM_RECIPE_FILE_NAME];
        int k;
        if (!e) continue;
        strcpy(file, e->name);
        FM_RecipeFile_upper(file);
        for (k = 0; k < count; ++k) if (!strcmp(refs[k].file, file)) break;
        if (k < count) continue;
        if (e->bytes > RECIPES_XP4_FILE_MAX) {
            log_oversize(file, e->bytes);
            continue;
        }
        strcpy(refs[count].file, file);
        refs[count].folder = (unsigned char)listing.folder;
        stem(names[count], file);
        ++count;
    }
}

/* Publish the end of a scan: the state first, then the listener, so it reads the final catalog. */
static void scan_finish(int state)
{
    if (state == 2) {
        publish_count = count;
        publish_pending = 1;
    }
    __sync_synchronize();
    scan_state = state;
    mode = MODE_NONE;
    __sync_synchronize();
    if (scan_listener) scan_listener(state == 2 ? 0 : state, state == 2 ? count : 0);
}

enum { LIST_FAILURES = 3 };
static int list_failures;

static void scan_fail(int status)
{
    count = 0;
    scan_finish(status);
}

static void scan_restart(void)
{
    count = 0;
    step = STEP_LIST;
    issued = 0;
    FM_RecipeListing_restart(&listing);
}

/* Another SD card user holds the queue: try again shortly. */
static void scan_refused(void)
{
    if (++retries > START_RETRIES) scan_fail(-16);
    else (void)wake(100);
}

/* Whether the scan can go on now. */
static int list_step(void)
{
    switch (FM_RecipeListing_poll(&listing)) {
    case FM_RECIPE_LISTING:
        retries = 0;
        return job.state != FM_CARDIO_BUSY;
    case FM_RECIPE_LISTING_REFUSED:
        scan_refused();
        return 0;
    case FM_RECIPE_LISTING_FAILED:
        /* A listing that ended in failure (after cardio's own restarts) rescans the whole
         * catalog, a few times; a missing folder is reported as an end, so it is empty. */
        if (++list_failures > LIST_FAILURES) { scan_fail(-5); return 0; }
        scan_restart();
        (void)wake(1000);
        return 0;
    case FM_RECIPE_LISTED:
        break;
    }
    merge_listing();
    if (!FM_RecipeListing_next(&listing)) {
        step = STEP_READ;
        read_index = 0;
    }
    return 1;
}

/* A file that cannot be read, or is no JSON, keeps its stem; an oversized file is skipped with
 * a diagnostic logged. 0 while another owner has the JSON workspace. */
static int name_read(void)
{
    static struct FM_RecipeSummary summary;
    if (job.state == FM_CARDIO_DONE && job.length > RECIPES_XP4_FILE_MAX) {
        log_oversize(refs[read_index].file, (unsigned int)job.length);
        --count;
        if (read_index < count) {
            refs[read_index] = refs[count];
            memcpy(names[read_index], names[count], sizeof names[0]);
        }
        return 1;
    }
    if (job.state == FM_CARDIO_DONE) {
        int status = FM_RecipeDocument_summary(XP4_PROCESSOR, work.text, job.length, &summary);
        if (status == -16) return 0;
        if (!status) label(names[read_index], summary.name, refs[read_index].file);
    }
    ++read_index;
    return 1;
}

static void scan_step(void)
{
    while (mode == MODE_SCAN) {
        if (!FM_Cardio_ready() || FM_Cardio_mediaEpoch() != scan_epoch) {
            scan_fail(-19);
            return;
        }
        if (step == STEP_LIST) {
            if (!list_step()) return;
            continue;
        }
        if (issued) {
            if (job.state == FM_CARDIO_BUSY) return;
            if (!name_read()) { (void)wake(100); return; }
            issued = 0;
        }
        if (read_index >= count) {
            sort_entries();
            scan_finish(2);
            return;
        }
        issued = 1;
        __sync_synchronize();
        if (FM_Cardio_read(&job, FM_RecipeFolder_path(refs[read_index].folder), refs[read_index].file,
                           work.text, TEXT_SIZE)) {
            issued = 0;
            scan_refused();
            return;
        }
        retries = 0;
    }
}

static void start_scan_on_timer(void)
{
    scan_epoch = FM_Cardio_mediaEpoch();
    if (!FM_Cardio_ready()) { scan_fail(-19); return; }
    scan_state = 1;
    __sync_synchronize();
    scan_restart();
    retries = 0;
    list_failures = 0;
    mode = MODE_SCAN;
    __sync_synchronize();
    scan_step();
}

static void load_fail(void)
{
    RecipesXp4_LoadDone done = pending_done;
    pending_done = 0;
    mode = MODE_NONE;
    __sync_synchronize();
    if (done) done(0);
}

/* RecipesXp4_parse of the file as version 2. -16: call again. */
static int decode_file(void)
{
    int length = FM_RecipeUpgrade(work.text, job.length, work.text, TEXT_SIZE);
    if (length < 0) return length;
    if (length) job.length = length;    /* work.text is version 2 now, also for a second call */
    return RecipesXp4_parse(&loaded, loading_file, work.text, job.length);
}

static void load_step(void)
{
    RecipesXp4_LoadDone done;
    int ok = 0;
    if (job.state == FM_CARDIO_BUSY) return;
    if (job.state == FM_CARDIO_DONE) {
        if (job.length > RECIPES_XP4_FILE_MAX)
            log_oversize(loading_file, (unsigned int)job.length);
        else {
            int status = decode_file();
            if (status == -16 && ++retries <= START_RETRIES) { (void)wake(100); return; }
            ok = !status;
        }
    }
    done = pending_done;
    pending_done = 0;
    mode = MODE_NONE;
    __sync_synchronize();
    if (done) done(ok ? &loaded : 0);
}

static void start_load_on_timer(void)
{
    if (!FM_Cardio_ready()) { load_fail(); return; }
    mode = MODE_LOAD;
    __sync_synchronize();
    if (FM_Cardio_read(&job, FM_RecipeFolder_path(loading_folder), loading_file, work.text, TEXT_SIZE)) {
        mode = MODE_LOAD_PENDING;
        if (++retries > START_RETRIES) { load_fail(); return; }
        (void)wake(100);
        return;
    }
    retries = 0;
    load_step();
}

static void catalog_run(void)
{
    int m = mode;
    if (m == MODE_SCAN_PENDING) start_scan_on_timer();
    else if (m == MODE_SCAN) scan_step();
    else if (m == MODE_LOAD_PENDING) start_load_on_timer();
    else if (m == MODE_LOAD) load_step();
}

static void job_completed(const struct FM_CardJobCompleted *event)
{
    int m = mode;
    if ((m == MODE_SCAN || m == MODE_LOAD) && (!event->job || event->job == &job))
        (void)wake(1);
}
FM_ON(FM_CardJobCompleted, job_completed);

int RecipesXp4_catalogScan(void)
{
    int prev_state;
    if (!FM_Cardio_ready()) return -19;
    if (FM_Cardio_busy() || publish_pending) return -16;
    if (!__sync_bool_compare_and_swap(&mode, MODE_NONE, MODE_CLAIM)) return -16;
    prev_state = scan_state;
    scan_state = 1;
    start_pending = 0;
    __sync_synchronize();
    mode = MODE_SCAN_PENDING;
    __sync_synchronize();
    if (wake(1)) {
        if (__sync_bool_compare_and_swap(&mode, MODE_SCAN_PENDING, MODE_CLAIM)) {
            scan_state = prev_state;
            __sync_synchronize();
            mode = MODE_NONE;
            return -16;
        }
    }
    return 0;
}

int RecipesXp4_catalogLoad(const RecipesXp4_Ref *ref, RecipesXp4_LoadDone done)
{
    if (!ref || !done || !FM_RecipeFile_valid(ref->file) ||
        (ref->folder != FM_RECIPE_CSETTING && ref->folder != FM_RECIPE_RECIPES))
        return -22;
    if (!FM_Cardio_ready()) return -19;
    if (FM_Cardio_busy()) return -16;
    if (!__sync_bool_compare_and_swap(&mode, MODE_NONE, MODE_CLAIM)) return -16;
    strcpy(loading_file, ref->file);
    loading_folder = ref->folder;
    pending_done = done;
    retries = 0;
    __sync_synchronize();
    mode = MODE_LOAD_PENDING;
    __sync_synchronize();
    if (wake(1)) {
        if (__sync_bool_compare_and_swap(&mode, MODE_LOAD_PENDING, MODE_CLAIM)) {
            pending_done = 0;
            __sync_synchronize();
            mode = MODE_NONE;
            return -16;
        }
    }
    return 0;
}

/* An SD card whose document was read starts a scan; an SD card removed drops the listing.
 * Boot waits (boot_waits timer ticks at most) for an SD card that is not ready yet. */
enum { BOOT_WAITS = 80 };               /* 250 ms apart */
static int boot_waits;

static void auto_start(void)
{
    if (!FM_Cardio_ready()) {
        scan_state = 0;
        __sync_synchronize();
        count = 0;
        if (boot_waits > 0) { --boot_waits; start_pending = 1; (void)wake(250); }
        return;
    }
    boot_waits = 0;
    if (scan_state == 2 && FM_Cardio_mediaEpoch() == scan_epoch) return;
    if (RecipesXp4_catalogScan() == -16) { start_pending = 1; (void)wake(250); }
}

static void timer_run(void)
{
    catalog_run();
    if (mode == MODE_NONE && start_pending) {
        start_pending = 0;
        auto_start();
        if (mode == MODE_SCAN_PENDING) catalog_run();
    }
}

/* The scan at boot, independent of SETTINGS.JSN: the SD card may be busy with another loader or
 * not ready yet, and an unreadable SETTINGS.JSN publishes no FM_SettingsChanged to start it later. */
void RecipesXp4_catalogBoot(void)
{
    if (RecipesXp4_catalogScan() == 0) return;
    boot_waits = BOOT_WAITS;
    start_pending = 1;
    (void)wake(250);
}

/* ---- Slot names: SETTINGS.JSN "recipes" c1..c7 (read-only) --------------------- */

static char slot_file[RECIPES_XP4_SLOTS][13];
static char slots_buffer[512];

static int slots_decode(const char *text, int length)
{
    settings_recipes_t v;
    int slot;
    if (FM_RecipePlaces_decode(text, length, &v) < 0) return -22;
    for (slot = 1; slot <= RECIPES_XP4_SLOTS; ++slot) strcpy(slot_file[slot - 1], FM_RecipePlaces_slot(&v, slot));
    return 1;
}
/* Never saved: a refused encode keeps the SD card's previous section text. */
static int slots_encode(struct x70_json_writer *writer) { (void)writer; return -22; }
X70_SHARED struct x70_settings_file recipes_xp4_settings =
    X70_SETTINGS_SECTION("recipes", slots_decode, slots_encode, slots_buffer, sizeof slots_buffer, 0);

static void slots_boot(void) { (void)x70_settings_start(&recipes_xp4_settings, 100); }
FM_ON(FM_BootScreenOn, slots_boot);

const char *RecipesXp4_slotFile(int slot)
{
    if (slot < 1 || slot > RECIPES_XP4_SLOTS || !x70_settings_loaded(&recipes_xp4_settings)) return 0;
    return slot_file[slot - 1][0] ? slot_file[slot - 1] : 0;
}

/* The SD card's document was read (a missing file reads as defaults): the SD card is ready. */
static void settings_changed(const struct FM_SettingsChanged *event)
{
    if (event->file != &recipes_xp4_settings) return;
    start_pending = 1;
    wake(50);
}
FM_ON(FM_SettingsChanged, settings_changed);
