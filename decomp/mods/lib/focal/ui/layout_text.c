#include "focal_layout_text.h"
#include "clay.h"
#include "focal_ui.h"
#include <string.h>

/* Strings components build during one layout: the title's page counter,
 * glyph icons and editor fields. Retained draw lists copy them when stored. */
#define FOCAL_LAYOUT_TEXT_BYTES 4096u

static char layout_text[FOCAL_LAYOUT_TEXT_BYTES] FOCAL_BULK_TABLE(layout_text);
static unsigned int layout_text_used, layout_text_overflow;

void Focal_layoutPassBegin(struct Focal_LayerLayout *layout, uint16_t index, void *context)
{
    (void)layout;
    (void)index;
    (void)context;
    layout_text_used = layout_text_overflow = 0;
}

void Focal_layoutBegin(void)
{
    Focal_layoutPassBegin(0, 0, 0);
    Clay_BeginLayout();
}

char *Focal_layoutText(unsigned int bytes)
{
    char *text;
    if (bytes > FOCAL_LAYOUT_TEXT_BYTES - layout_text_used) {
        layout_text_overflow = 1;
        return 0;
    }
    text = &layout_text[layout_text_used];
    layout_text_used += bytes;
    return text;
}

Clay_String Focal_text(const char *utf8, unsigned int length)
{
    char *copy;
    if (!utf8 || !length) return (Clay_String){0};
    copy = Focal_layoutText(length + 1u);
    if (!copy) return (Clay_String){0};
    memcpy(copy, utf8, length);
    copy[length] = '\0';
    return (Clay_String){.length = (int32_t)length, .chars = copy};
}

int Focal_layoutTextOverflowed(void)
{
    return (int)layout_text_overflow;
}

struct Focal_LayoutTextMark Focal_LayoutTextMark(void)
{
    struct Focal_LayoutTextMark mark = {layout_text_used, layout_text_overflow};
    return mark;
}

void Focal_layoutTextRelease(struct Focal_LayoutTextMark mark)
{
    layout_text_used = mark.used;
    layout_text_overflow = mark.overflow;
}
