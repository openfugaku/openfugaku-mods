/* Host check of the X-T3 recipe parse and catalog name scan (../catalog.c). The SD card, event
 * and settings services are replaced here; the schema codecs are the real ones. */
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#define X70_DATA_REGION_LATE(name)        /* a link placement, nothing on the host */
#include "x70_json.h"
#include "../../upgrade.h"
#include "fm_recipe_document.h"

/* The shared JSON workspace is busy for the next calls of each kind. */
enum { UPGRADE, READ, JSON_CALLS };
static int json_busy[JSON_CALLS];
static int busy(int call)
{
    if (!json_busy[call]) return 0;
    --json_busy[call];
    return 1;
}
#define FM_RecipeUpgrade(...) (busy(UPGRADE) ? -16 : FM_RecipeUpgrade(__VA_ARGS__))
#define FM_RecipeDocument_read(...) (busy(READ) ? -16 : FM_RecipeDocument_read(__VA_ARGS__))
#include "../catalog.c"

/* ---- Services the catalog calls ------------------------------------------ */
static struct { const char *folder; const char *name; const char *text; } files[128];
static int file_count;
static int mock_ready = 1;
static unsigned int mock_epoch = 1;
static int mock_busy;
static int mock_list_fail_count;
static int mock_list_job_failed;
static int mock_read_fail_count;
static int mock_omit_bytes;
static int mock_emit_before_return = 1;
static int timer_wakes;
static unsigned int timer_last_ms;
static int log_calls;
static char last_log_text[64];
static unsigned int last_log_value;

void FM_Log_text(const char *text, unsigned int value)
{
    ++log_calls;
    if (text) {
        strncpy(last_log_text, text, sizeof last_log_text - 1);
        last_log_text[sizeof last_log_text - 1] = 0;
    }
    last_log_value = value;
}

static int scanned_events, scanned_status, scanned_count = -1;
static void on_scanned(int status, int n)
{
    ++scanned_events; scanned_status = status; scanned_count = status ? -1 : n;
    RecipesXp4_catalogPublish();        /* stands for the UI pass the chooser posts */
}
static int card_ready_calls;
int FM_Cardio_ready(void) { ++card_ready_calls; return mock_ready; }
unsigned int FM_Cardio_mediaEpoch(void) { return mock_epoch; }
int FM_Cardio_busy(void) { return mock_busy; }
void FM_CardJobCompleted_emit(const struct FM_CardJobCompleted *e) { job_completed(e); }
int x70_timer_start(struct x70_timer *t, unsigned int id, unsigned int ms, void (*cb)(void))
{ (void)t; (void)id; (void)cb; ++timer_wakes; timer_last_ms = ms; return 0; }
int x70_settings_start(struct x70_settings_file *f, int p) { (void)f; (void)p; return 0; }
int x70_settings_loaded(const struct x70_settings_file *f) { return f->decode != 0; }
void FM_NativeSettingsPublish(struct x70_settings_file *f) { (void)f; }

