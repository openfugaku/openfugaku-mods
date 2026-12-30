/* The EXR II film stage: the look source's answer in the scan builders, for stills and live view. */
#include "../include/fm_film_noise.h"
#include "api.h"
#include "x70mod.h"
#include "include/fm_film_exr2.h"
#include "include/fm_film_still_options.h"
#include "include/fm_film_tables_exr2.h"
#include "imaging/engine/image_engine_state.h"
#include "capture/record/operation_callbacks.h"
#include "capture/reccont/reccont.h"
#include "storage/dcf/dcf_state.h"
#include "connectivity/ptp/vendor/imaging_config/scan_byte_gain.h"
#include "connectivity/ptp/vendor/imaging_config/scan_initial_nine_bit.h"
#include "connectivity/ptp/vendor/imaging_config/scan_parameter_record.h"
#include "connectivity/ptp/vendor/imaging_config/scan_option_layout.h"
#include "connectivity/ptp/vendor/imaging_config/configuration_lookup.h"
#include "ui/record/ui_input_settings.h"

extern int capture_selected_setting_code(struct stage_state *capture);
extern struct shared_ui_input_settings ui_input_settings;
#define MOVIE_MODE 0x2c

/* Narrow views of the stock scan_options ABI, verified in scan_option_layout.h.
 * Preserve the stock processing index 0, whose tables and gains are valid in
 * every color space. option_114 carries the native enum in color contexts;
 * stock indexes option_114 only when option_108 == 2 (monochrome).
 * The marker is local to each processing context, never a global selection. */
static unsigned int word(const void *dev, unsigned int offset)
{
    return *(const unsigned int *)((const unsigned char *)dev + offset);
}

unsigned int FM_FilmExr2_captureFilm(const void *stage)
{
    return word(stage, FILM_CAPTURE_OFFSET);
}

static FM_FilmAnswer ask(const void *dev, FM_FilmPurpose purpose, unsigned int stored, FM_FilmId *film, FM_FilmLook *look)
{
    const FM_FilmDevelopment development = {
        .purpose = purpose, .stored = stored,
        .color_space = dev && word(dev, 0x10c) == 1 ? FM_FILM_ADOBE_RGB : FM_FILM_SRGB,
    };
    return FM_FilmEngine_ask(&development, film, look);
}

FM_FilmAnswer FM_FilmExr2_lookOf(unsigned int stored, FM_FilmId *film, FM_FilmLook *look)
{
    return ask(0, FM_FILM_STILL, stored, film, look);
}

/* The film a stored value develops with, and whether it is an added one. */
static int added_film(unsigned int stored, FM_FilmId *film)
{
    return ask(0, FM_FILM_LIVE_VIEW, stored, film, 0) != FM_FILM_STOCK;
}

/* Whether a context's film marker names an added film. */
static int added_marker(unsigned int marker)
{
    FM_FilmId film;
    return added_film(marker, &film) && film == marker;
}

static int movie_film(unsigned int selected)
{
    FM_FilmId film;
    return ui_input_settings.record_mode == MOVIE_MODE && FM_FilmEngine_askMovie(selected, &film) && film == selected;
}
static void prepare_recipe_context(void *dev,unsigned int selected)
{
    if (word(dev,0x104)==1 && word(dev,0xe8)==0 &&
        word(dev,0xec)==1 && added_marker(selected) && movie_film(selected))
        *(unsigned int *)((char *)dev+0xec)=0;
}
/* Record imports publish +0xec after the film setters. The stage importer
 * writes it before them; capture the same policy at either native order. */
void configuration_set_fieldec(int request,int value)
{
    void *dev=(void *)request;
    *(int *)((char *)dev+0xec)=value;
    prepare_recipe_context(dev,word(dev,0x114));
}
FM_OVERRIDE(configuration_set_fieldec);

/* The look a context develops with, copied to *look; 0 when it is the camera's own. */
static const struct film_recipe *recipe(const void *dev, FM_FilmLook *look);
/* AUTO's completion record replaces film fields after ordinary serialization.
 * Rebuild those fields through their existing builders, preserving all other
 * completion data and the context's native scalar controls. */
