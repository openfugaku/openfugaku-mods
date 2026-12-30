#include <string.h>
#include "x70mod.h"
#include "media/tiff_values.h"
#include "playback/engine/media/playback_decode_state.h"
#include "playback/engine/media/playback_display_processing.h"
#include "playback/engine/playback_still_processing.h"
#include "target/fm_picture_metadata_provider.h"
#include "fm_picture_metadata_plan.h"

enum { MAKER_KIND = 2, FILM_MODE = 0x1401, RULE_CAPACITY = 256 };

struct directory_source;
struct directory_entry { uint16_t tag, type; uint32_t count, value; };

extern const struct tiff_value_rule *exif_select_ifd_table(int kind);
extern int exif_ifd_table_count(int kind);
extern int exif_write_makernote(struct exif_source *source, unsigned char *destination);
extern unsigned int exif_write_filtered_directory(unsigned int kind, struct directory_source *source,
                                                    unsigned char *destination, unsigned char *base);
extern signed char exif_parse_ifd_chain(unsigned char *tiff, struct exif_parser *parser);
extern int exif_parse_tiff_directory(int kind, unsigned char *input, unsigned char *tiff,
                                      struct exif_parser *parser);
extern int playback_decode_parse_header(void);
extern signed char raf_parse_primary_embedded_jpeg(const unsigned char *data, unsigned char *workspace,
                                                   unsigned int size, unsigned int capacity, unsigned char keep);

static FM_PictureLegacyValues legacy_values;
static FM_PictureLegacyReader legacy_reader;
extern const FM_PictureTag __start_fm_picture_tags[], __stop_fm_picture_tags[];
static FM_PictureSource selected_source;
static FM_PictureParse selected_parse;
static void (*source_invalidated)(uint32_t revision);
static volatile uint32_t queued_selection;
static FM_PictureSelection selection;
static uintptr_t file_identity;
static char selected_path[sizeof(playback_display_processing_state.path)];
static bool creating_selected_request;
static uintptr_t selected_buffer;
static size_t selected_size;

extern int (*const playback_image_option_actions[])(void);
extern int playback_machine83_action14_handle_machine46_events(void);
extern int playback_machine83_action34_handle_machine46_events(void);
extern int playback_machine83_action24_handle_machine46_3_events(void);
extern int playback_machine83_action25_handle_machine3_events(void);
extern void playback_display_initialize_selection(void);
extern void playback_display_start_table_request(void);
extern void playback_still_initialize(struct playback_batch_processing_request *request);

/* The raw-selection view of the source-message workspace. Service 0x116
 * copies payload word 1 to +0x100. This word persists while the filename
 * pair and decoder event messages occupy the workspace. */
struct playback_raw_source_message {
    uint16_t message;
    uint8_t reserved_02[0x34 - 2];
    uint32_t operation;
    uint8_t reserved_38[0x100 - 0x38];
    uint32_t token;
};
extern const struct playback_raw_source_message raw_source_message __asm__("playback_selected_mode");

static uint32_t pending_selection(void)
{
    uint32_t token = queued_selection;
    __sync_synchronize();
    return token;
}

void FM_PictureMetadata_selected(FM_PictureSource *source)
{
    if (pending_selection())
        *source = (FM_PictureSource){.revision = selected_source.revision};
    else
        *source = selected_source;
}

FM_PictureValue FM_PictureMetadata_sourceValue(const FM_PictureSource *source, uint16_t id)
{
    return source && source->accepted ? FM_PictureMetadata_get(&source->values, id) : (FM_PictureValue){0};
}

void FM_PictureMetadata_onSourceInvalidated(void (*callback)(uint32_t revision))
{
    source_invalidated = callback;
}

uint32_t FM_PictureMetadata_sourceRevision(void)
{
    return !pending_selection() && selected_source.accepted
        ? selected_source.revision : 0;
}

