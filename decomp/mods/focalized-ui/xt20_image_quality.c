#include "xpp/iq_provider.h"
#include "focal_components.h"
#include "xpp/stock_text.h"
#include "ShiftGrid.h"
#include "LiveSlider.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "fm_action.h"
#include "fm_xpp_menu_rows.h"
#include "menu_live_picker.h"
#include "xpp/live_picker.h"
#include "xt20_lut_ui.h"
#ifdef XPP_PREPARED_LUT
#include "fm_lut_engine.h"
#else
static inline int lut_engine_active(void) { return 0; }
static inline void lut_engine_leave(void) {}
static inline void lut_engine_preview_end(void) {}
#endif
#include "xpp_menu_entries.h"
#include "xpp_menu_lists.h"
#include "xpp_focal_menu.h"
#include "fm_xpp_context.h"
#include "fm_hook.h"
#include "x70_menu.h"
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>

extern void Focalized_MenuStack_requestBack(void);
extern unsigned int FM_XppFocal_menuVisibleRowProperty(unsigned int tab, unsigned int row);

enum {
    XT20_REC_IQ_KEY = 0x2e,
    XT20_PROPERTY_WHITE_BALANCE = XPP_LIVE_WB_PROPERTY,
    XT20_PROPERTY_FILM_SIMULATION = XPP_SETP_FILM_SIM,
    XT20_ROW_END = INT_MAX - 1, /* stock row-list end key */
    XT20_SETTING_COUNT = 2,
    XT20_SETTING_WHITE_BALANCE = 0,
    XT20_SETTING_FILM_SIMULATION = 1,
    XT20_MAX_CHOICES = 32,
    XT20_FN_NATIVE_PICKER = XT20_SETTING_COUNT + 1,
    XT20_FN_TITLE_WORD = 0,
    XT20_FN_IMAGE_SIZE_TABLE = 8,
    XT20_FN_IMAGE_SIZE_PROPERTY = 0x1c5,
    XT20_FN_IMAGE_SIZE_FIRST_SPLIT_KEY = 0x20,
    XT20_FN_FILM_SIMULATION_TABLE = 11,
    XT20_FN_CUSTOM_SETTING_TABLE = 15,
    XT20_FN_FACE_EYE_TABLE = 17,
    XT20_CUSTOM_PICKER_TABLE = 200,
    XT20_AF_C_CUSTOM_SETTINGS_TABLE = 204,
    XT20_CUSTOM_SLOT_COUNT = 7,
    XT20_ACROS_FIRST_KEY = 16, XT20_ACROS_LAST_KEY = 19,
    XT20_MONOCHROME_FIRST_KEY = 8, XT20_MONOCHROME_LAST_KEY = 11,
    /* Words of a stock 48-byte resource record: a value row keeps its icon in word 1 and
     * its caption in word 2 (menu_tree: RECMENU_FSIM_TBL, RECMENU_WB_TBL); a table row's
     * caption is word 1. */
    XT20_ROW_CAPTION_WORD = 1,
    XT20_VALUE_CAPTION_WORD = 2,
    /* RECMENU_FSIM_TBL and RECMENU_WB_TBL put strip artwork in word 4.
     * Film's word 1 is the wider I.Q. value artwork. */
    XT20_PICKER_ART_WORD = 4,
    XT20_FILM_DESCRIPTION_WORD = 3,
    /* The WB tuning axes (menu_tree: REC_WB_TUNING_TBL opens UI_SETP_WB_TUNING_R and _B, 19
     * rows each). Stock's rows run key 0 = "+9" down to key 18 = "-9" (the row captions at
     * 0xe5351c/0xe53484 read "R: 9".."R:-9", "B: 9".."B:-9", and its grid caption shows
     * 9 - key), so a displayed axis value is 9 - key, not key - 9. */
    XT20_WB_TUNING_MIN = -9,
    XT20_WB_TUNING_MAX = 9,
    XT20_WB_TUNING_ROW_ZERO = 9,
};

struct xt20_setting {
    unsigned int property, table_id, parent_row, parent_resource;
    unsigned int count, allowed_count;
    unsigned int keys[XT20_MAX_CHOICES], resources[XT20_MAX_CHOICES];
    /* The live picker's strip chip and card description resource (0 when the body computes
     * the description, as WHITE BALANCE does from its shift axes). */
    unsigned int artwork[XT20_MAX_CHOICES], description[XT20_MAX_CHOICES];
    unsigned short artwork_width[XT20_MAX_CHOICES], artwork_height[XT20_MAX_CHOICES];
    /* A stock row that opens a child table (ACROS and Monochrome filters under Film
     * Simulation) contributes the child's rows: each keeps the child's property and the
     * parent row's key, which stock selects before the child value. */
    unsigned int apply_properties[XT20_MAX_CHOICES], parent_keys[XT20_MAX_CHOICES];
    unsigned char allowed[XT20_MAX_CHOICES];
};

struct xt20_quality_probe {
    unsigned int ready, error, page, setting, property, table_id;
    unsigned int choice_count, allowed_count, choice_index, choice_key;
    unsigned int effective_value, effective_resource, last_applied, apply_count;
    unsigned int root_table_id;
    unsigned int properties[XT20_SETTING_COUNT], table_ids[XT20_SETTING_COUNT];
    unsigned int parent_rows[XT20_SETTING_COUNT], parent_resources[XT20_SETTING_COUNT];
    unsigned int effective_values[XT20_SETTING_COUNT];
    unsigned int effective_resources[XT20_SETTING_COUNT];
    unsigned int option_counts[XT20_SETTING_COUNT], allowed_counts[XT20_SETTING_COUNT];
    unsigned int option_keys[XT20_SETTING_COUNT][XT20_MAX_CHOICES];
    unsigned int option_resources[XT20_SETTING_COUNT][XT20_MAX_CHOICES];
    unsigned int option_allowed[XT20_SETTING_COUNT][XT20_MAX_CHOICES];
    char parent_labels[XT20_SETTING_COUNT][FOCAL_TEXT_BYTES];
    char effective_labels[XT20_SETTING_COUNT][FOCAL_TEXT_BYTES];
    char choice_label[FOCAL_TEXT_BYTES];
};

struct xt20_quality_probe Focalized_xt20QualityProbe;
/* The live picker's presentation state (X70 model): the wheel, and the WHITE BALANCE
 * shift grid. Tests read them. */
struct Focalized_XT20LiveProbe {
    unsigned int page, setting, count, index, current, artwork, opens;
    unsigned int shift, shift_opens, shift_moves, shift_applies, applies;
    int values[2], opening[2];
    char title[FOCAL_TEXT_BYTES], name[FOCAL_TEXT_BYTES], description[FOCAL_TEXT_BYTES];
    char caption[FOCAL_TEXT_BYTES];
};
struct Focalized_XT20LiveProbe Focalized_xt20LiveProbe;
/* Applies run by stock's menu beneath the page (option B), and by the page itself
 * (option A, when stock's menu is not open). Tests read them. */

extern volatile unsigned char ui_mode;
/* Stock record mode (INPUT eRecordMode): the availability tables are indexed by it,
 * not by the UI mode. */
extern volatile unsigned char input_record_mode;
/* The combined image can place these low stock imports beyond direct BL reach. */
extern __attribute__((long_call)) struct menu_table *menu_table_by_key(unsigned int key);
extern unsigned int menu_row_resource(unsigned int key, unsigned int row,
                                      unsigned int field);
extern unsigned int menu_value_resource(unsigned int key, unsigned int property,
                                        unsigned int value, unsigned int field);
extern __attribute__((long_call)) int avail_is_allowed(unsigned int mode, unsigned int property,
                            unsigned int value);
extern int setp_check_dependencies(unsigned int level, unsigned int property,
                                   unsigned int row);
extern int resource_text_metrics(unsigned int resource, unsigned char *lines,
                                 unsigned short *line_height);
extern unsigned short icon_width(unsigned int id);
extern unsigned short icon_height(unsigned int id);
/* Apply one setting value as stock's own menu OK does (xt20_menu_model.c). */
extern int FM_XppFocal_menuApplyValue(unsigned int property, unsigned int key);

static const unsigned int xt20_properties[XT20_SETTING_COUNT] = {
    [XT20_SETTING_WHITE_BALANCE] = XT20_PROPERTY_WHITE_BALANCE,
    [XT20_SETTING_FILM_SIMULATION] = XT20_PROPERTY_FILM_SIMULATION,
};
/* Only the open FILM SIMULATION or WHITE BALANCE picker needs decoded rows. */
static struct xt20_setting xt20_setting;
static unsigned int xt20_current_page;
static unsigned int xt20_current_setting;
static unsigned int xt20_choice_index;
static unsigned int xt20_committed_index;
static unsigned int xt20_opening_record_mode;

/* Stock Fn tables and the source of their strip chips. */
static const struct xt20_fn_source {
    unsigned short table_id;
    unsigned char text_chips;
} xt20_fn_sources[] = {
    {4, 1},   /* ISO */
    {6, 0},   /* PHOTOMETRY */
    {7, 0},   /* SELF-TIMER */
    {XT20_FN_IMAGE_SIZE_TABLE, 0},
    {9, 0},   /* IMAGE QUALITY */
    {10, 1},  /* DYNAMIC RANGE */
    {XT20_FN_FILM_SIMULATION_TABLE, 0},
    {12, 0},  /* GRAIN EFFECT */
    {14, 0},  /* AF MODE */
    {XT20_FN_CUSTOM_SETTING_TABLE, 0},
    {XT20_FN_FACE_EYE_TABLE, 0},
    {18, 0},  /* APERTURE SETTING */
    {XT20_AF_C_CUSTOM_SETTINGS_TABLE, 1},
};

static struct {
    const struct menu_table *table;
    unsigned int section_title;
    unsigned int custom_artwork[XT20_CUSTOM_SLOT_COUNT];
    unsigned char text_chips, returned, lut_focused;
} xt20_native_fn;

static const struct xt20_fn_source *xt20_fn_source(unsigned int table_id)
{
    for (unsigned int i = 0; i < sizeof xt20_fn_sources / sizeof xt20_fn_sources[0]; ++i)
        if (xt20_fn_sources[i].table_id == table_id) return &xt20_fn_sources[i];
    return 0;
}

int Focalized_xt20NativeFn(void) { return xt20_native_fn.table != 0; }

int Focalized_xt20NativeFilmFn(void)
{
    return xt20_native_fn.table && xt20_native_fn.table->id == XT20_FN_FILM_SIMULATION_TABLE;
}

unsigned int Focalized_xt20NativeFnSectionTitle(const struct menu_table *table)
{
    return xt20_native_fn.table && (const struct menu_table *)table->parent == xt20_native_fn.table ?
        xt20_native_fn.section_title : 0;
}

int Focalized_xt20MenuPicker(void)
{
    return xt20_native_fn.table && xt20_native_fn.table->id == XT20_CUSTOM_PICKER_TABLE;
}

static int xt20_native_fn_visible(void)
{
    return xt20_native_fn.table && xpp_menu_current_table() == xt20_native_fn.table;
}

/* The extra Fn choice belongs to the Focal overlay. Stock's row list and
 * its preview transaction remain untouched. */
static int xt20_fn_lut(unsigned int index)
{
    return Focalized_xt20NativeFilmFn() &&
        index == xpp_menu_current_visible_row_count();
}


extern void menu_request_op(unsigned int operation, unsigned int source);
extern int ui_record_control_dispatch_candidate(void);

static void xt20_fn_back_to_wheel(void)
{
    const struct menu_table *table = xpp_menu_current_table();
    if (!table || !Focalized_xt20NativeFnSectionTitle(table)) return;
    menu_request_op(0x17u, 0x22u);
    (void)ui_record_control_dispatch_candidate();
    xt20_native_fn.returned = 1;
}

