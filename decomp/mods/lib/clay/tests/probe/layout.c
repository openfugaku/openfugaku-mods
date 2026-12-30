#include "layout.h"

static Clay_Dimensions measure(Clay_StringSlice text, Clay_TextElementConfig *config, void *user)
{
    Clay_Dimensions size = {(float)text.length * 22.5f, (float)config->fontSize};
    (void)user;
    return size;
}

static void error(Clay_ErrorData data) { (void)data; }

Clay_RenderCommandArray clay_probe_layout(void *arena_memory, unsigned int bytes)
{
    static const char *const rows[] = {"IMAGE SIZE", "IMAGE QUALITY", "FILM SIMULATION", "DYNAMIC RANGE"};
    unsigned int i;
    Clay_Arena arena;
    Clay_SetMaxElementCount(512);
    if (Clay_MinMemorySize() > bytes) return (Clay_RenderCommandArray){0};
    arena = Clay_CreateArenaWithCapacityAndMemory(bytes, arena_memory);
    Clay_Initialize(arena, (Clay_Dimensions){720, 480}, (Clay_ErrorHandler){error, 0});
    Clay_SetMeasureTextFunction(measure, 0);
    Clay_BeginLayout();
    CLAY(CLAY_ID("page"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
        .layoutDirection = CLAY_TOP_TO_BOTTOM, .padding = CLAY_PADDING_ALL(16), .childGap = 4},
        .backgroundColor = {20, 20, 20, 255}}) {
        for (i = 0; i < 4; ++i) {
            CLAY(CLAY_IDI("row", i), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(48)},
                .padding = {16, 16, 12, 12}}, .backgroundColor = {40, 40, 40, 255}, .cornerRadius = CLAY_CORNER_RADIUS(8)}) {
                Clay_String label = {.length = 0, .chars = rows[i]};
                while (rows[i][label.length]) label.length++;
                CLAY_TEXT(label, CLAY_TEXT_CONFIG({.fontSize = 24, .textColor = {255, 255, 255, 255}}));
            }
        }
    }
    return Clay_EndLayout(0);
}
