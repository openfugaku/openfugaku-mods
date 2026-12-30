/* The stock LANGUAGE list offers no language that
 * loads the guarded BIG5 font row. UI_SETP_LANGUAGE is setting 59 on X30
 * 1.03 (firmware/x30/1.03/facts.json menu_setting_names; stock reads it with
 * 0x8a092c(0x3b, 0) before mapping it to a font row), and language 6 is the
 * only value that maps to row 1.
 * The hook in font_row.S keeps the row from loading whatever is stored; this
 * constraint makes the choice unavailable in the menu. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_mod_settings.h"

#define UI_SETP_LANGUAGE 59
#define LANGUAGE_BIG5 6

X70_SHARED int language_font_guard_status;

static int big5_language(unsigned int id, unsigned int key)
{
    return id == UI_SETP_LANGUAGE && key == LANGUAGE_BIG5;
}
static X70_SHARED struct x70_setting_constraint constraint = {.disabled = big5_language};
static void start(void)
{
    language_font_guard_status = x70_setting_constraint_register(&constraint);
}
FM_ON(FM_BootScreenOn, start);