/* The focused choice is one of ISO's AUTO1 to AUTO3, whose child holds its
 * settings. Stock's OK opens them as RIGHT does. */
static int xt20_fn_on_iso_auto(void)
{
    if (!xt20_native_fn_visible()) return 0;
    const unsigned int raw = xpp_menu_current_visible_row(xpp_menu_current_visible_cursor());
    if (raw == ~0u || !xpp_menu_current_row_selectable(raw)) return 0;
    const struct menu_table *child =
        (const struct menu_table *)xt20_native_fn.table->rows[raw].child;
    return child && child->id == XPP_FOCAL_FN_ISO_AUTO_TABLE;
}

static void xt20_fn_finish_wheel(unsigned int source)
{
    if (xt20_native_fn_visible()) {
        menu_request_op(2u, source);
        (void)ui_record_control_dispatch_candidate();
    }
}

static void xt20_fn_cancel_wheel(void) { xt20_fn_finish_wheel(0x22u); }
static void xt20_fn_accept_wheel(void) { xt20_fn_finish_wheel(0x25u); }

int Focalized_xt20NativeFnExit(int apply)
{
    const struct menu_table *table = xpp_menu_current_table();
    void (*back)(void);
    if (!table || !xt20_native_fn.table) return 0;
    if (!apply && Focalized_xt20NativeFnSectionTitle(table)) back = xt20_fn_back_to_wheel;
    else if (xt20_native_fn_visible() &&
             (xt20_native_fn.returned || (apply && xt20_fn_on_iso_auto())))
        back = apply ? xt20_fn_accept_wheel : xt20_fn_cancel_wheel;
    else return 0;
    return xpp_menu_post_pending(back) || x70_menu_post(back) == 0;
}

/* Stock's highlight runs SETPARAM, which updates INPUT and the active
 * settings bank. Limit that same write to the active bank during preview:
 * backup_set normally copies the result to the canonical settings image. */
extern __attribute__((long_call)) void backup_set_field(unsigned int property, unsigned int value,
                             unsigned int bank, unsigned int operation);
extern volatile unsigned char live_picker_bank0[], live_picker_bank0_mirror[];
extern void ui_setp_publish_after_apply(void);
extern __attribute__((long_call)) int rec_setparam_publish(void);
/* Copy the shift of a white balance type to the values live view reads.
 * Stock runs it when the type changes, not for a shift that is only shown. */
extern __attribute__((long_call)) void rec_wb_shift_refresh(unsigned int record_mode, unsigned int wb);
extern volatile unsigned char input_wb;

enum xt20_preview_field {
    XT20_PREVIEW_WB, XT20_PREVIEW_KELVIN, XT20_PREVIEW_FILM,
    XT20_PREVIEW_FILTER_1, XT20_PREVIEW_FILTER_2,
    XT20_PREVIEW_SHIFT_R, XT20_PREVIEW_SHIFT_B, XT20_PREVIEW_FIELDS,
};
static const unsigned short xt20_preview_offsets[] = {
    [XT20_PREVIEW_WB] = XPP_LIVE_WB_OFFSET,
    [XT20_PREVIEW_KELVIN] = XPP_LIVE_WB_KELVIN_OFFSET,
    [XT20_PREVIEW_FILM] = XPP_LIVE_FILM_OFFSET,
    [XT20_PREVIEW_FILTER_1] = XPP_LIVE_FILM_FILTER_1_OFFSET,
    [XT20_PREVIEW_FILTER_2] = XPP_LIVE_FILM_FILTER_2_OFFSET,
};
static unsigned char xt20_opening_fields[XT20_PREVIEW_FIELDS];
/* Where each opening value belongs: a shift's byte depends on its WB type. */
static unsigned short xt20_opening_offsets[XT20_PREVIEW_FIELDS];
static struct FM_xpp_context xt20_preview_owner;
static unsigned int xt20_preview_writing;
static unsigned int xt20_preview_changed, xt20_preview_fields;
static unsigned char xt20_preview_values[XT20_PREVIEW_FIELDS];

/* Stock stores any setting by loading the whole bank from the saved image,
 * writing the field and saving the bank. It does so itself after each live
 * refresh, about 30 ms later, and a preview value, which is never saved, was
 * gone before live view used it (WB shift). Let stock finish, so the saved
 * image stays clean, then show the preview again. */
void FM_xt20_preview_backup_set_stock(void);
static int xt20_preview_over_store(unsigned int *args)
{
    const unsigned int fields = __atomic_load_n(&xt20_preview_fields, __ATOMIC_ACQUIRE);
    if (!fields || !xt20_current_page || ui_mode != 3u) return 0;
    args[0] = FM_ENTRY_ARGS_STOCK(FM_xt20_preview_backup_set,
        unsigned int(unsigned int, unsigned int, unsigned int, unsigned int))(
            args[0], args[1], args[2], args[3]);
    for (unsigned int i = 0; i < XT20_PREVIEW_FIELDS; ++i)
        if (__atomic_load_n(&xt20_preview_fields, __ATOMIC_ACQUIRE) & (1u << i))
            live_picker_bank0[xt20_opening_offsets[i]] = xt20_preview_values[i];
    return 1;
}

int FM_xt20_preview_backup_set(unsigned int *args)
{
    struct FM_xpp_context caller;
    enum xt20_preview_field field;
    unsigned int type = 0;
    if (args[2]) return 0;
    if (!__atomic_load_n(&xt20_preview_writing, __ATOMIC_ACQUIRE) ||
        !FM_xpp_context_current(&caller) ||
        !FM_xpp_context_equal(&xt20_preview_owner, &caller)) return xt20_preview_over_store(args);
    switch (args[0]) {
    case XPP_LIVE_REBUILD_AUX_PROPERTY: return 1;
    case XPP_LIVE_WB_PROPERTY: field = XT20_PREVIEW_WB; break;
    case XPP_LIVE_WB_KELVIN_PROPERTY: field = XT20_PREVIEW_KELVIN; break;
    case XPP_SETP_FILM_SIM: field = XT20_PREVIEW_FILM; break;
    case XPP_SETP_FILM_SIM + 1u: field = XT20_PREVIEW_FILTER_1; break;
    case XPP_SETP_FILM_SIM + 2u: field = XT20_PREVIEW_FILTER_2; break;
    default:
#if defined(XPP_LIVE_WB_SHIFT_TYPES) && defined(XPP_LIVE_WB_SHIFT_OFFSET)
        type = args[0] - (XPP_WB_TUNING_R + 1u);
        field = XT20_PREVIEW_SHIFT_R;
        if (type >= XPP_LIVE_WB_SHIFT_TYPES) {
            type = args[0] - (XPP_WB_TUNING_B + 1u);
            field = XT20_PREVIEW_SHIFT_B;
        }
        if (type >= XPP_LIVE_WB_SHIFT_TYPES) return 0;
        break;
#else
        (void)type;
        return 0;
#endif
    }
#if defined(XPP_LIVE_WB_SHIFT_TYPES) && defined(XPP_LIVE_WB_SHIFT_OFFSET)
    const unsigned int offset = field < XT20_PREVIEW_SHIFT_R ? xt20_preview_offsets[field] :
        XPP_LIVE_WB_SHIFT_OFFSET + 2u * type + (field == XT20_PREVIEW_SHIFT_B);
#else
    const unsigned int offset = xt20_preview_offsets[field];
#endif
    const unsigned char mirror = live_picker_bank0_mirror[offset];
    /* Another type's shift: the one shown before has ended. */
    if ((xt20_preview_fields & (1u << field)) && xt20_opening_offsets[field] != offset) {
        live_picker_bank0[xt20_opening_offsets[field]] = xt20_opening_fields[field];
        xt20_preview_fields &= ~(1u << field);
    }
    if (!(xt20_preview_fields & (1u << field))) {
        xt20_opening_fields[field] = live_picker_bank0[offset];
        xt20_opening_offsets[field] = (unsigned short)offset;
        xt20_preview_fields |= 1u << field;
    }
    backup_set_field(args[0], args[1], 0, 7);
    xt20_preview_values[field] = live_picker_bank0[offset];
    live_picker_bank0_mirror[offset] = mirror;
    return 1;
}
FM_ARM32_LONG_ENTRY_ARGS(backup_set, FM_xt20_preview_backup_set);

static void xt20_preview_choice(const struct xt20_setting *setting, unsigned int index)
{
    if (!FM_xpp_context_current(&xt20_preview_owner)) return;
    __atomic_store_n(&xt20_preview_writing, 1u, __ATOMIC_RELEASE);
    if (setting->parent_keys[index])
        FM_xppMenuPreviewStockRow(setting->property, setting->parent_keys[index]);
    /* A committed LUT uses PROVIA in stock; the strip's LUT key has no row. */
    unsigned int key = setting->keys[index] == XT20_LUT_KEY ? 0u : setting->keys[index];
    FM_xppMenuPreviewStockRow(setting->apply_properties[index], key);
    __atomic_store_n(&xt20_preview_writing, 0u, __ATOMIC_RELEASE);
    ui_setp_publish_after_apply();
    (void)rec_setparam_publish();
}

/* Show one stock value on the live image without storing it. */
static void xt20_preview_value(unsigned int property, unsigned int key)
{
    if (ui_mode != 3u || !FM_xpp_context_current(&xt20_preview_owner)) return;
    xt20_preview_changed = 1;
    __atomic_store_n(&xt20_preview_writing, 1u, __ATOMIC_RELEASE);
    FM_xppMenuPreviewStockRow(property, key);
    __atomic_store_n(&xt20_preview_writing, 0u, __ATOMIC_RELEASE);
}

static void xt20_preview_publish(void)
{
#if defined(XPP_LIVE_WB_SHIFT_TYPES) && defined(XPP_LIVE_WB_SHIFT_OFFSET)
    rec_wb_shift_refresh(input_record_mode, input_wb);
#endif
    ui_setp_publish_after_apply();
    (void)rec_setparam_publish();
}

static void xt20_preview_fields_back(void)
{
    for (unsigned int i = 0; i < XT20_PREVIEW_FIELDS; ++i)
        if (xt20_preview_fields & (1u << i))
            live_picker_bank0[xt20_opening_offsets[i]] = xt20_opening_fields[i];
}

void Focalized_xt20ImageQualityRestorePreview(void)
{
    const struct xt20_setting *setting = &xt20_setting;
    if (!xt20_preview_changed) return;
    /* The live image takes the temperature and the shift with the choice. */
    xt20_preview_fields_back();
    if (ui_mode == 3u && xt20_committed_index < setting->count)
        xt20_preview_choice(setting, xt20_committed_index);
    /* The opening choice need not use either filter or Kelvin. Restore
     * these inactive values too, including presets visited on the way. */
    xt20_preview_fields_back();
    const unsigned int shown = xt20_preview_fields;
    xt20_preview_fields = 0;
    xt20_preview_changed = 0;
    if (ui_mode == 3u && (shown & (1u << XT20_PREVIEW_SHIFT_R | 1u << XT20_PREVIEW_SHIFT_B)))
        xt20_preview_publish();
}

int Focalized_xt20ImageQualityModeChanged(void)
{
    return xt20_current_page && input_record_mode != xt20_opening_record_mode;
}

static void xt20_film_description(unsigned int resource, struct Focal_Text *out)
{
    unsigned char lines = 0;
    unsigned int used = 0;
    out->utf8[0] = 0;
    if (!resource) return;
    if (xpp_menu_word_text(resource) || !resource_text_metrics(resource, &lines, 0) || !lines) {
        (void)FM_XppFocal_valueText(resource, out->utf8, sizeof out->utf8);
        return;
    }
    for (unsigned int line = 0; line < lines && used + 1u < sizeof out->utf8; ++line) {
        unsigned int start = used;
        if (line) out->utf8[used++] = '\n';
        if (!FM_XppFocal_appendStockText(resource, line, out->utf8, sizeof out->utf8, &used)) {
            out->utf8[start] = 0;
            break;
        }
    }
}

