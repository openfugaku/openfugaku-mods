/* Edit checked stock keyboard properties through the shared Focal keyboard. */
#if XPP_FOCAL_HAS_TEXT_FIELDS
#include "stock_text.h"
/* The X-T20 stock text fields on lib/text-entry's keyboard.
 *
 * Stock's own keyboards (EDIT FILE NAME sRGB/Adobe RGB, AUTHOR'S INFO,
 * COPYRIGHT INFO) are menu tables whose header names the setting property they
 * edit; their cells are characters and the text is the string property itself.
 * Focal edits the same properties with lib/text-entry's keyboard: the row that
 * opens a text field opens the overlay instead, pre-filled from the getter
 * (setp_get_string), and OK stores the accepted text through stock's setter
 * (setp_set_string), the routine stock's keyboard commits with. BACK keeps what
 * stock holds.
 *
 * Lengths and character sets are the stock keyboards': the file-name fields
 * take four (sRGB) or three (Adobe RGB, behind its fixed underscore) capitals
 * or digits, typed on the capitals layout with the shift locked, and show the
 * fixed "0000.JPG" after the editable part; AUTHOR'S INFO and COPYRIGHT INFO
 * take up to 50 printable characters (typed with touches on stock's keyboard
 * until it stopped). The WIRELESS NAME (table 556, property 0x3ca) is not
 * handled: the settings string store has no case for 0x3ca (it is not in bank
 * 0), so its storage path is unknown and the row stays stock's, as does EDIT
 * CUSTOM NAME (404), which stock 2.11 never shows. */
#include "fm_text_entry.h"
#include "focal_ui.h"
#include "focal_components.h"
#include "fm_focal_host.h"
#include "xpp_menu_entries.h"
#include <string.h>

/* Stock's string getter and setter (target facts setp_get_string,
 * setp_set_string): the bank argument is the custom-setting slot, 0 = the
 * current settings. The setter zero-fills its property and copies the
 * property's whole width, so the source is a zeroed buffer of the widest
 * string. Segment 5's copy sits just beyond a direct branch's reach of the mod
 * region, so both are called through their addresses (an absolute relocation,
 * not a veneer). */
extern int setp_set_string(unsigned int property, const char *text, unsigned int slot);
extern int setp_get_string(unsigned int property, char *text, unsigned int length,
                           unsigned int slot);
typedef int (*xpp_focal_string_store)(unsigned int, const char *, unsigned int);
typedef int (*xpp_focal_string_load)(unsigned int, char *, unsigned int, unsigned int);
/* volatile: the compiler must load the address and branch through it, never
 * turn it back into a direct BL (segment 5 is out of branch reach). */
static xpp_focal_string_store volatile xpp_focal_store_string = setp_set_string;
static xpp_focal_string_load volatile xpp_focal_load_string = setp_get_string;
/* focalized-ui/xpp_focal_menu_model.c: the rows read the setting again. */
extern void FM_XppFocal_menuInvalidate(void);

struct xpp_focal_text_field {
    unsigned short table;   /* the stock keyboard table that edits the field */
    unsigned short property; /* UI_SETP_* string property */
    unsigned char maximum;  /* characters the keyboard edits */
    unsigned char read;     /* bytes stock reads back (the stored field) */
    unsigned char flags;
    unsigned short title;   /* the keyboard's title message ID */
    char prefix;            /* a fixed first character stock keeps in the property */
    const char *suffix;     /* fixed text after the editable part */
};

/* Stock stores the Adobe RGB prefix as "_DSF": the underscore is fixed and the
 * three characters after it are the editable part. Both file-name keyboards
 * show "0000.JPG" after the field. */
static const struct xpp_focal_text_field xpp_focal_text_fields[] = {
    XPP_FOCAL_TEXT_FIELDS
};

static const struct xpp_focal_text_field *xpp_focal_field;