int FM_Cardio_list(struct FM_CardioJob *j, const char *folder, const char *pattern,
                    struct FM_CardioEntry *entries, int capacity)
{
    int i, n = 0;
    struct FM_CardJobCompleted ev;
    (void)pattern;
    if (mock_list_fail_count > 0) {
        --mock_list_fail_count;
        return -1;
    }
    j->entries = entries;
    for (i = 0; i < file_count && n < capacity; ++i) {
        if (strcmp(files[i].folder, folder)) continue;
        strcpy(entries[n].name, files[i].name);
        entries[n].attributes = 0;
        entries[n++].bytes = mock_omit_bytes ? 0u : (unsigned)strlen(files[i].text);
    }
    j->count = j->seen = n;
    j->op = FM_CARDIO_LIST;
    j->state = FM_CARDIO_DONE;
    if (mock_list_job_failed > 0) {
        --mock_list_job_failed;
        j->count = j->seen = 0;
        j->state = FM_CARDIO_FAILED;
        j->status = 9;
    }
    if (mock_emit_before_return) {
        ev.job = j;
        ev.state = FM_CARDIO_DONE;
        ev.status = 0;
        FM_CardJobCompleted_emit(&ev);
    }
    return 0;
}
int FM_Cardio_read(struct FM_CardioJob *j, const char *folder, const char *name,
                    char *buffer, int size)
{
    int i;
    struct FM_CardJobCompleted ev;
    if (mock_read_fail_count > 0) {
        --mock_read_fail_count;
        return -1;
    }
    j->op = FM_CARDIO_READ;
    j->state = FM_CARDIO_FAILED;
    for (i = 0; i < file_count; ++i) {
        int n;
        if (strcmp(files[i].folder, folder) || strcmp(files[i].name, name)) continue;
        n = (int)strlen(files[i].text);
        if (n > size - 1) n = size - 1;
        memcpy(buffer, files[i].text, (size_t)n);
        buffer[n] = 0;
        j->length = n;
        j->state = FM_CARDIO_DONE;
    }
    if (mock_emit_before_return) {
        ev.job = j;
        ev.state = j->state;
        ev.status = j->state == FM_CARDIO_DONE ? 0 : -5;
        FM_CardJobCompleted_emit(&ev);
    }
    return 0;
}

/* ---- Fixtures ------------------------------------------------------------------ */
/* A preloaded recipe: Kelvin white balance, grain, color chrome, FX Blue and grain size. */
static const char classic[] =
    "{\"protected\":true,\"schema_version\":2,\"name\":\"Classic Continental\",\"author\":\"A\","
    "\"film_simulation\":\"Classic Chrome\",\"dynamic_range\":\"dr_auto\","
    "\"white_balance\":{\"mode\":\"kelvin\",\"kelvin\":6300,\"shift_red\":3,\"shift_blue\":-2},\"highlight\":-1,"
    "\"shadow\":1,\"color\":-1,\"sharpness\":-2,\"noise_reduction\":0,"
    "\"shooting\":{\"iso\":\"auto_1\","
    "\"auto_iso\":{\"preset_1\":{\"base\":200,\"maximum\":1600,\"min_shutter_denominator\":60}}},"
    "\"grain\":{\"roughness\":\"strong\",\"size\":\"small\"},\"color_chrome_effect\":\"weak\","
    "\"color_chrome_fx_blue\":\"weak\",\"clarity\":2,\"description\":\"x\"}";
/* The X-T3 values override the shared ones. */
static const char overridden[] =
    "{\"schema_version\":2,\"name\":\"Mixed\",\"film_simulation\":\"Provia\",\"color\":1,\"highlight\":4,"
    "\"overrides\":{\"xprocessor4\":{\"color\":4,\"highlight\":2,\"shadow\":-2,\"sharpness\":4,"
    "\"noise_reduction\":-4,\"dynamic_range\":\"dr400\",\"white_balance\":{\"mode\":\"daylight\"}},"
    "\"xprocessor5\":{\"color\":-4}}}";
static const char out_of_range[] = "{\"schema_version\":2,\"name\":\"Hot\",\"color\":5}";
static const char half_step[] = "{\"schema_version\":2,\"name\":\"Half\",\"highlight\":1.5}";
static const char not_json[] = "{\"schema_version\":2,\"name\":";

static void make_padded_recipe(char *buf, int target_len, const char *name)
{
    int prefix_len, i;
    sprintf(buf, "{\"schema_version\":2,\"name\":\"%s\"", name);
    prefix_len = (int)strlen(buf);
    for (i = prefix_len; i < target_len - 1; ++i) buf[i] = ' ';
    buf[target_len - 1] = '}';
    buf[target_len] = 0;
}