static struct menu_table *xt20_find_option_table(unsigned int property,
                                                  unsigned int *parent_row)
{
    struct menu_table *root = menu_table_by_key(XT20_REC_IQ_KEY);
    unsigned int row;
    if (!root || !root->rows) return 0;
    for (row = 0; row < 128u; ++row) {
        unsigned int key = root->rows[row].key;
        struct menu_table *child;
        if (key == XT20_ROW_END) break;
        child = (struct menu_table *)root->rows[row].child;
        if (child && child->property == property) {
            *parent_row = row;
            return child;
        }
    }
    return 0;
}

/* The choice stock currently holds: a direct value, or a child value under its parent row. */
static unsigned int xt20_effective_choice(const struct xt20_setting *setting)
{
    unsigned int value = xpp_menu_effective_key(setting->property), index;
    if (setting->property == XT20_PROPERTY_FILM_SIMULATION && lut_engine_active()) {
        for (index = 0; index < setting->count; ++index)
            if (setting->keys[index] == XT20_LUT_KEY) return index;
    }
    for (index = 0; index < setting->count; ++index)
        if (!setting->parent_keys[index] && setting->keys[index] == value) return index;
    for (index = 0; index < setting->count; ++index)
        if (setting->parent_keys[index] && (setting->keys[index] == value ||
                (setting->parent_keys[index] == value &&
                 xpp_menu_effective_key(setting->apply_properties[index]) == setting->keys[index])))
            return index;
    return setting->count;
}

/* Whether stock offers a choice in the current record mode. A filter row (ACROS or
 * Monochrome) is offered with its parent row: stock's popup shows all four filters
 * once the parent is available. The filter tables' own properties share the film
 * conversion table, which has no record for some filter values (ACROS+Ye 18, +G 19),
 * so asking availability per filter value refuses choices stock offers. */
static int xt20_choice_allowed(const struct xt20_setting *setting, unsigned int property,
                               unsigned int key, unsigned int parent_key)
{
    if (parent_key) return avail_is_allowed(input_record_mode, setting->property, parent_key) != 0;
    return avail_is_allowed(input_record_mode, property, xpp_menu_availability_key(property, key)) != 0;
}

static int xt20_add_choice(unsigned int index, struct xt20_setting *setting,
                           unsigned int key, unsigned int property, unsigned int parent_key)
{
    unsigned int resource, slot = setting->count;
    if (slot >= XT20_MAX_CHOICES) {
        Focalized_xt20QualityProbe.error = 17;
        return 0;
    }
    /* menu_value_resource searches nested child tables by property: a child row (an
     * ACROS or Monochrome filter) is captioned under the child's own property, not the
     * setting's, whose value with the same key is another choice (PROVIA). */
    resource = menu_value_resource(XT20_REC_IQ_KEY, property, key, XT20_VALUE_CAPTION_WORD);
    if (!resource) {
        Focalized_xt20QualityProbe.error = 15;
        return 0;
    }
    if (!FM_XppFocal_valueText(resource,
            Focalized_xt20QualityProbe.choice_label, FOCAL_TEXT_BYTES)) {
        Focalized_xt20QualityProbe.error = 16;
        return 0;
    }
    setting->keys[slot] = key;
    setting->resources[slot] = resource;
    setting->artwork[slot] = menu_value_resource(XT20_REC_IQ_KEY, property, key,
                                                XT20_PICKER_ART_WORD);
    const unsigned int artwork = setting->artwork[slot];
    setting->artwork_width[slot] = artwork ? icon_width(artwork) : 0;
    setting->artwork_height[slot] = artwork ? icon_height(artwork) : 0;
    setting->description[slot] = index == XT20_SETTING_FILM_SIMULATION ?
        menu_value_resource(XT20_REC_IQ_KEY, property, key, XT20_FILM_DESCRIPTION_WORD) : 0;
    setting->apply_properties[slot] = property;
    setting->parent_keys[slot] = parent_key;
    setting->allowed[slot] = xt20_choice_allowed(setting, property, key, parent_key);
    Focalized_xt20QualityProbe.option_keys[index][slot] = key;
    Focalized_xt20QualityProbe.option_resources[index][slot] = resource;
    Focalized_xt20QualityProbe.option_allowed[index][slot] = setting->allowed[slot];
    setting->allowed_count += setting->allowed[slot] != 0;
    setting->count = slot + 1;
    Focalized_xt20QualityProbe.option_counts[index] = setting->count;
    Focalized_xt20QualityProbe.allowed_counts[index] = setting->allowed_count;
    return 1;
}

/* FILM SIMULATION's last choice: the LUT level. It has no stock record; the
 * body supplies its texts and the engine its state. */
static void xt20_add_lut_choice(unsigned int index, struct xt20_setting *setting)
{
    const unsigned int slot = setting->count;
    if (slot >= XT20_MAX_CHOICES) return;
    setting->keys[slot] = XT20_LUT_KEY;
    setting->resources[slot] = 0;
    setting->artwork[slot] = 0;
    setting->artwork_width[slot] = 0;
    setting->artwork_height[slot] = 0;
    setting->description[slot] = 0;
    setting->apply_properties[slot] = setting->property;
    setting->parent_keys[slot] = 0;
    setting->allowed[slot] = Focalized_xt20LutChoice ? Focalized_xt20LutChoice() : 0;
    setting->count = slot + 1u;
    setting->allowed_count += setting->allowed[slot] != 0;
    Focalized_xt20QualityProbe.option_keys[index][slot] = XT20_LUT_KEY;
    Focalized_xt20QualityProbe.option_resources[index][slot] = 0;
    Focalized_xt20QualityProbe.option_allowed[index][slot] = setting->allowed[slot];
    Focalized_xt20QualityProbe.option_counts[index] = setting->count;
    Focalized_xt20QualityProbe.allowed_counts[index] = setting->allowed_count;
}

static int xt20_setting_prepare(unsigned int index, unsigned int property)
{
    struct menu_table *root = menu_table_by_key(XT20_REC_IQ_KEY);
    struct menu_table *table;
    struct xt20_setting *setting = &xt20_setting;
    unsigned int row;
    if (!root || !root->rows || !root->resources) {
        Focalized_xt20QualityProbe.error = 10;
        return 0;
    }
    table = xt20_find_option_table(property, &setting->parent_row);
    if (!table) {
        Focalized_xt20QualityProbe.error = 11;
        return 0;
    }
    if (table->property != property || !table->rows || !table->resources) {
        Focalized_xt20QualityProbe.error = 12;
        return 0;
    }
    setting->property = table->property;
    setting->table_id = table->id;
    setting->parent_resource = menu_row_resource(XT20_REC_IQ_KEY,
                                                 setting->parent_row, XT20_ROW_CAPTION_WORD);
    Focalized_xt20QualityProbe.property = setting->property;
    Focalized_xt20QualityProbe.table_id = setting->table_id;
    Focalized_xt20QualityProbe.properties[index] = setting->property;
    Focalized_xt20QualityProbe.table_ids[index] = setting->table_id;
    Focalized_xt20QualityProbe.parent_rows[index] = setting->parent_row;
    Focalized_xt20QualityProbe.parent_resources[index] = setting->parent_resource;
    if (!setting->parent_resource) {
        Focalized_xt20QualityProbe.error = 13;
        return 0;
    }
    if (!FM_XppFocal_stockText(setting->parent_resource,
                            Focalized_xt20QualityProbe.parent_labels[index],
                            FOCAL_TEXT_BYTES)) {
        Focalized_xt20QualityProbe.error = 14;
        return 0;
    }
    setting->count = 0;
    setting->allowed_count = 0;
    for (row = 0; row < XT20_MAX_CHOICES; ++row) {
        unsigned int key = table->rows[row].key;
        struct menu_table *child;
        if (key == XT20_ROW_END) break;
        child = (struct menu_table *)table->rows[row].child;
        /* A row with its own stock caption is one choice, whatever it opens (WB fine-tune,
         * the Kelvin list); a captionless row opening a child table is a category whose
         * child rows are the choices (Film Simulation's ACROS and Monochrome filters). */
        if (child && child->rows &&
                !menu_value_resource(XT20_REC_IQ_KEY, setting->property, key, XT20_VALUE_CAPTION_WORD)) {
            unsigned int child_row;
            for (child_row = 0; child_row < XT20_MAX_CHOICES; ++child_row) {
                unsigned int child_key = child->rows[child_row].key;
                if (child_key == XT20_ROW_END) break;
                if (!xt20_add_choice(index, setting, child_key, child->property, key))
                    return 0;
            }
            if (child_row == XT20_MAX_CHOICES) {
                Focalized_xt20QualityProbe.error = 17;
                return 0;
            }
        } else if (!xt20_add_choice(index, setting, key, setting->property, 0)) {
            return 0;
        }
    }
    if (row == XT20_MAX_CHOICES && table->rows[row].key != XT20_ROW_END) {
        Focalized_xt20QualityProbe.error = 17;
        return 0;
    }
    if (index == XT20_SETTING_FILM_SIMULATION && Focalized_xt20LutChoice && Focalized_xt20LutChoice())
        xt20_add_lut_choice(index, setting);
    if (!setting->count || !setting->allowed_count) {
        Focalized_xt20QualityProbe.error = 18;
        return 0;
    }
    row = xt20_effective_choice(setting);
    if (row == setting->count) {
        Focalized_xt20QualityProbe.error = 19;
        return 0;
    }
    return 1;
}

extern void FM_XppFocal_menuInvalidate(void);

static void xt20_refresh_values(void)
{
    unsigned int index;
    for (index = 0; index < XT20_SETTING_COUNT; ++index) {
        unsigned int property = xt20_properties[index];
        unsigned int value = xpp_menu_effective_key(property);
        Focalized_xt20QualityProbe.effective_values[index] = value;
        Focalized_xt20QualityProbe.effective_resources[index] =
            menu_value_resource(XT20_REC_IQ_KEY, property, value, XT20_VALUE_CAPTION_WORD);
    }
    Focalized_xt20QualityProbe.effective_value =
        Focalized_xt20QualityProbe.effective_values[xt20_current_setting];
    Focalized_xt20QualityProbe.effective_resource =
        Focalized_xt20QualityProbe.effective_resources[xt20_current_setting];
}

static void xt20_show_choice(void)
{
    struct xt20_setting *setting = &xt20_setting;
    Focalized_xt20QualityProbe.page = xt20_current_page;
    Focalized_xt20QualityProbe.setting = xt20_current_setting;
    Focalized_xt20QualityProbe.property = setting->property;
    Focalized_xt20QualityProbe.table_id = setting->table_id;
    Focalized_xt20QualityProbe.choice_count = setting->count;
    Focalized_xt20QualityProbe.allowed_count = setting->allowed_count;
    Focalized_xt20QualityProbe.choice_index = xt20_choice_index;
    Focalized_xt20QualityProbe.choice_key = setting->keys[xt20_choice_index];
    if (!FM_XppFocal_valueText(setting->resources[xt20_choice_index],
        Focalized_xt20QualityProbe.choice_label, FOCAL_TEXT_BYTES)) {
        struct Focal_Text name, description;
        if (setting->keys[xt20_choice_index] == XT20_LUT_KEY &&
            Focalized_xt20LutChoiceText && Focalized_xt20LutChoiceText(&name, &description))
            memcpy(Focalized_xt20QualityProbe.choice_label, name.utf8,
                   sizeof Focalized_xt20QualityProbe.choice_label);
        else
            Focalized_xt20QualityProbe.choice_label[0] = 0;
    }
}

