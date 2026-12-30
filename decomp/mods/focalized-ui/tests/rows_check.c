/* Policy regressions: parent operations, profile occurrences and raw options. */
#include "rows_x70_110.h"
#include "direct_actions.h"
#include "stock_screen_facts.h"
#include "target_facts.generated.h"
#include "focal_editor.h"
#include "menu_live_picker.h"
#include "live_slider.h"
#include "frames.h"
#include "x70_menu_types.h"
#include "x70_menu_rows.h"
#include "api.h"
#include "drivers/display/avout_service.h"
#include "utest.h"

/* The policy table references these providers without executing their UI. */
const struct Focal_Editor Focalized_Editor_dateTime_x70_110 = {0};
const struct Focal_Editor Focalized_timeDifferenceEditor_x70_110 = {0};
const struct Focalized_MenuLivePickerBody Focalized_filmPicker_x70_110 = {0};
const struct Focalized_MenuLivePickerBody Focalized_whiteBalancePicker_x70_110 = {0};
const struct Focalized_LiveSlider Focalized_brightnessSlider_x70_110 = {0};
const struct Focalized_LiveSlider Focalized_colorSlider_x70_110 = {0};
const struct Focalized_Frames Focalized_eraseFrame_x70_110 = {0};
const struct Focalized_Frames Focalized_eraseSelectedFrames_x70_110 = {0};
const struct Focalized_Frames Focalized_protectFrame_x70_110 = {0};
struct x70_menu_node ui_setup_menu_node;
static struct x70_menu_node interval_depth_one;
static struct x70_menu_node interval_page;
static struct x70_menu_child interval_times_options[] = {
    {1, 0}, {999, 0}, {0xffff, 0}, {X70_MENU_CHILD_END_KEY, 0},
};
static struct x70_menu_node interval_times_node = {
    .id_8 = FOCALIZED_SETP_INTERVAL_TIMES, .children_18 = interval_times_options,
};
static struct x70_menu_child interval_depth_one_children[] = {
    {0, &interval_times_node}, {X70_MENU_CHILD_END_KEY, 0},
};
static struct x70_menu_child interval_page_children[] = {
    {0, &interval_depth_one}, {X70_MENU_CHILD_END_KEY, 0},
};
static struct x70_menu_child shooting_children[] = {
    {0x8e, &interval_page}, {X70_MENU_CHILD_END_KEY, 0},
};
static struct x70_menu_node interval_depth_one = {.children_18 = interval_depth_one_children};
static struct x70_menu_node interval_page = {.children_18 = interval_page_children};
struct x70_menu_node ui_shooting_menu_node = {.children_18 = shooting_children};
const unsigned int ui_qfn_fn_buttons_node[] = {0};

static unsigned int interval_settings[FOCALIZED_INTERVAL_FIELDS];
static unsigned int interval_applied_setting;
static unsigned int interval_applied_value;
static int infinity_hidden;

int ui_setting_get_current_profile_value_forward(int setting, int profile)
{
    (void)profile;
    for (unsigned int field = 0; field < FOCALIZED_INTERVAL_FIELDS; ++field)
        if (setting == Focalized_intervalSettings_x70_110[field])
            return (int)interval_settings[field];
    return 0;
}

/* instax PRINTER CONNECTION SETTING's digit settings, by setting. */
static unsigned int digit_settings[0x400];
static unsigned int applied_count;
/* The SSID and password texts as stock stores them: a digit writes its own
 * place, and a place never written ends the text. */
static char instax_ssid[9], instax_password[5];

unsigned int ui_setting_current_value(unsigned int setting)
{
    return setting < 0x400u ? digit_settings[setting] : 0;
}