int film_apply_automatic_record(struct operation_callback_record *record,int serialized)
{
    int status=operation_callbacks_apply_record(record,serialized);
    void *options=(void *)(serialized-0x268);
    void *configuration=(void *)(serialized+0x101c);
    FM_FilmLook look;
    if (record && operation_callback_state.enabled==1 && recipe(options, &look)) {
        scan_copy_configuration48(options,configuration);
        scan_copy_configuration24(options,configuration);
        scan_copy_configuration_parts(options,configuration);
        scan_copy_config_halfword_block_via_scratch16((int)options,(int)configuration);
    }
    return status;
}
FM_HOOK_CALL(dcfu_import_scan_configuration, operation_callbacks_apply_record, 1, film_apply_automatic_record);
FM_HOOK_CALL(dcfu_import_scan_record, operation_callbacks_apply_record, 1, film_apply_automatic_record);

/* A still's look is copied once, before its first builder (still_options.c: stock's three capture callers). */
static FM_FilmLook still_look;
static int still_added;

static int look_of(const void *dev, FM_FilmPurpose purpose, FM_FilmLook *look)
{
    unsigned int selected=word(dev,0x114);
    FM_FilmId film;
    /* Advanced-filter branches keep their stock curves/color treatment. */
    if (word(dev, 0x108) != 0 || word(dev, 0x104) != 1 ||
        word(dev, 0xe8) != 0 || word(dev,0xec)!=0)
        return 0;
    /* A film whose look is not loaded (yet) develops as PROVIA. */
    return ask(dev, purpose, selected, &film, look) == FM_FILM_ADDED && film == selected;
}

void FM_FilmExr2_takeStillLook(const void *options)
{
    still_added = look_of(options, FM_FILM_STILL, &still_look);
}

static const struct film_recipe *recipe(const void *dev, FM_FilmLook *look)
{
    if (FM_FilmExr2_developsStill(dev)) {
        /* The gain builder borrows another film's group while it reads its table. */
        if (!still_added || word(dev, 0x108) != 0)
            return 0;
        *look = still_look;
        return &look->recipe;
    }
    return look_of(dev, FM_FILM_LIVE_VIEW, look) ? &look->recipe : 0;
}

/* Stock dirty flags track scalar film IDs, not edits to a card recipe.
 * Keep the request pending through the recording task and serialize all recipe
 * groups together at its normal image-pipeline publication boundary.
 * Low half: selected + 1 (0: none); high half: a request count, so a
 * publication consumes only the request it copied, not one made meanwhile. */
X70_SHARED static volatile unsigned int refresh_film;
#define REFRESH_FILM(value) ((value) & 0xffffu)

static void request_refresh(unsigned int selected)
{
    refresh_film = (refresh_film & ~0xffffu) + 0x10000u + (selected + 1u);
}

static int refresh_pending(unsigned int selected)
{
    unsigned int film = REFRESH_FILM(refresh_film);
    return film && film == selected + 1u;
}

FM_FilmRefresh FM_FilmEngine_refresh(FM_FilmId film)
{
    request_refresh(film);
    return FM_FILM_REFRESH_PENDING;
}

bool FM_FilmEngine_developing(const void *build, FM_FilmId *film) { (void)build; (void)film; return false; }

FM_FilmRefresh FM_FilmEngine_refreshState(FM_FilmId film)
{
    return refresh_pending(film) ? FM_FILM_REFRESH_PENDING : FM_FILM_REFRESH_DONE;
}

/* Recipe edits retain the film ID. Request the stock film-change operation
 * while the shared film library has a live recipe rebuild to publish.
 * FILM_RECORD_FIELD is the film field compared by the located stock accessor
 * (X70 +0x8c, X30 +0x88). */
int record_setting_8c_changed(const struct reccont_settings *before,
                             const struct reccont_settings *after)
{
    return word(before, FILM_RECORD_FIELD) != word(after, FILM_RECORD_FIELD) ||
        refresh_pending(word(after, FILM_RECORD_FIELD));
}
FM_OVERRIDE(record_setting_8c_changed);

static void film_refresh_cached_recipe(const struct s53c_status_snapshot *source)
{
    int selected;
    dcfu_update_snapshot_value_58(source);
    profile_operation_store_output(word(source, 0x58), &selected);
    if (refresh_pending((unsigned int)selected) &&
        (dcf_change_flags.flags[12].value & 0x80))
        dcf_change_flags.flags[3].value |= 1;
}
/* The profile cache has its own same-ID comparison (01200d3c). Retain its
 * normal processing-admission bit while marking an edited recipe dirty. */
