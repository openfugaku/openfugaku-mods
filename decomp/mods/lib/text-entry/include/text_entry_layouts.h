#ifndef FM_TEXT_ENTRY_LAYOUTS_H
#define FM_TEXT_ENTRY_LAYOUTS_H

/* The keyboard's layers, button navigation and long-press choices
 * (layouts.c), shared by the keyboard and its host check. */
#include "fm_text_entry.h"

enum FM_TextEntryDirection {
    FM_TEXT_ENTRY_MOVE_UP,
    FM_TEXT_ENTRY_MOVE_DOWN,
    FM_TEXT_ENTRY_MOVE_LEFT,
    FM_TEXT_ENTRY_MOVE_RIGHT,
};

/* Layer `layer`'s keys into `out` (FM_TEXT_ENTRY_KEYS), with letters in
 * capitals when `shift` is on; returns their count. */
unsigned int FM_TextEntry__keys(unsigned int layer, unsigned int shift,
                                struct FM_TextEntryKey *out);
/* The same for a field's character set (`enum FM_TextEntryCharset`): every
 * printable character, or only what the set allows, with the shift locked and
 * the keys a name field has no use for (space, the shift and the symbol
 * layer) left out. */
unsigned int FM_TextEntry__keys_for(unsigned int charset, unsigned int layer,
                                    unsigned int shift, struct FM_TextEntryKey *out);
/* Whether `character` is one the set takes. */
int FM_TextEntry__allowed(unsigned int charset, char character);
/* The key a button moves focus to: along the row, or to the nearest key on
 * the next row; every edge wraps. */
unsigned int FM_TextEntry__move(const struct FM_TextEntryKey *keys, unsigned int count,
                                unsigned int focus, enum FM_TextEntryDirection direction);
/* The key of `keys` nearest to `to`'s place, as focus crosses layers. */
unsigned int FM_TextEntry__nearest(const struct FM_TextEntryKey *keys, unsigned int count,
                                   const struct FM_TextEntryKey *to);
/* `character`'s long-press choices into `out` (FM_TEXT_ENTRY_ALTERNATIVES),
 * itself first; 0 when it has none. */
unsigned int FM_TextEntry__alternatives(char character, char *out);
/* Every character a layer or a long press can show, in code order. */
const char *FM_TextEntry__characters(void);
/* The same for a field's character set (see FM_TextEntry__keys_for). */
const char *FM_TextEntry__characters_for(unsigned int charset);

#endif