void ui_apply_setting(unsigned int setting, unsigned int value)
{
    interval_applied_setting = setting;
    interval_applied_value = value;
    ++applied_count;
    if (setting < 0x400u) digit_settings[setting] = value;
    if (setting >= FOCALIZED_SETP_INSTAX_SSID_DIGIT8 && setting <= FOCALIZED_SETP_INSTAX_SSID_DIGIT1)
        instax_ssid[setting - FOCALIZED_SETP_INSTAX_SSID_DIGIT8] = (char)('0' + value);
    if (setting >= FOCALIZED_SETP_INSTAX_PASSWORD_DIGIT4 && setting <= FOCALIZED_SETP_INSTAX_PASSWORD_DIGIT1)
        instax_password[setting - FOCALIZED_SETP_INSTAX_PASSWORD_DIGIT4] = (char)('0' + value);
}

void ui_backup_get_setting_text_forward(unsigned int setting, char *text, unsigned int bytes, int profile)
{
    const char *stored = setting == FOCALIZED_SETP_INSTAX_SSID ? instax_ssid : instax_password;
    (void)profile;
    for (unsigned int at = 0; at < bytes; ++at) {
        text[at] = stored[at];
        if (!stored[at]) break;
    }
}

int x70_menu_node_option_shown(const struct x70_menu_node *node, unsigned int key)
{
    for (unsigned int index = 0; node && node->children_18 && index < 1000u; ++index) {
        const struct x70_menu_child *child = &node->children_18[index];
        if (!child->node && child->key == X70_MENU_CHILD_END_KEY) break;
        if ((unsigned int)child->key == key)
            return key == 0xffffu && infinity_hidden ? -1 : (int)index;
    }
    return -1;
}

unsigned int x70_menu_node_option_count(const struct x70_menu_node *node)
{
    unsigned int count = 0;
    for (unsigned int index = 0; node && node->children_18 && index < 1000u; ++index) {
        const struct x70_menu_child *child = &node->children_18[index];
        if (!child->node && child->key == X70_MENU_CHILD_END_KEY) break;
        if (!(child->key == 0xffff && infinity_hidden)) ++count;
    }
    return count;
}

unsigned int x70_menu_node_option_key(const struct x70_menu_node *node, unsigned int wanted)
{
    unsigned int shown = 0;
    for (unsigned int index = 0; node && node->children_18 && index < 1000u; ++index) {
        const struct x70_menu_child *child = &node->children_18[index];
        if (!child->node && child->key == X70_MENU_CHILD_END_KEY) break;
        if (child->key == 0xffff && infinity_hidden) continue;
        if (shown++ == wanted) return (unsigned int)child->key;
    }
    return 0xffffffffu;
}

void Focalized_menuCancelRecord_x70_110(void) {}
int Focalized_directIntervalStart(void) { return FOCALIZED_DIRECT_DONE; }
int avout_read_calendar(const struct avout_calendar_output *parameters)
{
    (void)parameters;
    return 0;
}

/* Include the X70 editor implementation so these tests exercise its actual
 * read, range, format, validation and apply callbacks. */
#include "../editor_interval_x70_110.c"
#include "../editor_instax_x70_110.c"

int Focalized_directRedEyeDetectable(void) { return 1; }

UTEST(rows, erase_and_protect_frames_open_gl_frame_screens)
{
    struct x70_menu_node erase = {.id_8 = FOCALIZED_SETP_PLAY_ERASE};
    struct x70_menu_node protect = {.id_8 = FOCALIZED_SETP_PLAY_PROTECT};
    const struct Focalized_RowDeclaration *back = Focalized_RowDeclaration_x70_110(&erase, 0, 0);
    const struct Focalized_RowDeclaration *frame = Focalized_RowDeclaration_x70_110(&erase, 0, 1);
    const struct Focalized_RowDeclaration *selected = Focalized_RowDeclaration_x70_110(&erase, 0, 2);
    const struct Focalized_RowDeclaration *protect_frame = Focalized_RowDeclaration_x70_110(&protect, 0, 0);
    ASSERT_TRUE(frame && selected && protect_frame);
    EXPECT_TRUE(back == 0);
    EXPECT_TRUE(frame->frames == &Focalized_eraseFrame_x70_110);
    EXPECT_TRUE(selected->frames == &Focalized_eraseSelectedFrames_x70_110);
    EXPECT_TRUE(protect_frame->frames == &Focalized_protectFrame_x70_110);
    EXPECT_EQ(frame->flags | selected->flags | protect_frame->flags, 0u);
}

