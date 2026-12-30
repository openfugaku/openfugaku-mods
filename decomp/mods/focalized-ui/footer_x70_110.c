#include "focal_footer.h"

#include "fujimod_actions.h"
#include "x70_action_resources.h"

#include <string.h>

static const char *const cancel_glyph_utf8 = "\xef\x80\x80";

static const char *find_cancel_glyph(const char *text)
{
    while (*text) {
        if ((unsigned char)text[0] == (unsigned char)cancel_glyph_utf8[0] &&
            (unsigned char)text[1] == (unsigned char)cancel_glyph_utf8[1] &&
            (unsigned char)text[2] == (unsigned char)cancel_glyph_utf8[2])
            return text;
        ++text;
    }
    return 0;
}

static void copy_caption(char *out, unsigned int capacity, const char *text,
                         unsigned int length)
{
    if (!capacity) return;
    if (length >= capacity) length = capacity - 1u;
    while (length && ((unsigned char)text[length] & 0xc0u) == 0x80u)
        --length;
    if (length) memcpy(out, text, length);
    out[length] = '\0';
}

int Focalized_FooterHint_resolve(const struct Focal_FooterHint *hint,
                              char *out, unsigned int capacity)
{
    const char *caption, *cancel;
    unsigned int length;

    if (!out || !capacity) return -1;
    out[0] = '\0';
    if (!hint) return -1;
    if (hint->text) {
        copy_caption(out, capacity, hint->text, (unsigned int)strlen(hint->text));
        return 0;
    }
    caption = x70_action_resource_caption(hint->text_resource, 0);
    if (!caption) return 0;
    length = (unsigned int)strlen(caption);
    cancel = find_cancel_glyph(caption);

    switch (hint->glyph_role) {
    case FOCAL_FOOTER_GLYPH_INLINE:
    case FOCAL_FOOTER_GLYPH_Q_LONG_PRESS:
        break;
    case FOCAL_FOOTER_GLYPH_CONFIRM:
        if (cancel) length = (unsigned int)(cancel - caption);
        break;
    case FOCAL_FOOTER_GLYPH_CANCEL:
        if (!cancel) return 0;
        caption = cancel;
        length = (unsigned int)strlen(caption);
        break;
    default:
        return -1;
    }

    copy_caption(out, capacity, caption, length);
    return 0;
}