void Focalized_xt20ImageQualityPrepare(void)
{
    const struct menu_table *root = menu_table_by_key(XT20_REC_IQ_KEY);
    unsigned int index;
    if (root) Focalized_xt20QualityProbe.root_table_id = root->id;
    for (index = 0; index < XT20_SETTING_COUNT; ++index) {
        unsigned int parent_row;
        const struct menu_table *table = xt20_find_option_table(xt20_properties[index], &parent_row);
        if (table) {
            Focalized_xt20QualityProbe.parent_rows[index] = parent_row;
            Focalized_xt20QualityProbe.table_ids[index] = table->id;
        }
        Focalized_xt20QualityProbe.properties[index] = xt20_properties[index];
    }
    Focalized_xt20QualityProbe.ready = 1;
}

unsigned int Focalized_xt20ImageQualityPageIndex(void)
{
    if (xt20_native_fn_visible()) return XT20_FN_NATIVE_PICKER;
    return xt20_current_page;
}

/* ---- The live picker (X70 model) ---------------------------------------
 *
 * The I.Q. tab's FILM SIMULATION and WHITE BALANCE rows are shown as stock's
 * own selectors are: a wheel of the stock strip chips over the live image,
 * with the option's name and description on the card. The choice data (keys,
 * captions, allowed rows) is the list model above; only the presentation
 * changes. WHITE BALANCE additionally opens the two-axis shift grid. */
static unsigned int xt20_live_shift, xt20_live_shift_row;
/* Stock's own Fn selector opened this picker (not the I.Q. row). */
static unsigned int xt20_live_fn;
static int xt20_live_values[2], xt20_live_opening[2];

int Focalized_xt20ImageQualityOption(unsigned int index, struct Focal_PickerOption *out);
int Focalized_xt20ImageQualityActivate(unsigned int root_focus);
int Focalized_xt20ImageQualityBack(void);
static void xt20_live_publish(void);

static void xt20_live_number(char *out, unsigned int capacity, unsigned int *used,
                             int value)
{
    char digits[12];
    unsigned int length = 0;
    unsigned int negative = value < 0;
    unsigned int magnitude = negative ? (unsigned int)(-value) : (unsigned int)value;
    do {
        digits[length++] = (char)('0' + magnitude % 10u);
        magnitude /= 10u;
    } while (magnitude && length < sizeof digits);
    if (negative && *used + 1u < capacity) out[(*used)++] = '-';
    while (length && *used + 1u < capacity) out[(*used)++] = digits[--length];
    if (*used < capacity) out[*used] = 0;
}

/* Each white balance type keeps its own shift: the WB table's row `index`
 * follows the stock UI_SETP_WB_TUNING_R_AUTO ... _B_UNDERWATER enum order
 * (AUTO, CUSTOM 1..3, KELVIN, the remaining light types). */
static unsigned int xt20_live_axis_property(unsigned int axis, unsigned int index)
{
    return (axis ? XPP_WB_TUNING_B : XPP_WB_TUNING_R) + 1u +
        xt20_setting.keys[index];
}

/* Stock's WBMENU description: both shift axes of white balance `index`, as
 * its own tuning screen labels them ("R:  0 B:  0"). */
static void xt20_live_axes(const int values[2], char *out, unsigned int capacity)
{
    static const char *const label[2] = {"R: ", " B: "};
    unsigned int used = 0, axis;
    if (!out || !capacity) return;
    out[0] = 0;
    for (axis = 0; axis < 2u; ++axis) {
        const char *text = label[axis];
        const int value = values[axis];
        while (*text && used + 1u < capacity) out[used++] = *text++;
        if (value >= 0 && used + 1u < capacity) out[used++] = ' ';
        xt20_live_number(out, capacity, &used, value);
    }
    if (used < capacity) out[used] = 0;
}

/* The live conversion table of stock's COLOR TEMPERATURE supplies the temperature of a key. */
extern const unsigned int *const setp_conv_tables[];
enum { XT20_KELVIN_CONVERSION_WORDS = 4, XT20_KELVIN_TEMPERATURE_WORD = 3 };
static unsigned int xt20_kelvin_text(unsigned int key, char *out, unsigned int capacity)
{
    unsigned int used = 0;
    xt20_live_number(out, capacity, &used,
        (int)setp_conv_tables[XPP_SETP_KELVIN][key * XT20_KELVIN_CONVERSION_WORDS + XT20_KELVIN_TEMPERATURE_WORD]);
    if (used + 1u < capacity) {
        out[used++] = 'K';
        out[used] = 0;
    }
    return used;
}

/* The shift grid's values, from the stored tuning axes of `index`. Stock's row keys count
 * down from +9 (key 0), so the axis value is the row zero minus the key. */
static void xt20_live_read_shift(unsigned int index, int values[2])
{
    values[0] = XT20_WB_TUNING_ROW_ZERO -
        (int)xpp_menu_effective_key(xt20_live_axis_property(0u, index));
    values[1] = XT20_WB_TUNING_ROW_ZERO -
        (int)xpp_menu_effective_key(xt20_live_axis_property(1u, index));
}

/* Show both axes of white balance `index` on the live image. */
static void xt20_live_preview_shift(unsigned int index, const int values[2])
{
    for (unsigned int axis = 0; axis < 2u; ++axis)
        xt20_preview_value(xt20_live_axis_property(axis, index),
                           (unsigned int)(XT20_WB_TUNING_ROW_ZERO - values[axis]));
    xt20_preview_publish();
}

/* Apply one axis the way stock's own tuning screen does. */
static int xt20_live_apply_axis(unsigned int axis, unsigned int index, int value)
{
    unsigned int property = xt20_live_axis_property(axis, index);
    if (value < XT20_WB_TUNING_MIN) value = XT20_WB_TUNING_MIN;
    if (value > XT20_WB_TUNING_MAX) value = XT20_WB_TUNING_MAX;
    if ((int)xpp_menu_effective_key(property) == XT20_WB_TUNING_ROW_ZERO - value) return 1;
    return FM_XppFocal_menuApplyValue(property,
        (unsigned int)(XT20_WB_TUNING_ROW_ZERO - value));
}

/* Fill the probe with what the wheel or grid shows. */
static void xt20_live_publish(void)
{
    struct Focalized_XT20LiveProbe *probe = &Focalized_xt20LiveProbe;
    struct xt20_setting *setting = &xt20_setting;
    struct Focal_PickerOption option;
    unsigned int current = xt20_current_page ? xt20_committed_index : xt20_effective_choice(setting);
    memset(&option, 0, sizeof option);
    probe->page = xt20_current_page;
    probe->setting = xt20_current_page ? xt20_current_setting + 1u : 0u;
    probe->count = xt20_current_page ? setting->count : 0u;
    probe->index = xt20_choice_index;
    probe->current = current < setting->count ? current : 0u;
    probe->opens = 0;
    probe->artwork = 0;
    memcpy(probe->title, Focalized_xt20QualityProbe.parent_labels[xt20_current_setting],
           sizeof probe->title);
    memset(probe->name, 0, sizeof probe->name);
    memset(probe->description, 0, sizeof probe->description);
    if (xt20_current_page && Focalized_xt20ImageQualityOption(xt20_choice_index, &option)) {
        memcpy(probe->name, option.name.utf8, sizeof probe->name - 1u);
        memcpy(probe->description, option.description.utf8, sizeof probe->description - 1u);
        probe->artwork = option.artwork;
        probe->opens = option.opens;
    }
    probe->shift = xt20_live_shift;
    probe->values[0] = xt20_live_values[0];
    probe->values[1] = xt20_live_values[1];
    probe->opening[0] = xt20_live_opening[0];
    probe->opening[1] = xt20_live_opening[1];
    if (xt20_live_shift)
        xt20_live_axes(xt20_live_values, probe->caption, sizeof probe->caption);
    else
        memcpy(probe->caption, probe->description, sizeof probe->caption);
}

extern __attribute__((long_call)) unsigned int backup_get(unsigned int property,
    unsigned int bank, unsigned int stored, unsigned int profile);
extern __attribute__((long_call)) unsigned int uicom_map_setting_code_body(unsigned int property,
    unsigned int value, unsigned int from, unsigned int to);

/* Stock's CUSTOM row badges read the film from each slot's backup profile. */
static unsigned int xt20_custom_picker_artwork(unsigned int property, unsigned int key)
{
    unsigned int profile = uicom_map_setting_code_body(property, key, 0, 1);
    if (profile >= XT20_CUSTOM_SLOT_COUNT) return 0;
    unsigned int stored = backup_get(XT20_PROPERTY_FILM_SIMULATION, 0, 0, profile);
    unsigned int film = uicom_map_setting_code_body(XT20_PROPERTY_FILM_SIMULATION, stored, 1, 0);
    /* The ACROS and MONOCHROME badges are in their filter sub-tables. */
    unsigned int film_property = XT20_PROPERTY_FILM_SIMULATION;
    if (film >= XT20_ACROS_FIRST_KEY && film <= XT20_ACROS_LAST_KEY)
        film_property += 1u;
    else if (film >= XT20_MONOCHROME_FIRST_KEY && film <= XT20_MONOCHROME_LAST_KEY)
        film_property += 2u;
    return menu_value_resource(XT20_REC_IQ_KEY, film_property, film, XT20_PICKER_ART_WORD);
}

static const struct menu_resource *xt20_fn_display_record(unsigned int raw)
{
    const struct menu_table *table = xt20_native_fn.table;
    const struct menu_resource *record = &table->resources[raw];
    if (table->id == XT20_FN_FILM_SIMULATION_TABLE &&
        !record->words[XT20_VALUE_CAPTION_WORD]) {
        /* Stock's ACROS and MONOCHROME categories keep their artwork and
         * caption in the unfiltered first row of their filter tables. */
        const struct menu_table *child = (const struct menu_table *)table->rows[raw].child;
        if (child && child->resources) return child->resources;
    }
    return record;
}

/* Picker strip and WB shift title use the stock monochrome palette. */
int Focalized_xt20ImageQualityArtworkMask(unsigned int id)
{
    if (Focalized_xt20MenuPicker()) {
        for (unsigned int raw = 0; raw < XT20_CUSTOM_SLOT_COUNT; ++raw)
            if (xt20_native_fn.custom_artwork[raw] == id) return 1;
    } else if (xt20_native_fn_visible() && !xt20_native_fn.text_chips) {
        unsigned int rows = xpp_menu_current_raw_row_count();
        for (unsigned int raw = 0; raw < rows; ++raw)
            if (xt20_fn_display_record(raw)->words[XT20_PICKER_ART_WORD] == id)
                return 1;
    }
    for (unsigned int index = 0; index < xt20_setting.count; ++index)
        if (xt20_setting.artwork[index] == id) return 1;
    return 0;
}

static const struct menu_resource *xt20_fn_record(unsigned int index)
{
    unsigned int raw = xpp_menu_current_visible_row(index);
    return raw != ~0u ? &xt20_native_fn.table->resources[raw] : 0;
}

extern unsigned int FM_XppFocal_captionGlyph(const char *text);
extern int FM_XppFocal_pixelSizeLabel(unsigned int size, char *out, unsigned int capacity);