static int check_parse(void)
{
    RecipesXp4_Recipe r;
    static char exact2k[RECIPES_XP4_FILE_MAX + 1];
    static char over2k[RECIPES_XP4_FILE_MAX + 2];
    unsigned int all = RecipesXp4_FILM | RecipesXp4_DR | RecipesXp4_WB | RecipesXp4_KELVIN | RecipesXp4_SHIFT |
        RecipesXp4_COLOR | RecipesXp4_HIGHLIGHT | RecipesXp4_SHADOW | RecipesXp4_SHARPNESS |
        RecipesXp4_NR | RecipesXp4_GRAIN | RecipesXp4_CHROME | RecipesXp4_CHROME_BLUE | RecipesXp4_CLARITY;

    assert(RecipesXp4_parse(&r, "classcon.jsn", classic, (int)strlen(classic)) == 0);
    assert(!strcmp(r.name, "CLASSIC CONTINENTAL") && !strcmp(r.file, "CLASSCON.JSN"));
    assert(!strcmp(r.film_name, "Classic Chrome") && r.film_key == 0xb);
    assert(r.dr == 0 && r.wb == RecipesXp4_WB_KELVIN && r.kelvin == 6300);
    assert(r.shift_r == 3 && r.shift_b == -2);
    assert(r.color == -1 && r.highlight == -1 && r.shadow == 1 && r.sharpness == -2 && r.nr == 0);
    assert(r.grain == 2 && r.chrome == 1 && r.chrome_blue == 1 && r.clarity == 2);
    assert(r.present == all);

    assert(RecipesXp4_parse(&r, "MIXED.JSN", overridden, (int)strlen(overridden)) == 0);
    assert(r.color == 4 && r.highlight == 2 && r.shadow == -2 && r.sharpness == 4 && r.nr == -4);
    assert(r.dr == 400 && r.wb == RecipesXp4_WB_DAYLIGHT && !(r.present & RecipesXp4_KELVIN));
    assert(r.film_key == 1 && !strcmp(r.film_name, "Provia"));
    assert(r.grain == 0 && r.chrome == 0 && (r.present & RecipesXp4_GRAIN));
    /* Omitted FX Blue and clarity are the schema's OFF and 0, applied as a complete set. */
    assert(r.chrome_blue == 0 && r.clarity == 0);
    assert((r.present & RecipesXp4_CHROME_BLUE) && (r.present & RecipesXp4_CLARITY));

    /* The shipped LEICA X recipe swaps its X70 card film for Classic Chrome on this body. */
    {
        static char leica[RECIPES_XP4_FILE_MAX + 2];
        FILE *f = fopen("../card-films/builtin/leica-x/FUJIMOD/RECIPES/LEICAX.JSN", "rb");
        int n;
        if (!f) f = fopen("decomp/mods/card-films/builtin/leica-x/FUJIMOD/RECIPES/LEICAX.JSN", "rb");
        assert(f);
        n = (int)fread(leica, 1, sizeof leica - 1, f);
        fclose(f);
        assert(RecipesXp4_parse(&r, "LEICAX.JSN", leica, n) == 0);
        assert(!strcmp(r.name, "LEICA X") && !strcmp(r.film_name, "Classic Chrome") && r.film_key == 0xb);
        assert(r.color == 4 && r.nr == -4 && r.highlight == -1 && r.shadow == 0 && r.chrome == 2 && r.grain == 0);
    }

    /* Every preloaded recipe loads here. Half-step HIGHLIGHT/SHADOW, which this body refuses, reach it
     * only through overrides.xprocessor4 as whole steps rounded away from zero; EXR II (exr2) and the
     * X-T20 (xprocessor-pro) keep the half steps, and files without them resolve alike everywhere. */
    {
        static const char *const dirs[] = {"../recipes/optional/preloaded/FUJIMOD/RECIPES",
                                           "decomp/mods/recipes/optional/preloaded/FUJIMOD/RECIPES"};
        static char text[RECIPES_XP4_FILE_MAX + 2], path[512], effective[4096];
        static settings_recipe_t exr2, pro, xp4;
        struct dirent *entry;
        DIR *dir = opendir(dirs[0]);
        const char *base = dirs[0];
        int files = 0, half = 0;
        if (!dir) dir = opendir(base = dirs[1]);
        assert(dir);
        while ((entry = readdir(dir))) {
            size_t len = strlen(entry->d_name);
            FILE *f;
            int n;
            if (len < 5 || strcmp(entry->d_name + len - 4, ".JSN")) continue;
            snprintf(path, sizeof path, "%s/%s", base, entry->d_name);
            f = fopen(path, "rb");
            assert(f);
            n = (int)fread(text, 1, sizeof text - 1, f);
            fclose(f);
            assert(n <= RECIPES_XP4_FILE_MAX);
            assert(RecipesXp4_parse(&r, entry->d_name, text, n) == 0);
#define RESOLVE(processor, out) do { int m = x70_json_resolve(text, n, processor, effective, (int)sizeof effective); \
            assert(m > 0 && !json_parse_settings_recipe_with_len(effective, (size_t)m, &out)); } while (0)
            RESOLVE("exr2", exr2);
            RESOLVE("xprocessor-pro", pro);
            RESOLVE("xprocessor4", xp4);
#undef RESOLVE
            assert(pro.highlight == exr2.highlight && pro.shadow == exr2.shadow);
            assert(r.highlight == xp4.highlight && r.shadow == xp4.shadow);
#define AWAY(v) ((v) == (int)(v) ? (v) : (v) > 0 ? (double)(int)(v) + 1 : (double)(int)(v) - 1)
            assert(xp4.highlight == AWAY(exr2.highlight) && xp4.shadow == AWAY(exr2.shadow));
#undef AWAY
            half += exr2.highlight != (int)exr2.highlight || exr2.shadow != (int)exr2.shadow;
            ++files;
        }
        closedir(dir);
        assert(files >= 50 && half > 0);
    }

    /* Exact RECIPES_XP4_FILE_MAX fits; +1 byte is refused. */
    make_padded_recipe(exact2k, RECIPES_XP4_FILE_MAX, "EXACT");
    make_padded_recipe(over2k, RECIPES_XP4_FILE_MAX + 1, "OVER");
    assert(RecipesXp4_parse(&r, "EXACT.JSN", exact2k, RECIPES_XP4_FILE_MAX) == 0);
    assert(!strcmp(r.name, "EXACT"));
    assert(RecipesXp4_parse(&r, "OVER.JSN", over2k, RECIPES_XP4_FILE_MAX + 1) == -22);

    /* Out of the X-T3's range, half-step tones, broken JSON and bad file names are refused. */
    assert(RecipesXp4_parse(&r, "HOT.JSN", out_of_range, (int)strlen(out_of_range)) == -22);
    assert(RecipesXp4_parse(&r, "HALF.JSN", half_step, (int)strlen(half_step)) == -22);
    assert(RecipesXp4_parse(&r, "BAD.JSN", not_json, (int)strlen(not_json)) == -22);
    assert(RecipesXp4_parse(&r, "toolongname.jsn", classic, (int)strlen(classic)) == -22);
    assert(RecipesXp4_parse(&r, "A.TXT", classic, (int)strlen(classic)) == -22);
    assert(RecipesXp4_parse(&r, "A.JSN", classic, 0) == -22);
    return 0;
}

