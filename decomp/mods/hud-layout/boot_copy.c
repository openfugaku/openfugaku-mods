/* The SD boot loader reads SETTINGS.JSN before stock runs (lib/boot-files),
 * so at screen-on HUD LAYOUT can predict what its first settings read will
 * apply and draw the first frame with it. Only a hint: nothing here is
 * published as loaded settings or written. The settings read still applies
 * the file, so a stale copy costs at most one layout change. */
#include <stdint.h>
#include "fm_boot_files.h"
#include "fm_json.h"
#include "x70_json.h"
#include "hud_layout.h"

/* 1 when the mods.hidden array lists this feature, 0 when not, -22 when it
 * is not an array of keys. */
static int listed(const char *text, int length)
{
    unsigned int key = 0;
    int digits = 0, found = 0, i;
    if (length < 2 || text[0] != '[' || text[length - 1] != ']')
        return -22;
    for (i = 1; i < length; ++i) {
        char c = text[i];
        if (c >= '0' && c <= '9') {
            if (++digits > 5)
                return -22;
            key = key * 10 + (unsigned int)(c - '0');
            continue;
        }
        if (digits)
            found |= key == FM_FEATURE_KEY;
        key = 0;
        digits = 0;
        if (c != ',' && c != ' ' && c != '\t' && c != '\n' && c != '\r' && i != length - 1)
            return -22;
    }
    return found;
}

int hud_layout_boot_copy(void)
{
    static const char *const paths[2] = {"hud-layout", "mods.hidden"};
    int status[2], start[2], size[2], hidden = FM_FEATURE_HIDDEN_DEFAULT, phone = 1;
    uint32_t length;
    const char *text = FM_bootFile("FUJIMOD/SETTINGS.JSN", &length);
    if (!text)
        return -2;
    if (x70_json_sections(text, (int)length, paths, 2, status, start, size) || status[0] < 0 || status[1] < 0)
        return -22;
    if (status[1] && (hidden = listed(text + start[1], size[1])) < 0)
        return -22;
    if (status[0] && (phone = hud_layout_value(text + start[0], size[0])) < 0)
        return -22;
    /* A hidden feature draws stock's layout whatever its value. */
    if (!hidden)
        hud_layout_phone = phone;
    return 0;
}
