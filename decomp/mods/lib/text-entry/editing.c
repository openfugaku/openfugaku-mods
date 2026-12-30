/* Editing the text at the caret (text_entry_editing.h). */
#include <string.h>
#include "text_entry_editing.h"

int FM_TextEntry__insert(struct FM_TextEntryState *s, char character, unsigned int maximum)
{
    if (s->length >= maximum || s->length >= FM_TEXT_ENTRY_CAPACITY) return 0;
    memmove(s->text + s->cursor + 1, s->text + s->cursor, (size_t)(s->length - s->cursor) + 1u);
    s->text[s->cursor++] = character;
    ++s->length;
    return 1;
}

void FM_TextEntry__erase(struct FM_TextEntryState *s, unsigned int from)
{
    if (from >= s->cursor) return;
    memmove(s->text + from, s->text + s->cursor, (size_t)(s->length - s->cursor) + 1u);
    s->length = (uint8_t)(s->length - (s->cursor - from));
    s->cursor = (uint8_t)from;
}

unsigned int FM_TextEntry__wordStart(const struct FM_TextEntryState *s)
{
    unsigned int from = s->cursor;
    while (from && s->text[from - 1u] == ' ') --from;
    while (from && s->text[from - 1u] != ' ') --from;
    return from;
}

void FM_TextEntry__moveCaret(struct FM_TextEntryState *s, int step)
{
    if (step < 0 && s->cursor) --s->cursor;
    else if (step > 0 && s->cursor < s->length) ++s->cursor;
}