FM_HOOK_CALL(s53c_refresh_cached_profile, dcfu_update_snapshot_value_58, 1,
              film_refresh_cached_recipe);

/* The stored selection and its scan identity differ for hidden MONOCHROME.
 * Match the context's native group/filter pair before consuming its refresh. */
static int film_context_refresh_pending(const void *options, unsigned int request)
{
    FM_FilmId selected;
    FM_FilmLook look;
    int group, filter;
    if (!REFRESH_FILM(request)) return 0;
    if (added_film(REFRESH_FILM(request) - 1u, &selected))
        return word(options,0x114)==selected && recipe(options, &look)!=0;
    scan_translate_option_group(&group,selected);
    scan_translate_kind_8_9_10(&filter,selected);
    return word(options,0x104)==1 && word(options,0xe8)==0 &&
        word(options,0x108)==(unsigned int)group &&
        word(options,0x114)==(unsigned int)filter;
}

/* image_pipeline_read_configuration_fields applies configuration group n
 * (configuration_apply_group_n) when flag bit 16 + n is set. */
#define FILM_CONFIGURATION_GROUP(group) (1u << (16 + (group)))

static void film_publish_recipe_refresh(int *serialized, unsigned int flags)
{
    void *options = (char *)serialized - 0x268;
    void *configuration = (char *)serialized + 0x101c;
    unsigned int request = refresh_film;
    int refresh = film_context_refresh_pending(options, request);
    FM_FilmLook look;
    if (refresh && recipe(options, &look)) {
        scan_copy_configuration48(options, configuration);
        scan_copy_configuration24(options, configuration);
        scan_copy_configuration_parts(options, configuration);
        scan_copy_config_halfword_block_via_scratch16((int)options, (int)configuration);
        /* Native groups 4, 5, 6 and 8: gain/matrix/bands, color, curve,
         * and live-view chroma. Same-ID edits do not set these stock flags. */
        flags |= FILM_CONFIGURATION_GROUP(4) | FILM_CONFIGURATION_GROUP(5) |
                 FILM_CONFIGURATION_GROUP(6) | FILM_CONFIGURATION_GROUP(8);
    }
    ui_request_image_pipeline_read_configuration_fields(serialized, flags);
    if (refresh) (void)__sync_bool_compare_and_swap(&refresh_film, request, request & ~0xffffu);
}
FM_HOOK_CALL(dcfu_import_scan_configuration, ui_request_image_pipeline_read_configuration_fields, 1,
              film_publish_recipe_refresh);
FM_HOOK_CALL(dcfu_import_scan_record, ui_request_image_pipeline_read_configuration_fields, 1,
              film_publish_recipe_refresh);

void film_translate(int *out, unsigned int stored)
{
    FM_FilmId selected;
    /* Hook only the call in scan_set_option_108: out is dev + 0x108. */
    if (added_film(stored, &selected)) {
        *out = 0;
        prepare_recipe_context((char *)out-0x108,selected);
        out[3] = selected;
    } else {
        scan_translate_option_group(out, selected);
        if (added_marker(out[3]))
            out[3] = 0;
    }
}

void film_translate_filter(int *out, unsigned int stored)
{
    FM_FilmId selected;
    if (added_film(stored, &selected)) {
        prepare_recipe_context((char *)out-0x114,selected);
        *out = selected;
    } else {
        scan_translate_kind_8_9_10(out, selected);
    }
}

void film_matrix_lookup(unsigned long long *out, unsigned int index, const void *dev)
{
    FM_FilmLook look;
    const struct film_recipe *r = recipe(dev, &look);
    unsigned int i;
    if (!r) {
        scan_compute_configuration_words(out, index);
        return;
    }
    for (i = 0; i != 9; ++i) out[i] = (unsigned short)r->matrix[i];
}

