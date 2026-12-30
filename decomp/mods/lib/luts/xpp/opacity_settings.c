/* The LUT opacity in effect. Recipes set it too, also with no menu open, so this stays resident
 * (render_settings.c is cold text). */
#include <string.h>
#include "../include/fm_lut_engine.h"
#include "render_settings.h"

static void format_override(char out[23], const char *path, unsigned int op)
{
    size_t len = strlen(path);
    memcpy(out, path, len);
    out[len++] = '=';
    if (op >= 10u) {
        out[len++] = (char)('0' + op / 10u);
        out[len++] = (char)('0' + op % 10u);
    } else {
        out[len++] = (char)('0' + op);
    }
    out[len] = '\0';
}

void FM_LutEngine_previewOpacity(unsigned int percent)
{
    unsigned int op = lut_engine_clamp_opacity(percent);
    if (__atomic_exchange_n(&lut_engine_opacity_effective, op, __ATOMIC_ACQ_REL) != op)
        lut_engine_refresh_opacity();
}

int FM_LutEngine_setOpacity(const char *path, unsigned int percent)
{
    if (!lut_engine_settings_ready) return -16;
    unsigned int op = lut_engine_clamp_opacity(percent);
    int changed = lut_engine_settings.opacity != op;
    lut_engine_settings.opacity = op;
    __atomic_store_n(&lut_engine_opacity_effective, op, __ATOMIC_RELEASE);
    if (path && *path && strlen(path) <= 19u) {
        settings_lut_per_lut_opacity_t *list = &lut_engine_settings.per_lut_opacity;
        unsigned int n = list->n < 10u ? (unsigned int)list->n : 10u;
        unsigned int found = n, cur = 100u;
        for (unsigned int i = 0; i < n; ++i) {
            if (lut_engine_parse_override(list->items[i], path, &cur)) {
                found = i;
                break;
            }
        }
        if (op == 100u) {
            if (found < n) {
                for (unsigned int i = found + 1u; i < n; ++i)
                    strcpy(list->items[i - 1u], list->items[i]);
                list->n = n - 1u;
                changed = 1;
            }
        } else if (found < n) {
            if (cur != op) {
                format_override(list->items[found], path, op);
                changed = 1;
            }
        } else {
            if (n == 10u) {
                for (unsigned int i = 1u; i < 10u; ++i)
                    strcpy(list->items[i - 1u], list->items[i]);
                n = 9u;
            }
            format_override(list->items[n], path, op);
            list->n = n + 1u;
            changed = 1;
        }
    }
    lut_engine_refresh_opacity();
    if (changed) {
        lut_engine_save_needed = 1;
        lut_engine_post_step();
    }
    return 0;
}