/* Drive the timer task until scanning/pending settles. */
static void pump_timer(int max_steps)
{
    int guard;
    for (guard = 0; guard < max_steps && (mode != MODE_NONE || start_pending); ++guard)
        timer_run();
}

static void run_scan(void)
{
    assert(RecipesXp4_catalogScan() == 0);
    assert(RecipesXp4_catalogState() == 1);
    assert(RecipesXp4_catalogCount() == 0);
    pump_timer(400);
}

static int check_catalog(void)
{
    int i, wakes_before;
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\CSETTING", "ZETA.JSN", "{\"name\":\"zeta  film\",\"schema_version\":2}" };
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\CSETTING", "ALPHA.JSN",
        "{\"description\":\"{\\\"name\\\":\\\"nope\\\"}\",\"overrides\":{\"name\":\"deep\"},\"name\":\"Alpha \\u00e9 \\\"Q\\\"\"}" };
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\RECIPES", "ALPHA.JSN", "{\"name\":\"Old Alpha\"}" };
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\RECIPES", "NONAME.JSN", "{\"schema_version\":2}" };
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\RECIPES", "LONGNAME.JSN",
        "{\"name\":\"abcdefghijklmnopqrstuvwxyz0123456789 more\"}" };
    RecipesXp4_catalogOnScanned(on_scanned);
    wakes_before = timer_wakes;
    run_scan();
    assert(timer_wakes > wakes_before);
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 4);
    assert(scanned_events == 1 && scanned_status == 0 && scanned_count == 4);
    /* Sorted by file name; CSETTING wins the duplicate; names are cached uppercase. */
    assert(!strcmp(RecipesXp4_catalogRef(0)->file, "ALPHA.JSN") && RecipesXp4_catalogRef(0)->folder == FM_RECIPE_CSETTING);
    assert(!strcmp(RecipesXp4_catalogName(0), "ALPHA  \"Q\""));
    assert(!strcmp(RecipesXp4_catalogRef(1)->file, "LONGNAME.JSN"));
    assert(strlen(RecipesXp4_catalogName(1)) == RECIPES_XP4_NAME_MAX);
    assert(!strcmp(RecipesXp4_catalogName(2), "NONAME"));
    assert(!strcmp(RecipesXp4_catalogName(3), "ZETA  FILM"));
    assert(RecipesXp4_catalogRef(-1) == RecipesXp4_catalogRef(3) && RecipesXp4_catalogRef(4) == 0);
    assert(RecipesXp4_catalogFind("noname.jsn") == 2 && RecipesXp4_catalogFind("X.JSN") == -1);

    /* The table is bounded and the extra files are dropped. */
    file_count = 0;
    for (i = 0; i < 100; ++i) {
        static char text[100][2], name[100][13];
        sprintf(name[i], "R%03d.JSN", i);
        strcpy(text[i], "{");
        files[file_count++] = (typeof(files[0])){ i < 60 ? "FUJIMOD\\CSETTING" : "FUJIMOD\\RECIPES", name[i], text[i] };
    }
    run_scan();
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == RECIPES_XP4_MAX);
    assert(!strcmp(RecipesXp4_catalogName(0), "R000") && RecipesXp4_catalogRef(0)->folder == FM_RECIPE_CSETTING);
    assert(RecipesXp4_catalogRef(95)->folder == FM_RECIPE_RECIPES);
    return 0;
}

