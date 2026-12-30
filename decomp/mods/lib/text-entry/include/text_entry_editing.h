#ifndef FM_TEXT_ENTRY_EDITING_H
#define FM_TEXT_ENTRY_EDITING_H

/* Editing the keyboard's text at its caret (editing.c), shared by the
 * keyboard and its host check. */
#include "fm_text_entry.h"

/* Type `character` at the caret, after it; 0 when the text is full.
 * `maximum` is at most FM_TEXT_ENTRY_CAPACITY; normal keyboard sessions
 * retain their FM_TEXT_ENTRY_MAX limit. */
int FM_TextEntry__insert(struct FM_TextEntryState *s, char character, unsigned int maximum);
/* Delete from byte `from` up to the caret, which then stands at `from`. */
void FM_TextEntry__erase(struct FM_TextEntryState *s, unsigned int from);
/* Where the word before the caret starts, with the spaces after it. */
unsigned int FM_TextEntry__wordStart(const struct FM_TextEntryState *s);
/* Move the caret one byte left (step < 0) or right, within the text. */
void FM_TextEntry__moveCaret(struct FM_TextEntryState *s, int step);

#endif