static int xt20_fn_name(unsigned int raw, const struct menu_resource *record,
                        struct Focal_Text *out)
{
    const struct menu_table *table = xt20_native_fn.table;
    if (table->id == XT20_AF_C_CUSTOM_SETTINGS_TABLE) {
        char label[] = "SET 0";
        label[4] += (char)(table->rows[raw].key + 1);
        Focal_textSet(out, label);
        return 1;
    }
    if (table->id == XT20_FN_IMAGE_SIZE_TABLE &&
        (record->words[XT20_VALUE_CAPTION_WORD] >> 24) == 0xffu) {
        const unsigned int key = table->rows[raw].key;
        unsigned int size = key - XT20_FN_IMAGE_SIZE_FIRST_SPLIT_KEY;
        if (size < 3u) {
            if (FM_XppFocal_pixelSizeLabel(size, out->utf8, sizeof out->utf8)) return 1;
            char label[] = {"LMS"[size], 0};
            Focal_textSet(out, label);
            return 1;
        }
        /* Nine native rows, with three aspect ratios per size class. */
        size = (key - 1u) / 4u;
        unsigned int ratio = (key - 1u) % 4u;
        if (size < 3u && ratio < 3u) {
            static const char ratios[][5] = {"3:2", "16:9", "1:1"};
            out->utf8[0] = "LMS"[size];
            out->utf8[1] = ' ';
            strcpy(out->utf8 + 2, ratios[ratio]);
            return 1;
        }
        return 0;
    }
    if (!FM_XppFocal_valueText(record->words[XT20_VALUE_CAPTION_WORD],
                             out->utf8, sizeof out->utf8)) return 0;
    if (table->id == XT20_FN_FACE_EYE_TABLE && FM_XppFocal_captionGlyph(out->utf8))
        memmove(out->utf8, out->utf8 + 3, strlen(out->utf8 + 3) + 1u);
    return 1;
}

static void xt20_fn_artwork(unsigned int raw, struct Focal_PickerOption *out)
{
    const struct menu_resource *record = xt20_fn_display_record(raw);
    unsigned int id = record->words[XT20_PICKER_ART_WORD];
    if (Focalized_xt20MenuPicker() && raw < XT20_CUSTOM_SLOT_COUNT)
        id = xt20_native_fn.custom_artwork[raw];
    if (!xt20_native_fn.text_chips && (id >> 24) == 0xffu) {
        out->artwork_width = icon_width(id);
        out->artwork_height = icon_height(id);
        if (out->artwork_width && out->artwork_height) out->artwork = id;
    }
    if (!out->artwork) out->text_chip = xt20_fn_name(raw, record, &out->name);
}

static void xt20_lut_artwork(struct Focal_PickerOption *out)
{
    out->artwork = XT20_LUT_BADGE_ID;
    out->artwork_width = 46;
    out->artwork_height = 46;
}

static int xt20_is_lut(unsigned int index)
{
    if (xt20_native_fn_visible()) return xt20_fn_lut(index);
    return xt20_current_page && index < xt20_setting.count &&
        xt20_setting.keys[index] == XT20_LUT_KEY;
}

void Focalized_xt20ImageQualityArtwork(unsigned int index, struct Focal_PickerOption *out)
{
    const struct xt20_setting *setting = &xt20_setting;
    if (xt20_is_lut(index)) {
        xt20_lut_artwork(out);
        return;
    }
    if (xt20_native_fn_visible()) {
        unsigned int raw = xpp_menu_current_visible_row(index);
        if (raw != ~0u) xt20_fn_artwork(raw, out);
        return;
    }
    if (!xt20_current_page || index >= setting->count) return;
    out->artwork = setting->artwork[index];
    out->artwork_width = setting->artwork_width[index];
    out->artwork_height = setting->artwork_height[index];
}

extern int FM_XppFocal_isoAutoSummary(const struct menu_table *child, unsigned int key, char *out,
                                      unsigned int capacity);

/* An option as the picker's card and strip show it. */
int Focalized_xt20ImageQualityOption(unsigned int index, struct Focal_PickerOption *out)
{
    struct xt20_setting *setting;
    char text[FOCAL_TEXT_BYTES];
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (xt20_is_lut(index)) {
        if (!Focalized_xt20LutChoiceText || !Focalized_xt20LutChoiceText(&out->name, &out->description)) return 0;
        xt20_lut_artwork(out);
        out->opens = 1;
        return 1;
    }
    if (xt20_native_fn_visible()) {
        const struct menu_resource *record = xt20_fn_record(index);
        unsigned int raw = xpp_menu_current_visible_row(index);
        if (!record) return 0;
        xt20_fn_artwork(raw, out);
        const struct menu_table *child = (const struct menu_table *)xt20_native_fn.table->rows[raw].child;
        out->opens = child != 0;
        if (FM_XppFocal_isoAutoSummary(child, xt20_native_fn.table->rows[raw].key,
                                     text, sizeof text))
            Focal_textSet(&out->description, text);
        if (!xt20_fn_name(raw, xt20_fn_display_record(raw), &out->name)) return 0;
        if (xt20_native_fn.table->id == XT20_FN_FILM_SIMULATION_TABLE) {
            xt20_film_description(record->words[XT20_FILM_DESCRIPTION_WORD], &out->description);
        } else if (xt20_native_fn.table->id == XT20_AF_C_CUSTOM_SETTINGS_TABLE) {
            char *description = out->description.utf8;
            size_t prefix = strlen(out->name.utf8);
            xt20_film_description(record->words[XT20_FILM_DESCRIPTION_WORD], &out->description);
            /* The set name already appears on the row and the card. */
            if (!memcmp(description, out->name.utf8, prefix) &&
                (description[prefix] == ' ' || description[prefix] == '\n')) {
                char *details = description + prefix + 1u;
                memmove(description, details, strlen(details) + 1u);
            }
        }
        return 1;
    }
    if (!xt20_current_page) return 0;
    setting = &xt20_setting;
    if (index >= setting->count) return 0;
    if (!FM_XppFocal_valueText(setting->resources[index], text, sizeof text)) return 0;
    Focal_textSet(&out->name, text);
    if (xt20_current_setting == XT20_SETTING_WHITE_BALANCE) {
        int values[2];
        unsigned int used = 0;
        xt20_live_read_shift(index, values);
        /* The K row names its stored temperature before its shift. */
        if (setting->keys[index] == XPP_WB_KELVIN) {
            used = xt20_kelvin_text(xpp_menu_effective_key(XPP_SETP_KELVIN), text, sizeof text);
            text[used++] = ' ';
            text[used++] = ' ';
        }
        xt20_live_axes(values, text + used, sizeof text - used);
        Focal_textSet(&out->description, text);
        out->opens = 1;
    } else {
        xt20_film_description(setting->description[index], &out->description);
    }
    Focalized_xt20ImageQualityArtwork(index, out);
    return 1;
}

unsigned int Focalized_xt20ImageQualityCount(void)
{
    if (xt20_native_fn_visible())
        return xpp_menu_current_visible_row_count() + !!Focalized_xt20NativeFilmFn();
    return xt20_current_page ? xt20_setting.count : 0u;
}

unsigned int Focalized_xt20ImageQualityIndex(void)
{
    if (xt20_native_fn_visible())
        return xt20_native_fn.lut_focused ? xpp_menu_current_visible_row_count() :
            xpp_menu_current_visible_cursor();
    return xt20_current_page ? xt20_choice_index : 0u;
}

unsigned int Focalized_xt20ImageQualityCurrent(void)
{
    if (xt20_native_fn_visible()) return xt20_committed_index;
    return xt20_current_page &&
        xt20_committed_index < xt20_setting.count ?
        xt20_committed_index : 0u;
}

int Focalized_xt20ImageQualityAllowed(unsigned int index)
{
    struct xt20_setting *setting;
    if (xt20_native_fn_visible())
        return xt20_fn_lut(index) ||
            xpp_menu_current_row_selectable(xpp_menu_current_visible_row(index));
    if (!xt20_current_page) return 0;
    setting = &xt20_setting;
    return index < setting->count && setting->allowed[index] != 0;
}

unsigned int Focalized_xt20ImageQualityKind(void)
{
    return xt20_current_page ? xt20_current_setting + 1u : 0u;
}

/* The shift grid's caption (the axes readout) as the page draws it. */
int Focalized_xt20ImageQualityCaption(char *out, unsigned int capacity)
{
    if (!out || !capacity || !xt20_live_shift) return 0;
    xt20_live_axes(xt20_live_values, out, capacity);
    return 1;
}

int Focalized_xt20ImageQualityTitle(char *out, unsigned int capacity)
{
    if (xt20_native_fn_visible()) {
        const struct menu_table *table = xt20_native_fn.table;
        unsigned int resource = table->resources[0].words[XT20_FN_TITLE_WORD];
        if (Focalized_xt20MenuPicker()) {
            const struct menu_table *parent = (const struct menu_table *)table->parent;
            for (unsigned int raw = 0; parent->rows[raw].key != XT20_ROW_END; ++raw) {
                if ((const struct menu_table *)parent->rows[raw].child != table) continue;
                resource = parent->resources[raw].words[XT20_ROW_CAPTION_WORD];
                break;
            }
        }
        return FM_XppFocal_valueText(resource, out, capacity);
    }
    unsigned int used = 0;
    const char *text = Focalized_xt20QualityProbe.parent_labels[xt20_current_setting];
    if (!out || !capacity) return 0;
    out[0] = 0;
    while (text[used] && used + 1u < capacity) {
        out[used] = text[used];
        ++used;
    }
    out[used] = 0;
    return used != 0;
}

/* Focus an option and run the stock live-view apply. */
int Focalized_xt20ImageQualityFocus(unsigned int index)
{
    struct xt20_setting *setting;
    if (!xt20_current_page) return 0;
    setting = &xt20_setting;
    if (index >= setting->count || !setting->allowed[index] ||
        index == xt20_choice_index || ui_mode != 3u) return 0;
    if (xt20_committed_index < setting->count) {
        xt20_preview_changed = 1;
        xt20_preview_choice(setting, index);
    }
    xt20_choice_index = index;
    xt20_show_choice();
    if (xt20_live_shift) {
        xt20_live_read_shift(xt20_live_shift_row, xt20_live_values);
    }
    xt20_live_publish();
    return 1;
}

/* The grid's values, as its cursor holds them. */
void Focalized_xt20ImageQualityShiftValues(int values[2])
{
    if (values) {
        values[0] = xt20_live_values[0];
        values[1] = xt20_live_values[1];
    }
}

/* The stock COLOR TEMPERATURE list carries the allowed keys. */
static const struct menu_table *xt20_kelvin_table;
static unsigned int xt20_kelvin_count;
static int xt20_kelvin_index;
static unsigned int xt20_kelvin_opening;
/* The temperature OK took on to the shift grid, not stored yet, and whether
 * the page still has to open that grid. */
static const struct menu_table *xt20_kelvin_held;
static unsigned char xt20_kelvin_shift_wanted;

static void xt20_kelvin_preview(unsigned int key)
{
    xt20_preview_value(XPP_SETP_WB, XPP_WB_KELVIN);
    xt20_preview_value(XPP_SETP_KELVIN, key);
    xt20_preview_publish();
}

/* The temperature belongs to the choice that SET makes. */
static int xt20_kelvin_store(const struct menu_table *table)
{
    return FM_XppFocal_menuApplyValue(XPP_SETP_KELVIN, table->rows[xt20_kelvin_index].key);
}

static void xt20_kelvin_drop(void)
{
    xt20_kelvin_table = 0;
    xt20_kelvin_held = 0;
    xt20_kelvin_shift_wanted = 0;
}

/* 1 once when OK in the temperature slider asked for the shift grid. */
int Focalized_xt20KelvinOpensShift(void)
{
    const int wanted = xt20_kelvin_shift_wanted;
    xt20_kelvin_shift_wanted = 0;
    return wanted;
}

/* BACK in that grid returns to the temperature it came from. */
void Focalized_xt20KelvinResume(void)
{
    if (!xt20_kelvin_held) return;
    xt20_kelvin_table = xt20_kelvin_held;
    xt20_kelvin_held = 0;
}