static int check_epoch_and_failure(void)
{
    int prev_events, wakes, i;

    /* Set up a known catalog on epoch 1. */
    file_count = 0;
    mock_ready = 1;
    mock_epoch = 1;
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\CSETTING", "ONE.JSN", "{\"name\":\"One\"}" };
    run_scan();
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 1);

    /* Media epoch changes (SD card swapped): accessors treat old catalog as stale (0) and
     * schedule an asynchronous rescan rather than returning stale entries. */
    file_count = 0;
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\CSETTING", "TWO.JSN", "{\"name\":\"Two\"}" };
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\CSETTING", "THREE.JSN", "{\"name\":\"Three\"}" };
    mock_epoch = 2;
    assert(RecipesXp4_catalogState() == 0);
    assert(RecipesXp4_catalogCount() == 0);
    assert(RecipesXp4_catalogRef(0) == 0);
    assert(RecipesXp4_catalogName(0) == 0);
    assert(RecipesXp4_catalogFind("ONE.JSN") == -1);
    assert(start_pending == 1);
    pump_timer(400);
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 2);
    assert(RecipesXp4_catalogFind("TWO.JSN") == 1 && RecipesXp4_catalogFind("ONE.JSN") == -1);

    /* Transient busy retries succeed. */
    mock_list_fail_count = 3;
    mock_read_fail_count = 2;
    run_scan();
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 2);

    /* Sustained busy exceeds START_RETRIES and fails with -16; subsequent scan recovers. */
    prev_events = scanned_events;
    mock_list_fail_count = START_RETRIES + 5;
    run_scan();
    assert(RecipesXp4_catalogState() == -16 && RecipesXp4_catalogCount() == 0);
    assert(scanned_events == prev_events + 1 && scanned_status == -16);
    mock_list_fail_count = 0;
    run_scan();
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 2);

    /* A listing that ended in failure is rescanned, not published as a short catalog. */
    mock_list_job_failed = 1;
    run_scan();
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 2);
    mock_list_job_failed = 100;
    run_scan();
    assert(RecipesXp4_catalogState() == -5 && RecipesXp4_catalogCount() == 0);
    /* The failure stays reported: readers never rescan it, and the cached count starts nothing. */
    mock_list_job_failed = 100;
    run_scan();
    assert(RecipesXp4_catalogState() == -5);
    wakes = timer_wakes;
    for (i = 0; i < 5; ++i) assert(RecipesXp4_catalogState() == -5 && RecipesXp4_catalogCount() == 0);
    assert(timer_wakes == wakes && start_pending == 0 && mode == MODE_NONE);
    mock_list_job_failed = 0;
    run_scan();
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 2);

    /* A new epoch makes the catalog stale once: the reader starts one rescan, and finishing
     * it never starts another; the scan-complete refresh reads the cached list only. */
    mock_epoch = 10;
    assert(RecipesXp4_catalogCachedCount() == 2);
    assert(RecipesXp4_catalogState() == 0 && start_pending == 1);
    pump_timer(400);
    assert(scan_state == 2 && scan_epoch == 10 && mode == MODE_NONE);
    wakes = timer_wakes;
    for (i = 0; i < 5; ++i) assert(RecipesXp4_catalogCount() == 2);
    assert(timer_wakes == wakes && start_pending == 0 && mode == MODE_NONE);
    /* A scan that ends failed because the SD card went away is reported failed, not retried. */
    assert(RecipesXp4_catalogScan() == 0);
    mock_ready = 0;
    pump_timer(400);
    mock_ready = 1;
    assert(RecipesXp4_catalogState() == -19 && RecipesXp4_catalogCachedCount() == 2);
    wakes = timer_wakes;
    for (i = 0; i < 5; ++i) assert(RecipesXp4_catalogCount() == 0);
    assert(timer_wakes == wakes && start_pending == 0 && mode == MODE_NONE);
    run_scan();
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 2);

    /* Removing the SD card invalidates the catalog without arming a scan while absent. */
    mock_ready = 0;
    mock_epoch = 3;
    assert(RecipesXp4_catalogState() == 0 && RecipesXp4_catalogCount() == 0);
    assert(start_pending == 0);
    mock_ready = 1;

    /* The published list survives a rescan in flight and a failed scan, and reading it never
     * touches the SD card service. */
    file_count = 0;
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\CSETTING", "A.JSN", "{\"name\":\"A\"}" };
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\CSETTING", "B.JSN", "{\"name\":\"B\"}" };
    mock_epoch = 20;
    run_scan();
    assert(RecipesXp4_catalogCachedCount() == 2);
    file_count = 0;
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\CSETTING", "C.JSN", "{\"name\":\"C\"}" };
    assert(RecipesXp4_catalogScan() == 0);
    assert(scan_state == 1);
    card_ready_calls = 0;
    assert(RecipesXp4_catalogCachedCount() == 2);
    assert(!strcmp(RecipesXp4_catalogCachedName(0), "A") && !strcmp(RecipesXp4_catalogCachedName(1), "B"));
    assert(!strcmp(RecipesXp4_catalogCachedRef(1)->file, "B.JSN") && RecipesXp4_catalogCachedFind("b.jsn") == 1);
    assert(RecipesXp4_catalogCachedRef(2) == 0 && RecipesXp4_catalogCachedName(-1) == 0);
    assert(card_ready_calls == 0);
    pump_timer(400);
    assert(RecipesXp4_catalogCachedCount() == 1 && !strcmp(RecipesXp4_catalogCachedName(0), "C"));
    /* A finished scan of zero recipes publishes an empty list. */
    file_count = 0;
    run_scan();
    assert(scan_state == 2 && RecipesXp4_catalogCachedCount() == 0);
    return 0;
}