static const struct xpp_focal_text_field *field_of(const struct menu_table *table)
{
    unsigned int index;
    if (!table) return 0;
    for (index = 0; index < sizeof xpp_focal_text_fields / sizeof xpp_focal_text_fields[0]; ++index)
        if (xpp_focal_text_fields[index].table == table->id) return &xpp_focal_text_fields[index];
    return 0;
}

int FM_XppFocal_textField(const struct menu_table *table)
{
    return field_of(table) != 0;
}

static int is_name_character(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

static int validate(const char *text)
{
    unsigned int length = (unsigned int)strlen(text), index;
    if (!xpp_focal_field) return 0;
    if ((xpp_focal_field->flags & FM_XPP_FOCAL_TEXT_EXACT) && length != xpp_focal_field->maximum) return 0;
    if (xpp_focal_field->flags & FM_XPP_FOCAL_TEXT_NAME)
        for (index = 0; index < length; ++index)
            if (!is_name_character(text[index])) return 0;
    return 1;
}

/* The accepted text goes to stock's string setter in its own buffer width; BACK
 * (NULL) keeps what stock holds. */
static void done(const char *text)
{
    char stored[XPP_FOCAL_TEXT_BYTES];
    unsigned int at = 0, index;
    const struct xpp_focal_text_field *field = xpp_focal_field;
    xpp_focal_field = 0;
    if (!text || !field) return;
    memset(stored, 0, sizeof stored);
    /* The fixed prefix is part of the stored property (stock keeps "_DSF"). */
    if (field->prefix) stored[at++] = field->prefix;
    for (index = 0; text[index] && index < field->maximum; ++index) {
        char c = text[index];
        stored[at++] = (field->flags & FM_XPP_FOCAL_TEXT_NAME) && c >= 'a' && c <= 'z' ?
            (char)(c - 32) : c;
    }
    (void)xpp_focal_store_string(field->property, stored, 0);
    FM_XppFocal_menuInvalidate();
    FM_FocalHost_redraw();
}

int FM_XppFocal_textFieldOpen(const struct menu_table *table)
{
    char stored[XPP_FOCAL_TEXT_BYTES], current[XPP_FOCAL_TEXT_BYTES], title[FOCAL_TEXT_BYTES];
    const char *editable = stored;
    unsigned int index, length;
    const struct xpp_focal_text_field *field = field_of(table);
    struct FM_TextEntryRequest request = {0};
    if (!field || FM_TextEntry_active()) return 0;
    memset(stored, 0, sizeof stored);
    (void)xpp_focal_load_string(field->property, stored, field->read, 0);
    length = 0;
    while (length < field->read && stored[length]) ++length;
    /* The fixed prefix is shown as text, not edited: drop it from the field. */
    if (field->prefix && length && stored[0] == field->prefix) {
        editable = stored + 1;
        --length;
    }
    memset(current, 0, sizeof current);
    /* Only printable characters the keyboard can show, and no more than it
     * holds. */
    for (index = 0; index < field->maximum && index < length; ++index) {
        if ((unsigned char)editable[index] < 32 || (unsigned char)editable[index] > 126) break;
        current[index] = editable[index];
    }
    current[index] = 0;
    if (!FM_XppFocal_valueText(field->title, title, sizeof title) || !title[0]) return 0;
    request.title = title;
    request.initial = current;
    request.maximum = field->maximum;
    request.validate = validate;
    request.done = done;
    request.charset = (field->flags & FM_XPP_FOCAL_TEXT_NAME) ?
        FM_TEXT_ENTRY_CHARSET_UPPER_NAME : FM_TEXT_ENTRY_CHARSET_ANY;
    request.suffix = field->suffix;
    if (field->prefix) {
        static char prefix[2];
        prefix[0] = field->prefix;
        prefix[1] = 0;
        request.prefix = prefix;
    }
    if (!FM_TextEntry_open(&request)) return 0;
    xpp_focal_field = field;
    return 1;
}
#endif