int Focalized_xt20KelvinOpen(unsigned int index)
{
    unsigned int parent;
    if (xt20_current_page != XT20_SETTING_WHITE_BALANCE + 1u ||
        index >= xt20_setting.count || xt20_setting.keys[index] != XPP_WB_KELVIN)
        return 0;
    const struct menu_table *wb = xt20_find_option_table(XT20_PROPERTY_WHITE_BALANCE, &parent);
    if (!wb) return 0;
    for (unsigned int row = 0; wb->rows[row].key != XT20_ROW_END; ++row) {
        if (wb->rows[row].key != XPP_WB_KELVIN) continue;
        const struct menu_table *table = (const struct menu_table *)wb->rows[row].child;
        if (!table || table->property != XPP_SETP_KELVIN || !table->rows) return 0;
        const unsigned int count = FM_XppStock_tableRows(table);
        if (!count) return 0;
        const unsigned int current = xpp_menu_effective_key(XPP_SETP_KELVIN);
        xt20_kelvin_index = 0;
        for (unsigned int step = 0; step < count; ++step)
            if (table->rows[step].key == current) xt20_kelvin_index = (int)step;
        xt20_kelvin_drop();
        xt20_kelvin_opening = current;
        xt20_kelvin_count = count;
        xt20_kelvin_table = table;
        xt20_kelvin_preview(table->rows[xt20_kelvin_index].key);
        FM_FocalHost_redraw();
        return 1;
    }
    return 0;
}

int Focalized_xt20KelvinActive(void) { return xt20_kelvin_table != 0; }

static void xt20_kelvin_request(void *context, unsigned int operation, int amount)
{
    (void)context;
    if (!xt20_kelvin_table) return;
    if (operation == FOCAL_SLIDER_SET || operation == FOCAL_SLIDER_STEP) {
        int target = amount;
        if (operation == FOCAL_SLIDER_STEP)
            target += (int)xt20_kelvin_count - 1 - xt20_kelvin_index;
        if (target < 0) target = 0;
        if ((unsigned int)target >= xt20_kelvin_count) target = (int)xt20_kelvin_count - 1;
        /* Stock orders the rows by descending temperature.
         * The slider's top represents the highest temperature. */
        if (xt20_kelvin_index == (int)xt20_kelvin_count - 1 - target) return;
        xt20_kelvin_index = (int)xt20_kelvin_count - 1 - target;
        xt20_kelvin_preview(xt20_kelvin_table->rows[xt20_kelvin_index].key);
    } else if (operation == FOCAL_SLIDER_OPEN) {
        /* The shift of this white balance, over the temperature shown. */
        xt20_kelvin_held = xt20_kelvin_table;
        xt20_kelvin_table = 0;
        if (Focalized_xt20ImageQualityTreeActive()) xt20_kelvin_shift_wanted = 1;
        else if (!Focalized_xt20ImageQualityShiftOpen()) Focalized_xt20KelvinResume();
    } else {
        if (operation == FOCAL_SLIDER_ACCEPT) {
            Focalized_xt20ImageQualityRestorePreview();
            if (!FM_XppFocal_menuApplyValue(XPP_SETP_WB, XPP_WB_KELVIN) ||
                !xt20_kelvin_store(xt20_kelvin_table)) return;
            x70_menu_refresh_checkpoint();
            xt20_committed_index = xt20_choice_index;
            FM_XppFocal_menuInvalidate();
            (void)rec_setparam_publish();
            if (Focalized_xt20ImageQualityTreeActive()) Focalized_MenuStack_requestBack();
            xt20_live_publish();
        } else {
            /* The wheel still shows this option, with its stored value. */
            xt20_kelvin_preview(xt20_kelvin_opening);
        }
        xt20_kelvin_drop();
    }
    FM_FocalHost_redraw();
}