/* The settings a development's stages are built from, after the features that change them. */
void scan_compute_color_gain(unsigned char *, const struct scan_options *) __asm__("scan_caller_010984b8_helper_4");
static unsigned int film_value(const void *dev)
{
    unsigned int selected = word(dev, 0x114);
    return selected < 255 ? selected : 255;
}
static FM_FilmLevels levels_of(const void *dev)
{
    const struct scan_options *o = dev;
    unsigned char color;
    FM_FilmLevels levels;
    scan_compute_color_gain(&color, o);
    levels = (FM_FilmLevels){.highlight = 4 - 2*o->option_0fc, .shadow = 4 - 2*o->option_100, .color = color};
    FM_FilmEngine_edit(FM_FILM_STAGE_LEVELS, &(FM_FilmStageEdit){
        .development = (void *)dev, .film = film_value(dev), .levels = &levels});
    return levels;
}

/* COLOR's chroma level: the stock gain a byte, or tone-steps' with its -4..+4 extremes. A ported film takes the
 * X100VI 1.31's levels (film_still_color_levels), which differ from the X-E2S's stock gain only at -1 (121). A
 * level outside them is COLOR 0's. */
#define STOCK_MINUS_ONE 121u
static unsigned int still_color_level(unsigned int level)
{
    unsigned int i;
    if (level == STOCK_MINUS_ONE)
        level = film_still_color_levels[FILM_STILL_COLOR_ZERO - 1];
    for (i = 0; i != 9; ++i)
        if (film_still_color_levels[i] == level)
            return level;
    return film_still_color_levels[FILM_STILL_COLOR_ZERO];
}

/* What a still's look leaves its film stage as. */
static FM_FilmCodes codes_of(const void *dev, int added, const FM_FilmLook *look)
{
    return !added || !look->working_codes ? FM_FILM_CODES_FINAL
           : word(dev, 0x10c) == 1 ? FM_FILM_CODES_ADOBE_RGB : FM_FILM_CODES_TO_SRGB;
}

/* A development always reports, with its captured gain stage. Live view reports on every frame what a still of
 * its options would develop with: the still's recipe, not live view's (working codes go to sRGB only in a still),
 * and a gain stage captured again only when HIGHLIGHT, SHADOW or the DR slot moved. A subscriber takes a change.
 * (X-E2S: live view's own recipe never has working codes, so each film
 * change computed one table from live view and another when the development started.) */
static void still_gain_capture(void *dev, struct FM_FilmStillGain *gain);
static unsigned int hs_slot(const void *options);
static void announce_live(const void *dev)
{
    static unsigned int captured;
    static struct FM_FilmStillGain gain;
    FM_FilmLevels levels = levels_of(dev);
    FM_FilmLook look;
    unsigned int film = film_value(dev), tone;
    tone = 1u << 31 | (unsigned int)(levels.highlight & 15) << 12 | (unsigned int)(levels.shadow & 15) << 8 |
           hs_slot(dev) << 4 | film << 16;
    if (tone != captured) {
        captured = 0;
        still_gain_capture((void *)dev, &gain);
        captured = tone;
    }
    FM_FilmStillNext_emit(&(struct FM_FilmStillNext){
        .film = film, .color_level = still_color_level(levels.color),
        .codes = codes_of(dev, look_of(dev, FM_FILM_STILL, &look), &look), .gain = gain.carried ? &gain : 0});
}

void film_chroma_lookup(unsigned long long *out, unsigned int index, const void *dev)
{
    FM_FilmLook look;
    const struct film_recipe *r = recipe(dev, &look);
    unsigned int i;
    announce_live(dev);
    if (!r) {
        scan_compute_four_key_values(out, index);
        return;
    }
    for (i = 0; i != 4; ++i) out[i] = (unsigned short)r->chroma[i];
}

/* The still builder's lookup (scan_compute_base_coefficients); live view
 * keeps film_chroma_lookup. */
void film_still_chroma_lookup(unsigned long long *out, unsigned int index, const void *dev)
{
    FM_FilmLook look;
    const struct film_recipe *r = recipe(dev, &look);
    FM_FilmLevels levels;
    unsigned int i, level, stock;
    film_chroma_lookup(out, index, dev);
    if (!r)
        return;
    /* The builder multiplies by the stock gain; a ported film takes the X100VI's level instead
     * (film_still_color_levels), or the level a contribution leaves to the stage (128 when a table pass applies
     * COLOR on its output). */
    levels = levels_of(dev);
    stock = levels.color;
    levels.color = still_color_level(stock);
    FM_FilmEngine_edit(FM_FILM_STAGE_COLOR, &(FM_FilmStageEdit){
        .development = (void *)dev, .film = film_value(dev), .added = true, .levels = &levels});
    level = levels.color;
    if (level == stock)
        return;
    for (i = 0; i != 4; ++i) {
        int v = (short)out[i] * (int)level;
        out[i] = (unsigned short)(short)((v >= 0 ? v + (int)stock / 2 : v - (int)stock / 2) / (int)stock);
    }
}