UTEST(rows, raw_conversion_uses_target_route)
{
    struct x70_menu_node playback = {0};
    struct x70_menu_node raw = {.id_8 = FOCALIZED_SETP_PLAY_RAWDEVELOP};
    const struct Focalized_RowDeclaration *row =
        Focalized_RowDeclaration_x70_110(&playback, &raw, 0xac);
#ifdef FOCALIZED_RAW_SETTINGS_SCENE
    /* The Focal Film Editor owns this scene when its controller is linked. */
    EXPECT_TRUE(!row || row->behavior != FOCALIZED_ROW_STOCK_FLOW);
#else
    ASSERT_TRUE(row);
    EXPECT_EQ(row->behavior, FOCALIZED_ROW_STOCK_FLOW);
#endif
}

UTEST(rows, erase_and_protect_all_declare_confirmations)
{
    struct x70_menu_node erase = {.id_8 = FOCALIZED_SETP_PLAY_ERASE};
    struct x70_menu_node protect = {.id_8 = FOCALIZED_SETP_PLAY_PROTECT};
    const struct Focalized_RowDeclaration *all = Focalized_RowDeclaration_x70_110(&erase, 0, 3);
    const struct Focalized_RowDeclaration *frame = Focalized_RowDeclaration_x70_110(&protect, 0, 0);
    const struct Focalized_RowDeclaration *set = Focalized_RowDeclaration_x70_110(&protect, 0, 1);
    const struct Focalized_RowDeclaration *reset = Focalized_RowDeclaration_x70_110(&protect, 0, 2);
    ASSERT_TRUE(all && frame && set && reset);
    EXPECT_EQ(all->direct_confirmation, 0);
    EXPECT_EQ(all->behavior, FOCALIZED_ROW_STOCK_FLOW);
    EXPECT_EQ(set->direct_confirmation, FOCALIZED_DIRECT_PROTECT_ALL + 1);
    EXPECT_EQ(reset->direct_confirmation, FOCALIZED_DIRECT_UNPROTECT_ALL + 1);
    EXPECT_TRUE(frame->frames != 0);
}

UTEST(rows, dialog_variants_have_their_native_content)
{
    const struct Focalized_RowDialog *protect = Focalized_RowDialog_x70_110(FOCALIZED_DIRECT_PROTECT_ALL);
    const struct Focalized_RowDialog *red_eye = Focalized_RowDialog_x70_110(FOCALIZED_DIRECT_RED_EYE);
    ASSERT_TRUE(protect && red_eye);
    EXPECT_NE(protect->first, protect->second);
    EXPECT_EQ(protect->accept, red_eye->accept);
    EXPECT_TRUE(red_eye->alternate != 0);
}

UTEST(rows, named_confirmations_are_declared)
{
    struct x70_menu_node format = {.id_8 = FOCALIZED_SETP_FORMAT};
    struct x70_menu_node reset = {.id_8 = FOCALIZED_SETP_WILESS_COM_INIT};
    const struct Focalized_RowDeclaration *a = Focalized_RowDeclaration_x70_110(0, &format, 0);
    const struct Focalized_RowDeclaration *b = Focalized_RowDeclaration_x70_110(0, &reset, 1);
    ASSERT_TRUE(a && b);
    EXPECT_EQ(a->direct_confirmation, FOCALIZED_DIRECT_FORMAT + 1);
    EXPECT_EQ(b->direct_confirmation, FOCALIZED_DIRECT_RESET_WIRELESS + 1);
    EXPECT_EQ(a->direct_opening, FOCALIZED_DIRECT_OPENING_NONE);
}