static int done_calls;
static const RecipesXp4_Recipe *done_recipe;
static const RecipesXp4_Ref *chain_ref;
static void loaded_cb(const RecipesXp4_Recipe *recipe) { ++done_calls; done_recipe = recipe; }
static void chain_cb(const RecipesXp4_Recipe *recipe)
{
    ++done_calls;
    done_recipe = recipe;
    if (chain_ref) {
        const RecipesXp4_Ref *next = chain_ref;
        chain_ref = 0;
        assert(RecipesXp4_catalogLoad(next, loaded_cb) == 0);
    }
}

/* A file Fujimod 0.3.1 or older saved lists by name and loads its values. */
static void check_version_1(void)
{
    static const char old[] =
        "{\"name\":\"Old\",\"white_balance\":\"kelvin\",\"wb_kelvin\":6300,\"white_balance_red\":3,"
        "\"high_iso_nr\":-2,\"grain_roughness\":\"strong\",\"iso\":-1}";
    RecipesXp4_Ref ref = { "OLD.JSN", FM_RECIPE_CSETTING };
    file_count = 0;
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\CSETTING", "OLD.JSN", old };
    run_scan();
    assert(RecipesXp4_catalogCount() == 1 && !strcmp(RecipesXp4_catalogName(0), "OLD"));
    done_calls = 0;
    done_recipe = 0;
    assert(RecipesXp4_catalogLoad(&ref, loaded_cb) == 0);
    pump_timer(2);
    assert(done_calls == 1 && done_recipe);
    assert(done_recipe->wb == RecipesXp4_WB_KELVIN && done_recipe->kelvin == 6300 && done_recipe->shift_r == 3);
    assert(done_recipe->nr == -2 && done_recipe->grain == 2);

    /* Another user of the JSON workspace delays the load; it does not make the file a bad one. */
    for (int call = 0; call < JSON_CALLS; ++call) {
        done_calls = 0;
        done_recipe = 0;
        json_busy[call] = 2;
        assert(RecipesXp4_catalogLoad(&ref, loaded_cb) == 0);
        timer_run();
        assert(!done_calls && mode == MODE_LOAD && timer_last_ms == 100);
        pump_timer(START_RETRIES);
        assert(done_calls == 1 && done_recipe && !json_busy[call]);
        assert(done_recipe->kelvin == 6300 && done_recipe->nr == -2 && done_recipe->grain == 2);
    }
    /* A workspace that stays busy ends the load. */
    done_calls = 0;
    done_recipe = &loaded;
    json_busy[READ] = 2 * START_RETRIES;
    assert(RecipesXp4_catalogLoad(&ref, loaded_cb) == 0);
    pump_timer(2 * START_RETRIES);
    assert(done_calls == 1 && !done_recipe && mode == MODE_NONE);
    json_busy[READ] = 0;
}