/* Every still development (shots and RAW conversion) builds its base coefficients; MONOCHROME and SEPIA return
 * before the chroma lookup, so the record (fm_film_exr2.h) is written at the builder's entry
 * (film_still_thunk): the selected film (dev+0x114), whether it is a built-in ACROS, the ISO class (dev+0xf4) and
 * the menu's NR option (NOISE REDUCTION + 2; ACROS develops one lower at dev+0x198), COLOR, COLOR SPACE (dev+0x10c,
 * 1 = Adobe RGB) and whether the film stage writes working codes. The ISO class is scan_select_level's count
 * of cfg thresholds 0xa910..0xa920 at or below the shot's level (APEX Sv x
 * 100), through the identity table scan_adjusted_level_keys; X70 cfg
 * thresholds 600..1400 make it whole stops, 0 below ISO 200 and 9 at ISO
 * 51200.
 *
 * record_publish_scan_configuration imports a capture stage into its options and builds them in the same call, so
 * the stage it imported is the development's. RAW+JPEG develops the same stage again for the RAF's preview through
 * other options; that picture repeats the first one's passes and needs no record. */
static struct { const void *stage, *options; } still_development;
void film_still_import(struct stage_state *stage, struct scan_options *options, struct scan_import_source *source,
                       int mode, int selection)
{
    still_development.stage = stage;
    still_development.options = options;
    record_import_scan_stage_configuration(stage, options, source, mode, selection);
}
FM_HOOK_CALL(record_publish_scan_configuration, record_import_scan_stage_configuration, 1, film_still_import);

static int acros(const void *dev)
{
    FM_FilmLook look;
    return recipe(dev, &look) && look.monochrome_detail;
}

/* ACROS's HIGH ISO NR, one step below the menu's:
 * X100VI ACROS keeps 2.2-2.8x MONOCHROME's flat-area noise at NR 0, and on the X-E2S
 * only NR one step lower reaches that at ISO 400 and 3200 (one scene, measured, not
 * firmware data). VALUE is the pass's imported NR option (scan option 0x198, NR + 2);
 * noise-reduction's import hook applies the result to shots and RAW CONVERSION. The
 * film option (0x114) is imported first. The menu's option is kept for the still latch. */
static int menu_nr_option = -1;
int FM_FilmEngine_noiseReduction(const void *options, int value)
{
    unsigned int selected = word(options, 0x114);
    FM_FilmId film;
    FM_FilmLook look;
    menu_nr_option = value;
    return value > 0 && FM_FilmExr2_lookOf(selected, &film, &look) != FM_FILM_STOCK && film == selected &&
           look.monochrome_detail ? value - 1 : value;
}

void film_still_latch(const void *dev)
{
    const void *stage = still_development.options == dev ? still_development.stage : 0;
    unsigned int iso_class = word(dev, 0xf4);
    unsigned int nr = menu_nr_option >= 0 ? (unsigned int)menu_nr_option : word(dev, 0x198);
    FM_FilmLevels levels = levels_of(dev);
    FM_FilmLook look;
    int added = recipe(dev, &look) != 0;
    static struct film_still_record repeat;     /* developed again for the RAF's preview: reported, not recorded */
    struct film_still_record *record = stage ? film_still_record_open(stage) : &repeat;
    still_gain_capture((void *)dev, &record->gain);
    record->still = (FM_FilmStill){
        .chosen = stage ? FM_FilmExr2_captureFilm(stage) : 0,
        .film = film_value(dev),
        .monochrome_detail = added && look.monochrome_detail,
        .toned = levels.toned,
        .iso_class = iso_class < 255 ? iso_class : 255,
        .noise_reduction = nr < 255 ? nr : 255,
        .color_level = still_color_level(levels.color),
        .color_space = word(dev, 0x10c) == 1 ? FM_FILM_ADOBE_RGB : FM_FILM_SRGB,
        .codes = codes_of(dev, added, &look),
        .converts = levels.converts,
        .gain = record->gain.carried ? &record->gain : 0,
    };
    FM_FilmStillNext_emit(&(struct FM_FilmStillNext){
        .film = record->still.film, .color_level = record->still.color_level, .codes = record->still.codes,
        .gain = record->still.gain, .development = true, .still = &record->still});
    if (stage) {
        still_development.options = 0;
        film_still_record_file(record, stage);
    }
}