UTEST(rows, focus_area_opens_by_request_after_gl_closes)
{
    struct x70_menu_node autofocus = {.id_8 = FOCALIZED_SETP_REC_AUTO_FOCUS};
    const struct Focalized_RowDeclaration *focus = Focalized_RowDeclaration_x70_110(&autofocus, 0, 0);
    ASSERT_TRUE(focus);
    EXPECT_EQ(focus->behavior, FOCALIZED_ROW_PLAIN);
    EXPECT_EQ(focus->direct_opening, FOCALIZED_DIRECT_OPENING_FOCUS_AREA);
}

UTEST(rows, raw_iterator_preserves_zero_and_hidden_choice_records)
{
    struct x70_menu_node child = {0};
    struct x70_menu_child children[] = {{0, 0}, {7, &child}, {X70_MENU_CHILD_END_KEY, 0}};
    struct x70_menu_record records[] = {{{42}}, {{84}}, {{0}}};
    struct x70_menu_node node = {.children_18 = children, .records_1c = records};
    const struct x70_menu_child *entry;
    const struct x70_menu_record *record;
    unsigned int raw = 0;
    ASSERT_TRUE(x70_menu_child_next(&node, &raw, &entry, &record));
    EXPECT_EQ(entry->key, 0);
    EXPECT_EQ(record->word[0], 42);
    ASSERT_TRUE(x70_menu_child_next(&node, &raw, &entry, &record));
    EXPECT_TRUE(entry->node == &child);
    EXPECT_EQ(record->word[0], 84);
    EXPECT_FALSE(x70_menu_child_next(&node, &raw, &entry, &record));
    EXPECT_EQ(raw, 2);
}

