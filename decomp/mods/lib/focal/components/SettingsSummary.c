#include "SettingsSummary.h"
#include "Confirmation.h"
#include "components_internal.h"
#include "focal_layout_text.h"
#include "x70_glyphs.h"
#include "x70_icons.h"
#include <stdint.h>

enum { COLUMN_GAP = 8, ROW_GAP = 4, ARROW_WIDTH = 26 };

struct summary_layout {
    unsigned int columns, rows, height, size;
    int label, value;
};

static struct summary_layout layout(const struct Focal_SettingsSummary *summary)
{
    unsigned int columns = summary->changes ?
        (summary->width >= 580 && summary->count >= 7 ? 2 : 1) :
        (summary->width >= 600 && summary->count > 2 ? 3 :
         summary->width >= 400 && summary->count > 1 ? 2 : 1);
    int width = ((int)summary->width - (int)(columns - 1) * COLUMN_GAP) / (int)columns;
    int label = width * (summary->changes ? 24 : 40) / 100;
    int value = summary->changes ? (width - label - ARROW_WIDTH) / 2 : width - label;
    int dense = summary->changes ? columns > 1 : summary->count > 9;
    return (struct summary_layout){
        .columns = columns, .rows = (summary->count + columns - 1) / columns,
        .height = dense ? 26 : 39, .size = dense ? 21 : 24,
        .label = label, .value = value,
    };
}

float Focal_SettingsSummary_height(const struct Focal_SettingsSummary *summary)
{
    struct summary_layout grid = layout(summary);
    return grid.rows ? grid.rows * (grid.height + ROW_GAP) - ROW_GAP : 0;
}

static struct Focal_ConfirmationContent confirmation_summary(struct Focal_Confirmation *dialog, float width)
{
    dialog->summary.width = width;
    return (struct Focal_ConfirmationContent){
        .draw = Focal_SettingsSummary, .context = &dialog->summary,
        .height = Focal_SettingsSummary_height(&dialog->summary),
        .background = {32, 33, 36, 255}, .text = {255, 255, 255, 255},
    };
}

void Focal_Confirmation_setSummary(struct Focal_Confirmation *dialog, struct Focal_SettingsSummary summary)
{
    dialog->summary = summary;
    dialog->body = confirmation_summary;
}

static void playback_label(unsigned int resource, unsigned int height, unsigned int paint)
{
    /* The stock 120 x 36 vector contains a 52-unit prefix that ends just
     * before the value plate. Match the X70 LCD's 9:8 aspect correction. */
    const unsigned int width = (15 * height + 2) / 4;
    const unsigned int prefix = width * 52 / 120;
    CLAY(FOCAL_ID("label-art"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(prefix), CLAY_SIZING_FIXED(height)}},
        .clip = {.horizontal = true, .vertical = true},
    }) {
        CLAY(FOCAL_ID("playback"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
            .image = {.imageData = (void *)(uintptr_t)resource},
            .userData = (void *)(uintptr_t)paint,
            .backgroundColor = {255, 255, 255, 255},
        }) {}
    }
}

static void cell(unsigned int index, const struct Focal_Text *text, int width,
                 const struct summary_layout *grid, unsigned int artwork, unsigned int paint)
{
    const int label = index == 0;
    const float shade = label ? 110 : 43;
    const uint16_t font = label ? X70_FONT_CONDENSED(X70_FONT_FIT, X70_FONT_CONDENSE_PERCENT(78)) :
                                  X70_FONT_FIT;
    CLAY(FOCAL_IDI("cell", index), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(grid->height)},
                   .padding = {4, 4, 0, 0},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = {shade, shade, shade, 255},
        .clip = {.horizontal = true, .vertical = true},
    }) {
        if (artwork && paint) {
            playback_label(artwork, grid->height, paint);
        } else {
            Clay_String text_value = Focal_modelString(text);
            CLAY_TEXT(Focal_text(text_value.chars, (unsigned int)text_value.length),
                      CLAY_TEXT_CONFIG({.fontSize = grid->size, .fontId = font,
                                        .textColor = {255, 255, 255, 255}, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}

static void change_arrow(unsigned int height)
{
    CLAY(FOCAL_ID("arrow"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(ARROW_WIDTH), CLAY_SIZING_FIXED(height)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
    }) {
        CLAY(FOCAL_ID("arrow-art"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20)}},
            .image = {.imageData = (void *)(uintptr_t)X70_ICON_ARROW_RIGHT},
            .backgroundColor = {231, 231, 232, 255},
        }) {}
    }
}

void Focal_SettingsSummary(const void *props)
{
    const struct Focal_SettingsSummary *summary = props;
    if (!summary->count) return;
    const struct summary_layout grid = layout(summary);
    CLAY(FOCAL_ID("settings-summary"), {
        .layout = {.layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = ROW_GAP},
    }) {
        for (unsigned int row = 0; row < grid.rows; ++row) {
            CLAY(FOCAL_IDI("summary-row", row), {.layout = {.childGap = COLUMN_GAP}}) {
                for (unsigned int column = 0; column < grid.columns; ++column) {
                    unsigned int index = row * grid.columns + column;
                    if (index >= summary->count) break;
                    struct Focal_SettingsSummaryEntry entry = {0};
                    summary->read(summary->context, index, &entry);
                    FOCAL_KEYED(index) CLAY(FOCAL_ID("entry"), {.layout = {.layoutDirection = CLAY_LEFT_TO_RIGHT}}) {
                        cell(0, &entry.label, grid.label, &grid, entry.playback_label,
                             summary->playback_paint);
                        if (summary->changes) {
                            cell(1, &entry.previous, grid.value, &grid, 0, 0);
                            change_arrow(grid.height);
                        }
                        cell(2, &entry.value, grid.value, &grid, 0, 0);
                    }
                }
            }
        }
    }
}