void FM_PictureMetadata_invalidateSource(void)
{
    if (!__sync_lock_test_and_set(&queued_selection, 0) && !selected_source.accepted)
        return;
    selection = (FM_PictureSelection){0};
    selected_size = 0;
    FM_PictureMetadata_finishSource(&selected_source, &selected_parse, 0, false);
    if (source_invalidated)
        source_invalidated(selected_source.revision);
}

void FM_PictureMetadata_expectSelection(uint32_t token)
{
    __sync_synchronize();
    queued_selection = token;
}

void FM_PictureMetadata_refuseSelection(uint32_t token)
{
    if (token && token == pending_selection())
        FM_PictureMetadata_invalidateSource();
}

static uint32_t native_selection_token(void)
{
    return raw_source_message.operation == 0x4a ? raw_source_message.token : 0;
}

static bool matches_selected_file(const char *path)
{
    return path && !strncmp(path, selected_path, sizeof(selected_path));
}

static FM_PictureSelectionKey native_selection(const char *path)
{
    uint32_t token = native_selection_token();
    if (token != pending_selection() || !matches_selected_file(path))
        return (FM_PictureSelectionKey){0};
    return (FM_PictureSelectionKey){selection.key.file, token};
}

static void finish_selection(FM_PictureSelectionKey key, const void *request, bool accepted)
{
    if (!FM_PictureMetadata_finishSelection(&selection, &selected_source, &selected_parse, key, request, accepted))
        return;
    __sync_bool_compare_and_swap(&queued_selection, key.token, 0);
    if (!accepted && source_invalidated)
        source_invalidated(selected_source.revision);
}

static void copy_selected_record(void)
{
    playback_display_initialize_selection();
    if (creating_selected_request)
        memcpy(selected_path, playback_display_processing_state.path, sizeof(selected_path));
}

static int start_selection(void)
{
    uint32_t token = native_selection_token();
    if (raw_source_message.message != 0x116 || !token || token != pending_selection())
        return playback_machine83_action14_handle_machine46_events();

    /* This action copies the selected record before either validator can
     * reject it. A JPEG selection can request its paired RAF asynchronously. */
    selection = (FM_PictureSelection){{++file_identity, token}, 0};
    creating_selected_request = true;
    int result = playback_machine83_action14_handle_machine46_events();
    creating_selected_request = false;
    if (result)
        finish_selection(native_selection(playback_display_processing_state.path), selection.request, false);
    return result;
}

static int complete_filename_pair(void)
{
    FM_PictureSelectionKey key = native_selection(playback_display_processing_state.path);
    creating_selected_request = FM_PictureMetadata_matchesSelection(&selection, key, 0);
    int result = playback_machine83_action34_handle_machine46_events();
    creating_selected_request = false;
    if (result)
        finish_selection(key, selection.request, false);
    return result;
}

static void initialize_selected_request(struct playback_batch_processing_request *request)
{
    playback_still_initialize(request);
    if (!creating_selected_request || request->parameters != &playback_display_processing_state ||
        request->path != playback_display_processing_state.path ||
        playback_display_processing_state.record_format.kind != 4)
        return;
    /* The filename-pair action has now replaced the selected JPEG path
     * with stock's RAF path. Only this constructor grants the decoder the
     * selection; the decoder request object itself is shared with playback. */
    memcpy(selected_path, request->path, sizeof(selected_path));
    const void *native = &playback_still_processing_state.request;
    if (FM_PictureMetadata_bindSelection(&selection, native_selection(request->path), native))
        FM_PictureMetadata_beginSource(&selected_parse, selection.key.file, native);
}

static void complete_selection(int result)
{
    if (!result && playback_display_processing_state.active != 3)
        return;
    const struct playback_batch_processing_request *request = &playback_still_processing_state.request;
    FM_PictureSelectionKey key = native_selection(playback_display_processing_state.path);
    bool accepted = result == 4 && !playback_display_processing_state.mode;
    if (request != selection.request) {
        if (!accepted)
            finish_selection(key, 0, false);
    } else if (request->parameters == &playback_display_processing_state && matches_selected_file(request->path)) {
        finish_selection(key, request, accepted);
    }
}