static int check_oversize(void)
{
    static char exact2k[RECIPES_XP4_FILE_MAX + 1];
    static char over2k[RECIPES_XP4_FILE_MAX + 2];
    static char big3k[3001];
    RecipesXp4_Ref bad_ref = { "OVER2K.JSN", FM_RECIPE_CSETTING };
    unsigned int prev_oversize;
    int prev_log;

    make_padded_recipe(exact2k, RECIPES_XP4_FILE_MAX, "EXACT");
    make_padded_recipe(over2k, RECIPES_XP4_FILE_MAX + 1, "OVER");
    make_padded_recipe(big3k, 3000, "BIG");

    file_count = 0;
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\CSETTING", "EXACT2K.JSN", exact2k };
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\CSETTING", "OVER2K.JSN", over2k };
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\RECIPES", "BIG.JSN", big3k };

    /* Listing details present: oversized files skipped during merge_listing with diagnostic. */
    prev_oversize = oversize_count;
    prev_log = log_calls;
    mock_omit_bytes = 0;
    run_scan();
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 1);
    assert(!strcmp(RecipesXp4_catalogRef(0)->file, "EXACT2K.JSN"));
    assert(!strcmp(RecipesXp4_catalogName(0), "EXACT"));
    assert(oversize_count == prev_oversize + 2 && log_calls == prev_log + 2);
    assert(strstr(last_log_text, "BIG.JSN") != 0 && last_log_value == 3000);

    /* Listing details unavailable (bytes == 0): oversized files caught in STEP_READ via TEXT_SIZE. */
    prev_oversize = oversize_count;
    prev_log = log_calls;
    mock_omit_bytes = 1;
    run_scan();
    mock_omit_bytes = 0;
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 1);
    assert(!strcmp(RecipesXp4_catalogRef(0)->file, "EXACT2K.JSN"));
    assert(oversize_count == prev_oversize + 2 && log_calls == prev_log + 2);

    /* Direct catalogLoad of an oversized file refuses it and logs a diagnostic. */
    done_calls = 0;
    done_recipe = (const RecipesXp4_Recipe *)1;
    prev_oversize = oversize_count;
    prev_log = log_calls;
    assert(RecipesXp4_catalogLoad(&bad_ref, loaded_cb) == 0);
    pump_timer(20);
    assert(done_calls == 1 && done_recipe == 0);
    assert(oversize_count == prev_oversize + 1 && log_calls == prev_log + 1);
    assert(strstr(last_log_text, "OVER2K.JSN") != 0 && last_log_value == RECIPES_XP4_FILE_MAX + 1);
    return 0;
}