UTEST(rows, interval_count_infinity_tracks_native_option_and_editor_values)
{
    int values[FOCAL_EDITOR_FIELDS] = {0, 0, 1, 999};
    int minimum, maximum;
    char formatted[4];

    infinity_hidden = 0;
    interval_settings[FOCALIZED_INTERVAL_SECONDS] = 1;
    interval_settings[FOCALIZED_INTERVAL_TIMES] = 999;
    EXPECT_TRUE(Focalized_intervalTimesInfinityShown_x70_110());
    EXPECT_EQ(Focalized_intervalTimesMaximum_x70_110(), 1000);
    EXPECT_EQ(Focalized_intervalTimesRead_x70_110(0xffffu), 1000);
    EXPECT_EQ(Focalized_intervalTimesApply_x70_110(1000), 0xffffu);
    read_interval(values);
    EXPECT_EQ(values[FOCALIZED_INTERVAL_TIMES], 999);
    interval_range(FOCALIZED_INTERVAL_TIMES, values, &minimum, &maximum);
    EXPECT_EQ(minimum, 1);
    EXPECT_EQ(maximum, 1000); /* ListEditor wraps this field 999 -> 1000 -> 1. */
    values[FOCALIZED_INTERVAL_TIMES] = 1000;
    EXPECT_TRUE(valid(values, 4));
    interval_format(FOCALIZED_INTERVAL_TIMES, 1000, formatted, sizeof formatted);
    EXPECT_EQ(formatted[0], '\0');
    EXPECT_EQ(Focalized_intervalEditor_x70_110.value_vector(
        FOCALIZED_INTERVAL_TIMES, 1000), X70_ICON_INFINITY);
    EXPECT_EQ(Focalized_intervalEditor_x70_110.value_vector(
        FOCALIZED_INTERVAL_TIMES, 999), 0u);
    EXPECT_EQ(Focalized_intervalEditor_x70_110.value_vector(
        FOCALIZED_INTERVAL_SECONDS, 1000), 0u);
    interval_applied_setting = 0;
    interval_applied_value = 0;
    apply_interval(values);
    EXPECT_EQ(interval_applied_setting, Focalized_intervalSettings_x70_110[FOCALIZED_INTERVAL_TIMES]);
    EXPECT_EQ(interval_applied_value, 0xffffu);

    infinity_hidden = 1;
    EXPECT_FALSE(Focalized_intervalTimesInfinityShown_x70_110());
    EXPECT_EQ(Focalized_intervalTimesMaximum_x70_110(), 999);
    EXPECT_EQ(Focalized_intervalTimesRead_x70_110(0xffffu), 999);
    EXPECT_EQ(Focalized_intervalTimesApply_x70_110(1000), 999u);
    interval_settings[FOCALIZED_INTERVAL_TIMES] = 0xffffu;
    read_interval(values);
    EXPECT_EQ(values[FOCALIZED_INTERVAL_TIMES], 999);
    interval_range(FOCALIZED_INTERVAL_TIMES, values, &minimum, &maximum);
    EXPECT_EQ(minimum, 1);
    EXPECT_EQ(maximum, 999);
    interval_times_options[2].key = X70_MENU_CHILD_END_KEY;
    EXPECT_FALSE(Focalized_intervalTimesInfinityShown_x70_110());
    EXPECT_EQ(Focalized_intervalTimesRead_x70_110(0xffffu), 999);
    values[FOCALIZED_INTERVAL_TIMES] = 1000;
    EXPECT_FALSE(valid(values, 4));
    interval_applied_setting = 0;
    interval_applied_value = 0;
    apply_interval(values);
    EXPECT_EQ(interval_applied_setting, 0u);
}
UTEST(rows, printer_connection_edits_its_ssid_then_password_digits)
{
    struct x70_menu_node page = {.id_8 = FOCALIZED_SETP_INSTAX_SSID};
    const struct Focalized_RowDeclaration *row = Focalized_RowDeclaration_x70_110(0, &page, 0);
    int values[FOCAL_EDITOR_FIELDS] = {0};
    char text[2];
    ASSERT_TRUE(row && row->editor == &Focalized_instaxEditor_x70_110);
    ASSERT_TRUE(Focalized_instaxEditor_x70_110.next != 0);
    EXPECT_EQ(Focalized_instaxEditor_x70_110.field_count, 8u);
    EXPECT_EQ(Focalized_instaxEditor_x70_110.next->field_count, 4u);
    EXPECT_TRUE(Focalized_instaxEditor_x70_110.next->next == 0);

    /* Never set up: stock's own 00000000 and 1111, each written in full, a 0 included. */
    Focalized_instaxEditor_x70_110.read(values);
    for (unsigned int field = 0; field < 8; ++field) EXPECT_EQ(values[field], 0);
    values[7] = 5;
    Focalized_instaxEditor_x70_110.apply(values);
    EXPECT_STREQ(instax_ssid, "00000005");
    Focalized_instaxEditor_x70_110.next->read(values);
    for (unsigned int field = 0; field < 4; ++field) EXPECT_EQ(values[field], 1);
    values[1] = 0;
    Focalized_instaxEditor_x70_110.next->apply(values);
    EXPECT_STREQ(instax_password, "1011");

    /* The SSID's first field is stock's DIGIT8. */
    digit_settings[FOCALIZED_SETP_INSTAX_SSID_DIGIT8] = 4;
    digit_settings[FOCALIZED_SETP_INSTAX_SSID_DIGIT1] = 7;
    Focalized_instaxEditor_x70_110.read(values);
    EXPECT_EQ(values[0], 4);
    EXPECT_EQ(values[7], 7);
    Focalized_instaxEditor_x70_110.format(0, values[0], text, sizeof text);
    EXPECT_EQ(text[0], '4');

    /* Accepting unchanged digits writes nothing; a changed one writes itself. */
    applied_count = 0;
    Focalized_instaxEditor_x70_110.apply(values);
    EXPECT_EQ(applied_count, 0u);
    values[1] = 9;
    Focalized_instaxEditor_x70_110.apply(values);
    EXPECT_EQ(applied_count, 1u);
    EXPECT_EQ(interval_applied_setting, FOCALIZED_SETP_INSTAX_SSID_DIGIT7);
    EXPECT_EQ(interval_applied_value, 9u);

    digit_settings[FOCALIZED_SETP_INSTAX_PASSWORD_DIGIT4] = 3;
    Focalized_instaxEditor_x70_110.next->read(values);
    EXPECT_EQ(values[0], 3);
}

UTEST_MAIN();