int Focalized_xt20KelvinEditor(void)
{
    if (!xt20_kelvin_table) return 0;
    const unsigned int key = xt20_kelvin_table->rows[xt20_kelvin_index].key;
    struct Focal_SliderContent content = {
        .title = {"COLOR TEMPERATURE"},
        .hints = {{.glyph_role = FOCAL_FOOTER_GLYPH_LEFT, .text = "SET"},
                  {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SHIFT"}},
        .minimum = 0, .maximum = (int)xt20_kelvin_count - 1,
        .current = (int)xt20_kelvin_count - 1 - xt20_kelvin_index, .live_image = 1,
        .opens = 1,
    };
    (void)xt20_kelvin_text(key, content.value.utf8, sizeof content.value.utf8);
    FOCAL_LIVE_SLIDER(.id = FOCAL_ID("wb-kelvin-editor").id, .content = &content,
                      .request = xt20_kelvin_request);
    return 1;
}

/* The WB measurement option's raw row in the I.Q. table. */
const void *Focalized_xt20ImageQualityStockOptionIndex(unsigned int index, unsigned int *raw)
{
    unsigned int parent;
    if (xt20_live_fn || xt20_current_page != XT20_SETTING_WHITE_BALANCE + 1u ||
        index >= xt20_setting.count) return 0;
    const unsigned int key = xt20_setting.keys[index];
    if (key < XPP_WB_CUSTOM_FIRST || key >= XPP_WB_KELVIN) return 0;
    const struct menu_table *table = xt20_find_option_table(XT20_PROPERTY_WHITE_BALANCE, &parent);
    if (!table) return 0;
    for (unsigned int row = 0; row < XT20_MAX_CHOICES; ++row) {
        if (table->rows[row].key == XT20_ROW_END) break;
        if (table->rows[row].key != key) continue;
        if (raw) *raw = row;
        return table;
    }
    return 0;
}

int Focalized_xt20ImageQualityShiftOpen(void)
{
    if (!xt20_current_page || xt20_live_shift ||
        xt20_current_setting != XT20_SETTING_WHITE_BALANCE)
        return 0;
    /* The grid tunes the white balance the wheel focuses; every type keeps
     * its own shift, so the wheel's choice is not applied to open it. */
    xt20_live_shift_row = xt20_choice_index;
    xt20_live_read_shift(xt20_live_shift_row, xt20_live_opening);
    xt20_live_values[0] = xt20_live_opening[0];
    xt20_live_values[1] = xt20_live_opening[1];
    xt20_live_shift = 1;
    ++Focalized_xt20LiveProbe.shift_opens;
    xt20_live_publish();
    return 1;
}

int Focalized_xt20ImageQualityShiftActive(void) { return (int)xt20_live_shift; }

/* Move the cursor over the live image. The values are stored only when the
 * user accepts the grid. */
int Focalized_xt20ImageQualityShiftMove(int direction)
{
    const struct Focal_ShiftGrid grid = {
        .minimum = XT20_WB_TUNING_MIN, .maximum = XT20_WB_TUNING_MAX,
    };
    const unsigned int axis = direction == FOCAL_UP || direction == FOCAL_DOWN;
    int next[2] = {xt20_live_values[0], xt20_live_values[1]};
    if (!xt20_live_shift || !Focal_ShiftGrid_move(&grid, next, (unsigned int)direction))
        return 0;
    xt20_live_values[axis] = next[axis];
    ++Focalized_xt20LiveProbe.shift_moves;
    xt20_live_preview_shift(xt20_live_shift_row, xt20_live_values);
    xt20_live_publish();
    return 1;
}

/* BACK in the grid restores the values it opened with. */
int Focalized_xt20ImageQualityShiftClose(void)
{
    if (!xt20_live_shift) return 0;
    xt20_live_values[0] = xt20_live_opening[0];
    xt20_live_values[1] = xt20_live_opening[1];
    xt20_live_preview_shift(xt20_live_shift_row, xt20_live_values);
    xt20_live_shift = 0;
    Focalized_xt20KelvinResume();
    xt20_live_publish();
    return 1;
}

/* OK in the grid keeps its values and applies the picker's choice. */
int Focalized_xt20ImageQualityShiftApply(void)
{
    if (!xt20_live_shift) return 0;
    Focalized_xt20ImageQualityRestorePreview();
    if (!xt20_live_apply_axis(0u, xt20_live_shift_row, xt20_live_values[0]) ||
        !xt20_live_apply_axis(1u, xt20_live_shift_row, xt20_live_values[1]))
        return 0;
    if (Focalized_xt20ImageQualityActivate(0) <= 0) return 0;
    ++Focalized_xt20LiveProbe.shift_applies;
    return 1;
}

/* Apply the focused choice and return to I.Q. */
/* Set the film a filter row belongs to. Stock reads a film with filters back as
 * the filter it holds, never as the film's own key. */
static int xt20_apply_parent(const struct xt20_setting *setting, unsigned int parent_key)
{
    if (FM_XppFocal_menuApplyValue(setting->property, parent_key)) return 1;
    const unsigned int value = xpp_menu_effective_key(setting->property);
    for (unsigned int i = 0; i < setting->count; ++i)
        if (setting->parent_keys[i] == parent_key && setting->keys[i] == value) return 1;
    return 0;
}

static int xt20_apply_choice(unsigned int option)
{
    struct xt20_setting *setting = &xt20_setting;
    unsigned int key, property, parent_key;
    int allowed, dependency;
    if (!xt20_current_page || option >= setting->count) return 0;
    key = setting->keys[option];
    property = setting->apply_properties[option];
    parent_key = setting->parent_keys[option];
    allowed = setting->allowed[option] &&
        xt20_choice_allowed(setting, property, key, parent_key);
    dependency = setp_check_dependencies(3u, property, key);
    if (!dependency) dependency = setp_check_dependencies(2u, property, key);
    if (!dependency) dependency = setp_check_dependencies(1u, property, key);
    if (ui_mode != 3u || !allowed || !dependency) return 0;
    Focalized_xt20ImageQualityRestorePreview();
    if (parent_key && !xt20_apply_parent(setting, parent_key)) return 0;
    if (!FM_XppFocal_menuApplyValue(property, key)) return 0;
    if (xt20_kelvin_held) {
        if (property == XPP_SETP_WB && key == XPP_WB_KELVIN && !xt20_kelvin_store(xt20_kelvin_held))
            return 0;
        xt20_kelvin_drop();
    }
    /* A film replaces the LUT; the engine keeps its held LUT for the strip. */
    if (setting->property == XT20_PROPERTY_FILM_SIMULATION) {
        lut_engine_leave();
#ifdef XPP_PREPARED_LUT
        FM_LutEngine_previewStock(0);
#endif
    }
    (void)rec_setparam_publish();
    Focalized_xt20QualityProbe.last_applied = key;
    ++Focalized_xt20QualityProbe.apply_count;
    x70_menu_refresh_checkpoint();
    xt20_live_shift = 0;
    xt20_live_fn = 0;
    xt20_current_page = 0;
    Focalized_xt20QualityProbe.page = 0;
    FM_XppFocal_menuInvalidate();
    ++Focalized_xt20LiveProbe.applies;
    xt20_refresh_values();
    xt20_live_publish();
    return 1;
}

/* ---- The shared tree's live picker -------------------------------------
 *
 * The I.Q. tab's FILM SIMULATION and WHITE BALANCE rows are the shared menu
 * tree's live picker rows: the tree names the X70's MenuLivePicker for them
 * (FM_VIEW_MenuLivePicker in xt20_menu_tree.c) and the picker draws the wheel
 * over the live image. This body supplies its options, artwork, title, hints
 * and shift grid, and stages or applies a choice through the row's action,
 * exactly as the X70 body does. The picker opened by stock's own Fn selector
 * keeps drawing itself from xt20_root.c (Focalized_xt20ImageQualityFn).
 */
static unsigned int xt20_live_tree;
/* Picker texts the shared components resolve through the body (the X70's
 * text resources); the stock catalog supplies the titles. */
enum {
    XT20_LIVE_CAPTION_WB_SHIFT = 0x80000011u,
    XT20_LIVE_HINT_SET,
    XT20_LIVE_HINT_SHIFT,
    /* The grid's SET is the OK key's, the wheel's the LEFT control's. */
    XT20_LIVE_HINT_GRID_SET,
};

/* The live picker the row of setting `property` opens (XT20_SETTING_*), or
 * -1 for a row that opens none. */
int Focalized_xt20ImageQualitySetting(unsigned int property)
{
    if (property == XT20_PROPERTY_WHITE_BALANCE) return XT20_SETTING_WHITE_BALANCE;
    if (property == XT20_PROPERTY_FILM_SIMULATION) return XT20_SETTING_FILM_SIMULATION;
    return -1;
}

/* The text resources the shared live picker shows that no stock row names. */
const char *Focalized_xt20LiveCaption(unsigned int resource)
{
    const char *word = 0;
    return Focalized_xt20LiveHint(resource, 0, &word) ? word :
        resource == XT20_LIVE_CAPTION_WB_SHIFT ? "WB SHIFT" : 0;
}

/* The key control an inline footer hint draws, and the word after it. */
int Focalized_xt20LiveHint(unsigned int resource, unsigned int *key, const char **word)
{
    if (resource == XT20_LIVE_HINT_SET) {
        if (key) *key = XPP_FOCAL_LIVE_KEY_LEFT;
        if (word) *word = "SET";
        return 1;
    }
    if (resource == XT20_LIVE_HINT_GRID_SET) {
        if (key) *key = XPP_FOCAL_LIVE_KEY_CONFIRM;
        if (word) *word = "SET";
        return 1;
    }
    if (resource == XT20_LIVE_HINT_SHIFT) {
        if (key) *key = XPP_FOCAL_LIVE_KEY_CONFIRM;
        if (word) *word = "SHIFT";
        return 1;
    }
    if (resource == XPP_FOCAL_LIVE_HINT_LUT_INFO) {
        if (key) *key = XPP_FOCAL_LIVE_KEY_DISP;
        if (word) *word = "INFO/EDIT";
        return 1;
    }
    return 0;
}

/* 1 when tree row `row` opens Focal's live picker, with its setting index. */
int Focalized_xt20LivePickerRow(FM_MenuId row, unsigned int *setting)
{
    unsigned int tab, visible;
    int index;
    if (!FM_XppMenu_rowOf(row, &tab, &visible)) return 0;
    index = Focalized_xt20ImageQualitySetting(
        FM_XppFocal_menuVisibleRowProperty(tab, visible));
    if (index < 0) return 0;
    if (setting) *setting = (unsigned int)index;
    return 1;
}

/* The menu reader's live-row test: 1 when the row opens the picker. */
int Focalized_xt20LiveRow(FM_MenuId row)
{
    return Focalized_xt20LivePickerRow(row, 0);
}

int Focalized_xt20ImageQualityTreeActive(void)
{
    return (int)(xt20_current_page && xt20_live_tree);
}

static void xt20_live_option(FM_MenuId row, uint32_t key, struct Focal_PickerOption *out);
static void xt20_live_visual(FM_MenuId row, uint32_t key, struct Focal_PickerOption *out);
static int xt20_live_hands_off(FM_MenuId row, uint32_t key);
static int xt20_live_hand_off(FM_MenuId row, uint32_t key);
static void xt20_live_grid_read(int values[2]);
static int xt20_live_grid_apply(const int values[2]);
static void xt20_live_grid_format(const int values[2], struct Focal_Text *caption);

/* The grid tunes the white balance the wheel focuses; every type keeps its
 * own shift, so the wheel's choice is not applied to open it. */
static const struct Focal_ShiftGrid xt20_white_balance_shift = {
    .title_resource = XT20_LIVE_CAPTION_WB_SHIFT,
    .artwork = XPP_WB_SHIFT_MAP_ART,
    .set_hint = XT20_LIVE_HINT_GRID_SET,
    .minimum = XT20_WB_TUNING_MIN, .maximum = XT20_WB_TUNING_MAX,
    .axis_labels = {"R", "B"},
    .read = xt20_live_grid_read, .apply = xt20_live_grid_apply,
    .format = xt20_live_grid_format,
};

/* BACK restores the option it opened on, as stock's picker does. */
int Focalized_xt20ImageQualityOpenLut(unsigned int index)
{
    return xt20_is_lut(index) && Focalized_xt20LutOpen && Focalized_xt20LutOpen(XT20_LUT_KEY);
}

int Focalized_xt20ImageQualityLutEditor(void)
{
    return Focalized_xt20LutEditor ? Focalized_xt20LutEditor() : 0;
}

int Focalized_xt20ImageQualityFnLutKey(struct Focal_Event *event)
{
    return (&Focalized_xt20LutFnKey && Focalized_xt20LutFnKey) ? Focalized_xt20LutFnKey(event) : 0;
}

__attribute__((noinline)) void Focalized_xt20ImageQualityEndLutPreview(void)
{
    if (&Focalized_xt20LutCancelPage && Focalized_xt20LutCancelPage) Focalized_xt20LutCancelPage();
}

/* The half-press is about to close the picker: the LUT list keeps its focus. */
__attribute__((noinline)) void Focalized_xt20ImageQualityKeepLut(void)
{
    if (Focalized_xt20LutLevelOpen && Focalized_xt20LutLevelOpen() &&
        &Focalized_xt20LutKeepPage && Focalized_xt20LutKeepPage)
        Focalized_xt20LutKeepPage();
}

static struct Focalized_MenuLivePickerBody xt20_film_picker = {
    .option = xt20_live_option, .visual = xt20_live_visual,
    .open_editor = Focalized_xt20ImageQualityOpenLut, .editor = Focalized_xt20ImageQualityLutEditor,
};

/* The white balance picker adds the shift grid and its two hints;
 * CUSTOM 1-3 hand off to stock for measurement. */
static struct Focalized_MenuLivePickerBody xt20_white_balance_picker = {
    .variants = &Focalized_autoWb,
    .option = xt20_live_option, .visual = xt20_live_visual,
    .hints = {XT20_LIVE_HINT_SET, XT20_LIVE_HINT_SHIFT},
    .shift = &xt20_white_balance_shift,
    .hands_off = xt20_live_hands_off, .hand_off = xt20_live_hand_off,
    .open_editor = Focalized_xt20KelvinOpen, .editor = Focalized_xt20KelvinEditor,
    .editor_opens_shift = Focalized_xt20KelvinOpensShift, .editor_resume = Focalized_xt20KelvinResume,
};

/* The row's picker body, which carries the stock row's title when it opens. */
static struct Focalized_MenuLivePickerBody *xt20_live_body(unsigned int setting)
{
    return setting == XT20_SETTING_WHITE_BALANCE ? &xt20_white_balance_picker :
        &xt20_film_picker;
}

const struct Focalized_MenuLivePickerBody *Focalized_menuLivePicker(FM_MenuId row)
{
    const struct Focalized_MenuLivePickerBody *own = FM_XppFocal_aspectPicker(row);
    if (!own) own = FM_XppFocal_effectPicker(row);
    if (own) return own;
    unsigned int setting, tab, visible;
    if (!Focalized_xt20LivePickerRow(row, &setting)) return 0;
    if (Focalized_xt20ImageQualityTreeActive()) return xt20_live_body(setting);
    /* A rejected picker has no options to draw. Walk stock to the same
     * row while the stack closes its unrendered value page. */
    if (FM_XppMenu_rowOf(row, &tab, &visible)) FM_XppMenu_activate(tab, visible);
    return 0;
}

/* Open the row's picker (the body's list model) for the shared picker. */
int Focalized_xt20LiveOpen(FM_MenuId row, unsigned int *current)
{
    struct Focalized_MenuLivePickerBody *body;
    unsigned int setting;
    if (!Focalized_xt20LivePickerRow(row, &setting)) return 0;
    body = xt20_live_body(setting);
    if (xt20_live_tree && xt20_current_page) {
        /* The row's action reads its options on every draw. */
        if (current) *current = xt20_committed_index;
        return 1;
    }
    if (Focalized_xt20ImageQualityActivate(setting) <= 0) return 0;
    xt20_live_tree = 1;
    body->title = xt20_setting.parent_resource;
    if (current) *current = xt20_committed_index;
    return 1;
}

/* The picker left: put the opening value back and end the page. */
void Focalized_xt20LiveClose(void)
{
    if (!xt20_live_tree) return;
    xt20_live_tree = 0;
    (void)Focalized_xt20ImageQualityBack();
    FM_XppFocal_menuInvalidate();
}

unsigned int Focalized_xt20LiveCount(void)
{
    return xt20_current_page ? xt20_setting.count : 0u;
}

unsigned int Focalized_xt20LiveKey(unsigned int option)
{
    return option;
}

/* The option in the shared action's row shape. */
int Focalized_xt20LiveOptionRow(unsigned int option, struct Focal_Row *out)
{
    struct Focal_PickerOption value;
    if (!out || !Focalized_xt20ImageQualityOption(option, &value)) return 0;
    memset(out, 0, sizeof *out);
    out->label = value.name;
    out->icon_vector = value.artwork;
    if (value.text_chip) out->icon_glyph = FM_XppFocal_captionGlyph(value.name.utf8);
    out->disabled = !Focalized_xt20ImageQualityAllowed(option);
    return 1;
}

/* Show the focused option on the live image, or give the opening value back
 * for FM_ACTION_NONE. */
int Focalized_xt20LivePreview(unsigned int key)
{
    if (key == FM_ACTION_NONE) {
        lut_engine_preview_end();
        Focalized_xt20ImageQualityRestorePreview();
#ifdef XPP_PREPARED_LUT
        FM_LutEngine_previewStock(0);
#endif
        xt20_live_publish();
        return 1;
    }
    if (!xt20_current_page || key >= xt20_setting.count) return 0;
    if (xt20_setting.keys[key] == XT20_LUT_KEY) {
        /* The LUT option stages no stock value: its preview is the engine's
         * held LUT, and the page keeps the focused option. While the level is
         * open it owns the preview: the wheel keeps asking for its option. */
        if (Focalized_xt20LutLevelOpen && Focalized_xt20LutLevelOpen()) return 1;
        Focalized_xt20ImageQualityRestorePreview();
#ifdef XPP_PREPARED_LUT
        FM_LutEngine_previewStock(0);
#endif
        xt20_choice_index = key;
        xt20_show_choice();
        xt20_live_publish();
        if (Focalized_xt20LutChoicePreview) Focalized_xt20LutChoicePreview();
        return 1;
    }
    if (xt20_setting.property == XT20_PROPERTY_FILM_SIMULATION) {
        lut_engine_preview_end();
#ifdef XPP_PREPARED_LUT
        FM_LutEngine_previewStock(1);
#endif
    }
    if (key == xt20_choice_index) return 1;
    return Focalized_xt20ImageQualityFocus(key) ? 1 : 0;
}

/* Apply the option the picker accepted; a shift grid keeps its axes with it. */
int Focalized_xt20LiveApply(unsigned int key)
{
    const unsigned int page = xt20_current_page;
    if (!page || key >= xt20_setting.count) return 0;
    if (xt20_live_shift) {
        if (!Focalized_xt20ImageQualityShiftApply()) return 0;
    } else if (!xt20_apply_choice(key)) {
        return 0;
    }
    /* The picker's own frame is still drawn until its page pops: keep its
     * options readable, as the choice is already applied. */
    xt20_current_page = page;
    xt20_live_publish();
    return 1;
}

/* The option in the shared wheel's shape; an option with a screen stock draws
 * hands that screen the choice on OK instead of opening the shift grid. */
static void xt20_live_option(FM_MenuId row, uint32_t key, struct Focal_PickerOption *out)
{
    (void)row;
    if (!Focalized_xt20ImageQualityOption(key, out)) return;
    if (out->opens && Focalized_xt20ImageQualityStockOptionIndex(key, 0))
        out->opens = 0;
}

static void xt20_live_visual(FM_MenuId row, uint32_t key, struct Focal_PickerOption *out)
{
    (void)row;
    /* The wheel is drawn again: a grid the picker left (BACK) is closed, and
     * its values are the option's own again. */
    if (xt20_live_shift) {
        xt20_live_shift = 0;
        xt20_live_values[0] = xt20_live_opening[0];
        xt20_live_values[1] = xt20_live_opening[1];
        xt20_live_publish();
    }
    Focalized_xt20ImageQualityArtwork(key, out);
}

/* CUSTOM 1-3 use stock's shutter-based measurement. */
static int xt20_live_hands_off(FM_MenuId row, uint32_t key)
{
    (void)row;
    return Focalized_xt20ImageQualityStockOptionIndex(key, 0) != 0;
}

static int xt20_live_hand_off(FM_MenuId row, uint32_t key)
{
    (void)row;
    return FM_XppFocal_liveHandOff(key);
}

/* The grid is drawn on the option the wheel focused: the picker reads the
 * grid's values as it opens it, which is where this page latches that
 * option. Every type keeps its own shift, so the wheel's choice is not
 * applied to open the grid. */
static void xt20_live_grid_read(int values[2])
{
    if (!xt20_live_shift) {
        xt20_live_shift = 1;
        xt20_live_shift_row = xt20_choice_index;
        xt20_live_read_shift(xt20_live_shift_row, xt20_live_opening);
        xt20_live_values[0] = xt20_live_opening[0];
        xt20_live_values[1] = xt20_live_opening[1];
        ++Focalized_xt20LiveProbe.shift_opens;
        xt20_live_publish();
    }
    values[0] = xt20_live_values[0];
    values[1] = xt20_live_values[1];
}

/* The live image follows the grid's values. They are stored when OK applies
 * them with the choice, as stock's own tuning screen does. */
static int xt20_live_grid_apply(const int values[2])
{
    if (values[0] != xt20_live_values[0] || values[1] != xt20_live_values[1])
        ++Focalized_xt20LiveProbe.shift_moves;
    xt20_live_values[0] = values[0];
    xt20_live_values[1] = values[1];
    xt20_live_preview_shift(xt20_live_shift_row, values);
    xt20_live_publish();
    return 1;
}

static void xt20_live_grid_format(const int values[2], struct Focal_Text *caption)
{
    if (!caption) return;
    xt20_live_axes(values, caption->utf8, sizeof caption->utf8);
}

int Focalized_xt20ImageQualityActivate(unsigned int root_focus)
{
    if (xt20_current_page == 0) {
        xt20_current_setting = root_focus < XT20_SETTING_COUNT ? root_focus : 0;
        /* Validate only the requested picker against the current stock rows. */
        Focalized_xt20QualityProbe.error = 0;
        if (!xt20_setting_prepare(xt20_current_setting, xt20_properties[xt20_current_setting]))
            return -1;
        xt20_committed_index = xt20_effective_choice(&xt20_setting);
        xt20_choice_index = xt20_committed_index;
        xt20_opening_record_mode = input_record_mode;
        if (xt20_choice_index >= xt20_setting.count ||
            !xt20_setting.allowed[xt20_choice_index]) {
            for (xt20_choice_index = 0;
                 xt20_choice_index < xt20_setting.count;
                 ++xt20_choice_index)
                if (xt20_setting.allowed[xt20_choice_index]) break;
        }
        if (xt20_choice_index >= xt20_setting.count) return -1;
        xt20_live_shift = 0;
        xt20_current_page = xt20_current_setting + 1u;
        xt20_show_choice();
        xt20_live_publish();
        return 1;
    }
    return xt20_apply_choice(xt20_choice_index);
}

int Focalized_xt20ImageQualityBack(void)
{
    Focalized_xt20ImageQualityEndLutPreview();
    xt20_kelvin_drop();
    if (xt20_native_fn.table) {
        memset(&xt20_native_fn, 0, sizeof xt20_native_fn);
        xt20_live_publish();
        return 1;
    }
    if (xt20_current_page == 0) return 0;
    Focalized_xt20ImageQualityRestorePreview();
    xt20_live_shift = 0;
    xt20_live_fn = 0;
    xt20_live_tree = 0;
    xt20_current_page = 0;
    Focalized_xt20QualityProbe.page = 0;
    xt20_live_publish();
    return 1;
}

/* Stock's standalone Fn selector. The Fn
 * dispatch opens the setting's standalone table when a function button is
 * assigned to it; the I.Q. and Q menus' tables for the same settings are
 * children of their tab's table, and only the Fn dispatch opens a table by
 * its own id, which stock then reports as the menu key. */
int Focalized_xt20ImageQualityFnSelector(const void *address, unsigned int key)
{
    const struct menu_table *table = address;
    unsigned int index;
    if (!table || !table->rows || !table->resources || table->id != key ||
        (table->parent && key != XT20_AF_C_CUSTOM_SETTINGS_TABLE))
        return 0;
    /* lib/menu's generated mod chooser also uses table/key 8. */
    if (key == XT20_FN_IMAGE_SIZE_TABLE && table->property != XT20_FN_IMAGE_SIZE_PROPERTY)
        return 0;
    if (xt20_fn_source(key)) return XT20_FN_NATIVE_PICKER;
    for (index = 0; index < XT20_SETTING_COUNT; ++index) {
        unsigned int parent_row;
        if (table->property != xt20_properties[index]) continue;
        if (table == (const struct menu_table *)
                xt20_find_option_table(xt20_properties[index], &parent_row))
            return 0;
        return (int)index + 1;
    }
    return 0;
}

/* This picker was opened by stock's Fn selector: leaving it leaves that
 * selector too (the root takes the keys and closes both). */
int Focalized_xt20ImageQualityFn(void) { return (int)xt20_live_fn; }

/* Stock moves and applies the mirrored selectors. Publish their display
 * position only when stock enters, moves within, or leaves the wheel. */
int Focalized_xt20NativeFnSync(void)
{
    struct Focalized_XT20LiveProbe *probe = &Focalized_xt20LiveProbe;
    if (!xt20_native_fn.table) return 0;
    if (!xt20_native_fn_visible()) {
        const struct menu_table *table = xpp_menu_current_table();
        /* The ISO AUTO section and its value lists have stock parent links.
         * If stock changes routes, release the live picker altogether. */
        if (table) {
            const struct menu_table *parent = (const struct menu_table *)table->parent;
            if (parent != xt20_native_fn.table &&
                (!parent || (const struct menu_table *)parent->parent != xt20_native_fn.table))
                return -1;
        }
        if (!probe->page) return 0;
        xt20_live_publish();
        return 1;
    }
    unsigned int index = Focalized_xt20ImageQualityIndex();
    unsigned int count = Focalized_xt20ImageQualityCount();
    if (index >= count ||
        (probe->page && probe->index == index && probe->count == count)) return 0;
    struct Focal_PickerOption option;
    (void)Focalized_xt20ImageQualityOption(index, &option);
    const struct menu_resource *record = xt20_fn_record(index);
    xt20_native_fn.section_title = record && option.opens ?
        record->words[XT20_VALUE_CAPTION_WORD] : 0;
    probe->page = XT20_FN_NATIVE_PICKER;
    probe->setting = xt20_native_fn.table->id;
    probe->index = index;
    probe->count = count;
    probe->current = xt20_committed_index;
    probe->artwork = option.artwork;
    probe->opens = option.opens;
    (void)Focalized_xt20ImageQualityTitle(probe->title, sizeof probe->title);
    memcpy(probe->name, option.name.utf8, sizeof probe->name);
    memcpy(probe->description, option.description.utf8, sizeof probe->description);
    return 1;
}

int Focalized_xt20NativeFnLutFocus(unsigned int index)
{
    if (!xt20_native_fn_visible() || !Focalized_xt20NativeFilmFn()) return 0;
    const int lut = index == xpp_menu_current_visible_row_count();
    if (lut != xt20_native_fn.lut_focused) {
        xt20_native_fn.lut_focused = (unsigned char)lut;
#ifdef XPP_PREPARED_LUT
        FM_LutEngine_previewStock(!lut);
#endif
        if (lut) {
            if (Focalized_xt20LutChoicePreview) Focalized_xt20LutChoicePreview();
        } else
            lut_engine_preview_end();
        FM_FocalHost_redraw();
    }
    return lut;
}

int Focalized_xt20MenuPickerOpen(const void *address, unsigned int key)
{
    const struct menu_table *table = address;
    if (xt20_native_fn.table || key != XT20_CUSTOM_PICKER_TABLE || !table ||
        table->id != key || !table->parent || xpp_menu_current_table() != address)
        return 0;
    unsigned int index = xpp_menu_current_visible_cursor();
    unsigned int rows = xpp_menu_current_raw_row_count();
    if (index >= xpp_menu_current_visible_row_count() || rows != XT20_CUSTOM_SLOT_COUNT)
        return 0;
    for (unsigned int raw = 0; raw < rows; ++raw)
        xt20_native_fn.custom_artwork[raw] = xt20_custom_picker_artwork(table->property,
                                                                      table->rows[raw].key);
    xt20_native_fn.table = table;
    xt20_native_fn.text_chips = 0;
    xt20_committed_index = index;
    (void)Focalized_xt20NativeFnSync();
    return 1;
}

int Focalized_xt20ImageQualityFnOpen(const void *address, unsigned int selector)
{
    if (selector == XT20_FN_NATIVE_PICKER) {
        const struct menu_table *table = address;
        const struct xt20_fn_source *source = xt20_fn_source(table->id);
        unsigned int index = xpp_menu_current_visible_cursor();
        char title[FOCAL_TEXT_BYTES];
        if (!source || xpp_menu_current_table() != address ||
            index >= xpp_menu_current_visible_row_count() ||
            !FM_XppFocal_valueText(table->resources[0].words[XT20_FN_TITLE_WORD],
                                     title, sizeof title)) return 0;
        xt20_native_fn.table = table;
        xt20_native_fn.text_chips = source->text_chips;
        if (table->id == XT20_FN_FILM_SIMULATION_TABLE && lut_engine_active()) {
            index = xpp_menu_current_visible_row_count();
            xt20_native_fn.lut_focused = 1;
        }
        xt20_committed_index = index;
        (void)Focalized_xt20NativeFnSync();
        return 1;
    }
    int result = Focalized_xt20ImageQualityActivate(selector - 1u);
    if (result > 0) xt20_live_fn = 1;
    return result;
}

void Focalized_xt20ImageQualityReset(void)
{
    xt20_kelvin_table = 0;
    memset(&xt20_native_fn, 0, sizeof xt20_native_fn);
    xt20_current_page = 0;
    xt20_current_setting = 0;
    xt20_live_shift = 0;
    xt20_live_fn = 0;
    xt20_live_tree = 0;
    xt20_live_values[0] = xt20_live_values[1] = 0;
    xt20_live_opening[0] = xt20_live_opening[1] = 0;
    Focalized_xt20QualityProbe.page = 0;
    Focalized_xt20QualityProbe.setting = 0;
    xt20_refresh_values();
    xt20_live_publish();
}

void Focalized_xt20ImageQualityMove(int direction)
{
    struct xt20_setting *setting;
    unsigned int next, checked;
    if (xt20_current_page == 0 || !direction) return;
    setting = &xt20_setting;
    next = xt20_choice_index;
    for (checked = 0; checked < setting->count; ++checked) {
        next = direction < 0 ? (next + setting->count - 1u) % setting->count :
                               (next + 1u) % setting->count;
        if (setting->allowed[next]) break;
    }
    (void)Focalized_xt20ImageQualityFocus(next);
}