/* ACROS's own detail filter.
 * The X100VI's 0x3135xxx group builds the same detail stage as FFF44700:
 * a zero-sum ten-coefficient kernel in r^2 order and a three-segment curve.
 * ACROS takes the class-2 kernel (profile 7, 0x3657108) and curve (entry 15,
 * 0x36575e0) with the X-E2S gain byte scaled by 10/24: the combination whose
 * fine-detail ratio to stock matches native ACROS against MONOCHROME on an
 * X-H2S. Ring weights and limits stay the X-E2S's own. */
static const short acros_kernel[10] = {256, 14, -59, -16, -11, 17, 2, 0, 0, 0};
static const unsigned char acros_curve[8] = {8, 32, 128, 0, 128, 0, 0, 32};
void film_detail(void *dev, struct scan_initial_parameter_record *record)
{
    unsigned int i;
    struct scan_byte_gain_output *gain = (struct scan_byte_gain_output *)record;
    scan_compute_initial_parameter_bytes(dev, record);
    if (!acros(dev)) return;
    for (i = 0; i != 10; ++i)
        ((struct scan_initial_nine_bit_coefficients *)record)->coefficients[i] = (unsigned short)acros_kernel[i];
    for (i = 0; i != 8; ++i) record->parameters[i] = acros_curve[i];
    gain->gain = gain->gain*10u/24u;
}

/* Brightness gain table (0x300..0x32C): scan_compute_export_value keys it on
 * the film group at dev+0x108, which film_translate sets to 0 (PROVIA's) for
 * mod films. Recipes can keep that table, select a source film's group, or
 * provide the measured unity value at every table point. */
static unsigned int hs_slot(const void *options)
{
    const struct configuration_export_fields *f = options;
    /* configuration_export_selection_byte (0x9ddd54; value158 0..4 -> 1..5,
     * otherwise 1), at most 3 in the record lookup. */
    int dr = f->value158;
    return f->value1a0 == 2 && f->value230 ? 0 : dr >= 2 && dr <= 4 ? 3 : dr == 1 ? 2 : 1;
}

/* An X100VI film's own HIGHLIGHT and SHADOW: this
 * body's neutral PROVIA table scaled by the X100VI row's response at the pass's DR slot. */
static void x100vi_hs(struct scan_options *o, unsigned short *out, unsigned int row, int h, int s)
{
    int saved_h = o->option_0fc, saved_s = o->option_100;
    unsigned int slot = hs_slot(o);
    o->option_0fc = o->option_100 = 2;
    scan_compute_export_value(o, out);
    o->option_0fc = saved_h;
    o->option_100 = saved_s;
    film_hs_base(out, film_hs_ratio[row][slot]);
    film_hs_scale(out, h, s, film_hs_ratio[row][slot], film_hs_split[slot]);
}

/* tone-steps: a stock film's HIGHLIGHT or SHADOW past +2 (h or s above 4 half
 * steps; `out` holds the +2 controls) continues along its X100VI row.
 * Every color still
 * family is row 2; the monochrome family, whose neutral is flat 512, takes
 * MONOCHROME's row 1, and so does live view's family. */
void FM_FilmExr2_extendTone(void *dev, unsigned short *out, int h, int s)
{
    struct scan_options *o = dev;
    unsigned short neutral[FM_FILM_GAIN_CONTROLS];
    unsigned int i, flat = 1, slot = hs_slot(o);
    int saved_h = o->option_0fc, saved_s = o->option_100;
    o->option_0fc = o->option_100 = 2;
    scan_compute_export_value(o, neutral);
    o->option_0fc = saved_h;
    o->option_100 = saved_s;
    for (i = 0; i != FM_FILM_GAIN_CONTROLS; ++i) flat &= neutral[i] == 512;
    film_hs_extend(out, h, s, film_hs_ratio[flat ? FILM_HS_STOCK_MONO : FILM_HS_STOCK_COLOR][slot],
                   film_hs_split[slot]);
}