static int complete_still_decode(void)
{
    int result = playback_machine83_action24_handle_machine46_3_events();
    complete_selection(result);
    return result;
}

static int complete_oriented_decode(void)
{
    int result = playback_machine83_action25_handle_machine3_events();
    complete_selection(result);
    return result;
}

static signed char parse_selected_raf(const unsigned char *data, unsigned char *workspace,
                                     unsigned int size, unsigned int capacity, unsigned char keep)
{
    const struct playback_batch_processing_request *request = playback_decode_state.request;
    if (!request || request->parameters != &playback_display_processing_state ||
        !FM_PictureMetadata_matchesSelection(&selection, native_selection(request->path), request))
        return raf_parse_primary_embedded_jpeg(data, workspace, size, capacity, keep);

    FM_PictureMetadata_beginSource(&selected_parse, selection.key.file, workspace);
    selected_buffer = (uintptr_t)data;
    selected_size = size;
    signed char result = raf_parse_primary_embedded_jpeg(data, workspace, size, capacity, keep);
    selected_size = 0;
    if (result == -1)
        selected_parse.values.count = 0;
    return result;
}

void FM_PictureMetadata_bindLegacy(FM_PictureLegacyValues values, FM_PictureLegacyReader reader)
{
    legacy_values = values;
    legacy_reader = reader;
}

void FM_PictureMetadata_latch(FM_PictureValues *snapshot, uint32_t owner, const void *settings)
{
    for (const FM_PictureTag *tag = __start_fm_picture_tags; tag != __stop_fm_picture_tags; ++tag)
        if (tag->owner == owner)
            FM_PictureMetadata_latchTag(snapshot, tag, settings);
}

/* REC keeps a stage and its output live until the stock frame is released.
 * The same snapshot serves every write for that source within that lifetime. */
static struct output {
    const void *source;
    const FM_PictureValues *snapshot;
} outputs[16];

static struct output *find_output(const void *source)
{
    for (unsigned i = 0; i < sizeof(outputs) / sizeof(outputs[0]); ++i)
        if (outputs[i].source == source)
            return &outputs[i];
    return 0;
}

void FM_PictureMetadata_bindOutput(const void *source, const FM_PictureValues *snapshot)
{
    if (!source)
        return;
    struct output *output = find_output(source);
    if (!output)
        output = find_output(0);
    if (output)
        *output = (struct output){source, snapshot};
}

void FM_PictureMetadata_retireOutput(const void *source, const FM_PictureValues *snapshot)
{
    struct output *output = source ? find_output(source) : 0;
    if (output && output->snapshot == snapshot)
        output->source = 0;
}

static bool append_snapshot(const void *source, FM_PictureValues *plan)
{
    const struct output *output = source ? find_output(source) : 0;
    if (!output || !output->snapshot)
        return true;
    for (const FM_PictureTag *tag = __start_fm_picture_tags; tag != __stop_fm_picture_tags; ++tag)
        if (!FM_PictureMetadata_planTag(plan, tag, output->snapshot))
            return false;
    return true;
}

/* Stock serializes its writers around the common EXIF writer state. Keep
 * the count and rules unchanged for both passes through a single write. */
static struct {
    unsigned count;
    FM_PictureValues values;
    struct tiff_value_rule rules[RULE_CAPACITY];
} writer;

static void emit_value(void *source, void *cursor, void *values, void *layout,
                        struct directory_entry *entry)
{
    (void)source;
    (void)cursor;
    (void)values;
    (void)layout;
    entry->value = FM_PictureMetadata_get(&writer.values, entry->tag).value;
}

