/* instax PRINTER CONNECTION SETTING: the printer's SSID, then its password,
 * one digit a field. Stock lists the SSID's digits as rows of its page and
 * edits them on its INSTAX_SSID_SET and INSTAX_PASSWORD screens; each digit
 * is its own setting (ui_apply_setting 0x0108406c..0x01084278 writes it into
 * the whole SSID or password text).
 *
 * A camera that was never set up has no text. Stock then shows SSID 00000000
 * and password 1111, and offers instax PRINTER PRINT only once the texts have
 * all 8 and 4 digits (ui_setting_availability, item 0xc2). */
#include "resources.h"
#include "rows_x70_110.h"
#include "api.h"
#include "focal_editor.h"
#include "stock_screen_facts.h"

enum { INSTAX_SSID_DIGITS = 8, INSTAX_PASSWORD_DIGITS = 4 };

/* Left to right: stock's DIGIT8 is the SSID's first character. */
static const unsigned int ssid_digits[INSTAX_SSID_DIGITS] = {
    FOCALIZED_SETP_INSTAX_SSID_DIGIT8, FOCALIZED_SETP_INSTAX_SSID_DIGIT7,
    FOCALIZED_SETP_INSTAX_SSID_DIGIT6, FOCALIZED_SETP_INSTAX_SSID_DIGIT5,
    FOCALIZED_SETP_INSTAX_SSID_DIGIT4, FOCALIZED_SETP_INSTAX_SSID_DIGIT3,
    FOCALIZED_SETP_INSTAX_SSID_DIGIT2, FOCALIZED_SETP_INSTAX_SSID_DIGIT1,
};
static const unsigned int password_digits[INSTAX_PASSWORD_DIGITS] = {
    FOCALIZED_SETP_INSTAX_PASSWORD_DIGIT4, FOCALIZED_SETP_INSTAX_PASSWORD_DIGIT3,
    FOCALIZED_SETP_INSTAX_PASSWORD_DIGIT2, FOCALIZED_SETP_INSTAX_PASSWORD_DIGIT1,
};

static const struct Focal_FooterHint instax_hints[] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, FOCALIZED_RESOURCE_SET_CANCEL_HINTS},
    {FOCAL_FOOTER_GLYPH_CANCEL, FOCALIZED_RESOURCE_SET_CANCEL_HINTS},
};

extern void ui_backup_get_setting_text_forward(unsigned int setting, char *text,
                                                unsigned int bytes, int profile);

/* Whether text setting `setting` holds all of its `count` digits. */
static int text_complete(unsigned int setting, unsigned int count)
{
    char text[INSTAX_SSID_DIGITS + 1] = {0};
    unsigned int length = 0;
    ui_backup_get_setting_text_forward(setting, text, count, 0);
    while (length < count && text[length]) ++length;
    return length == count;
}

/* `unset` is the digit stock shows in every place of an incomplete text. */
static void read_digits(unsigned int text, const unsigned int *settings, unsigned int count,
                        int unset, int values[FOCAL_EDITOR_FIELDS])
{
    const int complete = text_complete(text, count);
    for (unsigned int field = 0; field < count; ++field) {
        unsigned int digit = complete ? ui_setting_current_value(settings[field]) : (unsigned int)unset;
        values[field] = digit <= 9u ? (int)digit : unset;
    }
}

/* Accepting a complete text unchanged writes nothing. An incomplete one is
 * written in full, first digit first: a digit left out would end the text. */
static void apply_digits(unsigned int text, const unsigned int *settings, unsigned int count,
                         const int values[FOCAL_EDITOR_FIELDS])
{
    const int complete = text_complete(text, count);
    for (unsigned int field = 0; field < count; ++field)
        if (!complete || (unsigned int)values[field] != ui_setting_current_value(settings[field]))
            ui_apply_setting(settings[field], (unsigned int)values[field]);
}

static void read_ssid(int values[FOCAL_EDITOR_FIELDS])
{
    read_digits(FOCALIZED_SETP_INSTAX_SSID, ssid_digits, INSTAX_SSID_DIGITS, 0, values);
}
static void apply_ssid(const int values[FOCAL_EDITOR_FIELDS])
{
    apply_digits(FOCALIZED_SETP_INSTAX_SSID, ssid_digits, INSTAX_SSID_DIGITS, values);
}
static void read_password(int values[FOCAL_EDITOR_FIELDS])
{
    read_digits(FOCALIZED_SETP_INSTAX_PASSWORD, password_digits, INSTAX_PASSWORD_DIGITS, 1, values);
}
static void apply_password(const int values[FOCAL_EDITOR_FIELDS])
{
    apply_digits(FOCALIZED_SETP_INSTAX_PASSWORD, password_digits, INSTAX_PASSWORD_DIGITS, values);
}

static void digit_range(unsigned int field, const int values[FOCAL_EDITOR_FIELDS],
                        int *minimum, int *maximum)
{
    (void)field;
    (void)values;
    *minimum = 0;
    *maximum = 9;
}

static void digit_format(unsigned int field, int value, char *out, unsigned int capacity)
{
    (void)field;
    if (capacity < 2) {
        if (capacity) out[0] = '\0';
        return;
    }
    out[0] = (char)('0' + value);
    out[1] = '\0';
}

static const struct Focal_EditorPageLayout ssid_layout = {
    .sections = {{FOCALIZED_RESOURCE_INSTAX_SSID, 0, INSTAX_SSID_DIGITS, .centered = 1}},
    .wheel_neighbors = 2,
};
static const struct Focal_EditorPageLayout password_layout = {
    .sections = {{FOCALIZED_RESOURCE_INSTAX_PASSWORD, 0, INSTAX_PASSWORD_DIGITS, .centered = 1}},
    .wheel_neighbors = 2,
};

static const struct Focal_Editor instax_password_editor = {
    .title = FOCALIZED_RESOURCE_INSTAX_PRINTER_TITLE,
    .footer_hints = instax_hints, .footer_hint_count = 2,
    .field_count = INSTAX_PASSWORD_DIGITS, .page_layout = &password_layout,
    .read = read_password, .range = digit_range, .format = digit_format,
    .apply = apply_password,
};
const struct Focal_Editor Focalized_instaxEditor_x70_110 = {
    .title = FOCALIZED_RESOURCE_INSTAX_PRINTER_TITLE,
    .footer_hints = instax_hints, .footer_hint_count = 2,
    .field_count = INSTAX_SSID_DIGITS, .page_layout = &ssid_layout,
    .next = &instax_password_editor,
    .read = read_ssid, .range = digit_range, .format = digit_format,
    .apply = apply_ssid,
};