static void export_gain(void *dev,unsigned short *out)
{
    scan_compute_export_value(dev,out);
    FM_FilmEngine_edit(FM_FILM_STAGE_GAIN, &(FM_FilmStageEdit){
        .development = dev, .film = film_value(dev), .gain = out});
}

void film_export_value(void *dev, unsigned short *out)
{
    FM_FilmLook look;
    const struct film_recipe *r = recipe(dev, &look);
    int group[4], saved;
    unsigned int i;
    if (!r || !r->gain_source) {
        export_gain(dev, out);
        return;
    }
    if (r->gain_source == FM_FILM_GAIN_UNITY) {
        for (i = 0; i != FM_FILM_GAIN_CONTROLS; ++i) out[i] = 512;
        return;
    }
    if ((unsigned int)(r->gain_source - FM_FILM_GAIN_ROW) < FILM_HS_ROWS) {
        FM_FilmLevels levels = levels_of(dev);
        x100vi_hs(dev, out, r->gain_source - FM_FILM_GAIN_ROW, levels.highlight, levels.shadow);
        /* STRONG: the row's own STRONG record over its -2/-2 one (the contribution's PROVIA-referenced ratio would
         * count the row's base and shape twice). */
        if (levels.strong_range)
            film_hs_strong_scale(out, film_hs_strong[r->gain_source - FM_FILM_GAIN_ROW]);
        return;
    }
    scan_translate_option_group(group, r->gain_source - 1u);
    saved = *(volatile int *)((char *)dev + 0x108);
    *(volatile int *)((char *)dev + 0x108) = group[0];
    export_gain(dev, out);
    *(volatile int *)((char *)dev + 0x108) = saved;
}

static void store_bands(unsigned char *out, const unsigned char *bounds, const short *corrections,
                        const unsigned short *gains)
{
    unsigned int i;
    for (i = 0; i != 4; ++i) out[0x5c + i] = bounds[i];
    for (i = 0; i != 5; ++i) {
        *(short *)(out + 0x60 + 4*i) = corrections[i];
        *(unsigned short *)(out + 0x62 + 4*i) = gains[i];
    }
}

void film_luma_bands(void *dev, unsigned char *out)
{
    FM_FilmLook look;
    const struct film_recipe *r;
    scan_compute_paired_coefficients(dev, (struct scan_paired_coefficients *)out);
    r = recipe(dev, &look);
    if (r) store_bands(out, r->bounds, r->corrections, r->gains);
    FM_FilmEngine_edit(FM_FILM_STAGE_BANDS, &(FM_FilmStageEdit){
        .development = dev, .film = film_value(dev), .added = r != 0, .bands = out});
}


static void edit_curve(void *dev, int added, unsigned char *segments, unsigned short *points)
{
    FM_FilmEngine_edit(FM_FILM_STAGE_CURVE, &(FM_FilmStageEdit){
        .development = dev, .film = film_value(dev), .added = added, .segments = segments, .points = points});
}

void film_tone(void *dev, unsigned char *segments, unsigned short *points,
               unsigned short *first, unsigned short *second)
{
    FM_FilmLook look;
    const struct film_recipe *r;
    unsigned int i;
    /* Retain X70 scalar controls, H/S tone, DR, and diagnostic stores. */
    scan_compute_blended_curve(dev, segments, points, first, second);
    r = recipe(dev, &look);
    if (r) {
        for (i = 0; i != 9; ++i) segments[i] = r->segments[i];
        for (i = 0; i != 28; ++i) points[i] = r->points[i];
    }
    edit_curve(dev, r != 0, segments, points);
}

/* film_still_latch: what this development's gain stage runs with, for a film with a carried X100VI row
 * (fm_film_exr2.h). The table and curve are built as the serializer's own calls build them. */