static unsigned plan_directory(const struct tiff_value_rule *stock, unsigned count)
{
    const struct tiff_value_rule *template = 0;
    if (!stock || !writer.values.count || count + writer.values.count > RULE_CAPACITY)
        return 0;
    for (unsigned i = 0; i < count; ++i) {
        if (stock[i].tag == FILM_MODE)
            template = &stock[i];
        if (FM_PictureMetadata_get(&writer.values, stock[i].tag).present)
            return 0;
    }
    if (!template)
        return 0;

    unsigned output = 0, value = 0;
    for (unsigned i = 0; i <= count; ++i) {
        while (value < writer.values.count &&
               (i == count || writer.values.entries[value].id < stock[i].tag)) {
            const FM_PictureEntry *entry = &writer.values.entries[value++];
            struct tiff_value_rule *rule = &writer.rules[output++];
            *rule = *template;
            rule->tag = entry->id;
            rule->type = entry->type;
            rule->limit = 1;
            rule->count = 1;
            rule->callback = (void (*)(void))emit_value;
            rule->offset = 0;
        }
        if (i < count)
            writer.rules[output++] = stock[i];
    }
    return output;
}

static unsigned int write_maker(unsigned int kind, struct directory_source *source,
                                unsigned char *destination, unsigned char *base)
{
    writer.values.count = 0;
    if (append_snapshot(source, &writer.values) && (!legacy_values || legacy_values(source, &writer.values)))
        writer.count = plan_directory(exif_select_ifd_table(MAKER_KIND),
                                      exif_ifd_table_count(MAKER_KIND));
    unsigned int size = exif_write_filtered_directory(kind, source, destination, base);
    writer.count = 0;
    return size;
}

static const struct tiff_value_rule *writer_table(int kind)
{
    return kind == MAKER_KIND && writer.count ? writer.rules : exif_select_ifd_table(kind);
}

static int writer_count(int kind)
{
    return kind == MAKER_KIND && writer.count ? (int)writer.count : exif_ifd_table_count(kind);
}

static int parse_maker(int kind, unsigned char *input, unsigned char *tiff,
                       struct exif_parser *parser)
{
    int result = exif_parse_tiff_directory(kind, input, tiff, parser);
    if (result > 0 && kind == MAKER_KIND) {
        const uintptr_t start = (uintptr_t)input;
        if (selected_size && selected_parse.parse == parser->file && !parser->state->motorola_5c &&
            start >= selected_buffer && start - selected_buffer < selected_size &&
            (unsigned int)result <= selected_size - (start - selected_buffer))
            for (const FM_PictureTag *tag = __start_fm_picture_tags; tag != __stop_fm_picture_tags; ++tag)
                FM_PictureMetadata_stageTag(&selected_parse, parser->file, tag, input, result);
        if (legacy_reader)
            legacy_reader(input, tiff, parser, result);
    }
    return result;
}

FM_HOOK_CALL(exif_write_makernote, exif_write_filtered_directory, 1, write_maker);
FM_HOOK_CALL(exif_write_filtered_directory, exif_select_ifd_table, 1, writer_table);
FM_HOOK_CALL(exif_write_filtered_directory, exif_ifd_table_count, 1, writer_count);
FM_HOOK_CALL(exif_parse_ifd_chain, exif_parse_tiff_directory, 4, parse_maker);
FM_HOOK_PTR(&playback_image_option_actions[14], start_selection,
             &playback_machine83_action14_handle_machine46_events, FM_PHASE_OVERLAYS);
FM_HOOK_PTR(&playback_image_option_actions[34], complete_filename_pair,
             &playback_machine83_action34_handle_machine46_events, FM_PHASE_OVERLAYS);
FM_HOOK_PTR(&playback_image_option_actions[24], complete_still_decode,
             &playback_machine83_action24_handle_machine46_3_events, FM_PHASE_OVERLAYS);
FM_HOOK_PTR(&playback_image_option_actions[25], complete_oriented_decode,
             &playback_machine83_action25_handle_machine3_events, FM_PHASE_OVERLAYS);
FM_HOOK_CALL(playback_machine83_action14_handle_machine46_events, playback_display_initialize_selection, 1,
              copy_selected_record);
FM_HOOK_CALL(playback_display_start_table_request, playback_still_initialize, 1, initialize_selected_request);
FM_HOOK_CALL(playback_decode_parse_header, raf_parse_primary_embedded_jpeg, 1, parse_selected_raf);
