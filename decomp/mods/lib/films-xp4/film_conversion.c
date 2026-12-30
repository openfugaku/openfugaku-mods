/* lib/films-xp4: the X-T30 2.01 film conversion table (SYMBOLS.md), read through the
 * setting-code slot that holds it.
 *
 * The body keeps one table of 21 four-word rows at 0x013188d0: {ui code, 0x7ffffffe,
 * ui code, code}, the two code columns equal in every row, ending in an all-0xffff
 * terminator row. Rows 7 and 16 are all-0x7ffffffe separators between the converted
 * groups, and a row's fourth word is 0x7ffffffe when that film keeps its code. The
 * compatibility handling the X70 shapes run as a 2x13x3 pass is inside these rows: the
 * X-T30 has no 13-column resolver table, so the body compiles no compatibility pass.
 */
#include "films_xp4.h"

/* ui_setting_code_tables (0x01486530): one table pointer per setting id, bounded to
 * 0x65d entries by both of its located readers (0x00ff41bc, 0x01c7dc3c). */
extern const unsigned int *const ui_setting_code_tables[];

unsigned int film_xp4_native_code(unsigned int ui_code)
{
    const unsigned int *row = ui_setting_code_tables[FILM_XP4_SETTING];

    for (; row[0] != FILM_XP4_END; row += 4) {
        if (row[0] == FILM_XP4_NONE) continue;              /* the group separators */
        if (row[0] == ui_code) return row[3];               /* row[2] repeats the code */
    }
    return FILM_XP4_NONE;
}