static void still_gain_capture(void *dev, struct FM_FilmStillGain *gain)
{
    FM_FilmLook look;
    const struct film_recipe *r = recipe(dev, &look);
    FM_FilmLevels levels;
    unsigned int i, row;
    for (i = 0; i != sizeof *gain; ++i) ((unsigned char *)gain)[i] = 0;     /* padding too: readers compare by bytes */
    if (!FILM_TOE_ROWS || !r || !look.ported ||
        (unsigned int)(r->gain_source - FM_FILM_GAIN_ROW) >= FILM_HS_ROWS)
        return;
    row = film_toe_row_of[r->gain_source - FM_FILM_GAIN_ROW];
    if (row >= FILM_TOE_ROWS)
        return;
    levels = levels_of(dev);
    film_export_value(dev, gain->gain);
    for (i = 0; i != 9; ++i) gain->film_segments[i] = gain->segments[i] = r->segments[i];
    for (i = 0; i != 28; ++i) gain->film_points[i] = gain->points[i] = r->points[i];
    edit_curve(dev, 1, gain->segments, gain->points);
    gain->row = (unsigned char)row;
    gain->slot = (unsigned char)hs_slot(dev);
    gain->h = (signed char)levels.highlight;
    gain->s = (signed char)levels.shadow;
    gain->strong = levels.strong_range;
    gain->carried = 1;
}

X70_SHARED volatile unsigned int film_capture_selected;

unsigned int film_metadata(const void *capture)
{
    unsigned int selected = FM_FilmExr2_captureFilm(capture);
    film_capture_selected = selected;
    film_still_maker_stage = capture;
    /* capture_selected_setting_code: stock MakerNote FilmMode selector. Preserve its record-mode
     * eligibility rules. The film's own value distinguishes it from
     * authentic Fuji modes, and avoids the stock unknown-enum PROVIA tag. */
    unsigned int original = capture_selected_setting_code((struct stage_state *)capture);
    FM_FilmId film;
    FM_FilmLook look;
    if (original == 0 && FM_FilmExr2_lookOf(selected, &film, &look) != FM_FILM_STOCK && film == selected)
        return look.maker_code;
    return original;
}

/* Verified BL sites in the frozen X70 1.10 image. See README for context and
 * generator guards. The two lookup thunks supply their caller's dev register. */
extern void film_matrix_thunk(void), film_chroma_thunk(void), film_still_chroma_thunk(void);
FM_HOOK_BL((unsigned int)&scan_set_option_108+0xc, film_translate);        /* native enum -> film */
FM_HOOK_BL((unsigned int)&scan_set_option_114+0xc, film_translate_filter); /* native enum -> filter */
FM_HOOK_BL((unsigned int)&scan_compute_configuration_matrix+0x80, film_matrix_thunk);     /* matrix: dev in r5 */
FM_HOOK_BL((unsigned int)&scan_compute_base_coefficients+0xb8, film_still_chroma_thunk); /* chroma, still path: dev in r4 */
FM_HOOK_BL((unsigned int)&scan_compute_signed_coefficients+0xc8, film_chroma_thunk);     /* chroma, live-view path (scan_compute_signed_coefficients): dev in r4 */
FM_HOOK_BL((unsigned int)&scan_serialize_configuration48+0x110, film_export_value);    /* gain table, scan_serialize_configuration48 */
FM_HOOK_BL((unsigned int)&scan_serialize_configuration48+0x14c, film_export_value);
FM_HOOK_BL((unsigned int)&scan_serialize_configuration+0x270, film_luma_bands);       /* aggregate serializer, still group */
FM_HOOK_BL((unsigned int)&scan_serialize_configuration+0x420, film_detail);                /* detail record +0xfd8 (FFF44700..54) */
FM_HOOK_BL((unsigned int)&scan_update_paired_record+0x14, film_luma_bands);             /* paired-record adapter */
FM_HOOK_BL((unsigned int)&scan_forward_configuration_parts+0x14, film_tone);            /* separate curve arrays */
FM_HOOK_BL((unsigned int)&scan_compute_configuration_parts+0x24, film_tone);            /* packed curve adapter */
FM_HOOK_BL((unsigned int)&capture_store_selected_setting+0xc, film_metadata);        /* MakerNote FilmMode wrapper */

/* Still builder entry, before its MONOCHROME/SEPIA test: cpy r4, r1 (dev). */
#if FILM_STILL_LATCH
extern void film_still_thunk(void);
FM_HOOK_INSN((unsigned int)&scan_compute_base_coefficients+0x10, film_still_thunk, 0xe1a04001);
#endif