static int check_load(void)
{
    const RecipesXp4_Ref *ref;
    int wakes_before;
    file_count = 0;
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\CSETTING", "CLASSCON.JSN", classic };
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\RECIPES", "MIXED.JSN", overridden };
    run_scan();
    assert(RecipesXp4_catalogCount() == 2);
    ref = RecipesXp4_catalogRef(0);
    assert(!strcmp(RecipesXp4_catalogName(0), "CLASSIC CONTINENTAL"));
    assert(RecipesXp4_catalogLoad(ref, 0) == -22);
    done_calls = 0;
    done_recipe = 0;
    wakes_before = timer_wakes;
    assert(RecipesXp4_catalogLoad(ref, loaded_cb) == 0 && !done_calls);
    assert(RecipesXp4_catalogLoad(ref, loaded_cb) == -16);
    timer_run();
    /* Immediate completion inside FM_Cardio_read does not lose wakeups or lock mode. */
    assert(timer_wakes > wakes_before);
    assert(done_calls == 1 && done_recipe && done_recipe->kelvin == 6300);
    assert(mode == MODE_NONE);

    /* Callback may immediately start the next load. */
    done_calls = 0;
    done_recipe = 0;
    chain_ref = RecipesXp4_catalogRef(1);
    assert(RecipesXp4_catalogLoad(ref, chain_cb) == 0);
    pump_timer(20);
    assert(done_calls == 2 && done_recipe && done_recipe->dr == 400);
    return 0;
}

/* The boot scan does not depend on SETTINGS.JSN: a refused start (SD card busy or not ready) is
 * retried by the timer, and a reader of a never scanned catalog starts a scan. */
static int check_boot(void)
{
    file_count = 0;
    files[file_count++] = (typeof(files[0])){ "FUJIMOD\\RECIPES", "BOOT.JSN", "{\"name\":\"Boot\"}" };
    scan_state = 0; count = 0; mode = MODE_NONE; start_pending = 0; mock_busy = 1; mock_ready = 1;
    RecipesXp4_catalogBoot();
    assert(start_pending == 1 && RecipesXp4_catalogState() == 0);
    pump_timer(3);                      /* still busy: keeps waiting */
    assert(start_pending == 1);
    mock_busy = 0;
    pump_timer(400);
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 1);

    /* SD card not ready yet at boot, ready a little later. */
    scan_state = 0; count = 0; start_pending = 0; mock_ready = 0;
    RecipesXp4_catalogBoot();
    pump_timer(3);
    assert(start_pending == 1 && RecipesXp4_catalogState() == 0);
    mock_ready = 1;
    pump_timer(400);
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 1);

    /* Nothing started one: the first reader does. */
    scan_state = 0; count = 0; start_pending = 0;
    assert(RecipesXp4_catalogState() == 0 && start_pending == 1);
    pump_timer(400);
    assert(RecipesXp4_catalogState() == 2 && RecipesXp4_catalogCount() == 1);
    return 0;
}

int main(void)
{
    check_parse();
    check_catalog();
    check_epoch_and_failure();
    check_version_1();
    check_oversize();
    check_load();
    check_boot();
    puts("catalog ok");
    return 0;
}
