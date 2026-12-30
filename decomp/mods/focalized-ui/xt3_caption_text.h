#ifndef XT3_CAPTION_TEXT_H
#define XT3_CAPTION_TEXT_H

#include <string.h>

/* The stock DYNAMIC RANGE badges (U+F065..U+F067) already draw 100/200/400, so drop the repeated
 * percentage when a caption is exactly one of those badge + percentage pairs. */
static inline void xt3_strip_dr_suffix(char *text)
{
    static const struct {
        const char *glyph;
        const char *suffix;
    } badges[] = {
        {"\xef\x81\xa5", "100%"}, /* U+F065: DR100 */
        {"\xef\x81\xa6", "200%"}, /* U+F066: DR200 */
        {"\xef\x81\xa7", "400%"}, /* U+F067: DR400 */
    };
    if (!text) return;
    for (unsigned int i = 0; i < sizeof badges / sizeof badges[0]; ++i) {
        if (strncmp(text, badges[i].glyph, 3) == 0 && strcmp(text + 3, badges[i].suffix) == 0) {
            text[3] = 0;
            return;
        }
    }
}

#endif
