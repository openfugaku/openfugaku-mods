/* Render commands carry the id of their nearest layer: nested clips, text,
 * floats attached inside a layer and floating layers. */
#define CLAY_IMPLEMENTATION
#include "clay.h"

#include <stdio.h>
#include <stdlib.h>

static Clay_Dimensions measure(Clay_StringSlice text,
                               Clay_TextElementConfig *config, void *user)
{
    (void)config; (void)user;
    return (Clay_Dimensions){ (float)text.length * 8.0f, 16.0f };
}

static void error(Clay_ErrorData data)
{
    fprintf(stderr, "clay: %.*s\n", (int)data.errorText.length,
            data.errorText.chars);
    exit(1);
}

static int failures;
static uint32_t moved_layer;

/* The moved layer is drawn 500 px right of its layout position. */
static Clay_Vector2 unmap(uint32_t layer, Clay_Vector2 position, void *user)
{
    (void)user;
    if (layer == moved_layer) position.x -= 500.0f;
    return position;
}

static int pointer_over(uint32_t id)
{
    Clay_ElementIdArray ids = Clay_GetPointerOverIds();
    for (int32_t i = 0; i < ids.length; ++i)
        if (ids.internalArray[i].id == id) return 1;
    return 0;
}

static void expect(Clay_RenderCommandArray commands, uint32_t id,
                   Clay_RenderCommandType type, uint32_t layer)
{
    int found = 0;
    for (int32_t i = 0; i < commands.length; ++i) {
        Clay_RenderCommand *command = &commands.internalArray[i];
        if (command->id != id || command->commandType != type) continue;
        found = 1;
        if (command->layerId != layer) {
            fprintf(stderr, "command %08x type %d: layer %08x, expected %08x\n",
                    id, type, command->layerId, layer);
            ++failures;
        }
    }
    if (!found) {
        fprintf(stderr, "command %08x type %d missing\n", id, type);
        ++failures;
    }
}

static void expect_type(Clay_RenderCommandArray commands,
                        Clay_RenderCommandType type, uint32_t layer)
{
    int found = 0;
    for (int32_t i = 0; i < commands.length; ++i) {
        Clay_RenderCommand *command = &commands.internalArray[i];
        if (command->commandType != type || command->layerId != layer) continue;
        found = 1;
    }
    if (!found) {
        fprintf(stderr, "no command type %d in layer %08x\n", type, layer);
        ++failures;
    }
}

int main(void)
{
    uint32_t size = Clay_MinMemorySize();
    Clay_Arena arena = Clay_CreateArenaWithCapacityAndMemory(size, malloc(size));
    Clay_Initialize(arena, (Clay_Dimensions){ 720, 480 },
                    (Clay_ErrorHandler){ error, 0 });
    Clay_SetMeasureTextFunction(measure, 0);

    Clay_ElementId page = CLAY_ID("page"), list = CLAY_ID("list");
    Clay_ElementId viewport = CLAY_ID("viewport"), row = CLAY_ID("row");
    Clay_ElementId label = CLAY_ID("label"), badge = CLAY_ID("badge");
    Clay_ElementId popup = CLAY_ID("popup"), option = CLAY_ID("option");
    Clay_ElementId footer = CLAY_ID("footer"), toast = CLAY_ID("toast");
    Clay_Color gray = { 128, 128, 128, 255 };

    Clay_BeginLayout();
    CLAY(page, { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) },
                             .layoutDirection = CLAY_TOP_TO_BOTTOM },
                 .backgroundColor = gray }) {
        CLAY(list, { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(300) } },
                     .backgroundColor = gray, .layer = true }) {
            CLAY(viewport, { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } },
                             .clip = { .vertical = true } }) {
                CLAY(row, { .layout = { .sizing = { CLAY_SIZING_FIXED(400), CLAY_SIZING_FIXED(48) } },
                            .backgroundColor = gray,
                            .border = { .color = gray, .width = { 1, 1, 1, 1 } } }) {
                    CLAY(label, { .clip = { .horizontal = true } }) {
                        CLAY_TEXT(CLAY_STRING("ISO"), CLAY_TEXT_CONFIG({ .fontSize = 16 }));
                    }
                    CLAY(badge, { .layout = { .sizing = { CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20) } },
                                  .backgroundColor = gray,
                                  .floating = { .attachTo = CLAY_ATTACH_TO_PARENT,
                                                .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT,
                                                .zIndex = 1 } }) {}
                    CLAY(popup, { .layout = { .sizing = { CLAY_SIZING_FIXED(200), CLAY_SIZING_FIXED(100) } },
                                  .backgroundColor = gray, .layer = true,
                                  .floating = { .attachTo = CLAY_ATTACH_TO_PARENT,
                                                .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT,
                                                .zIndex = 2 } }) {
                        CLAY(option, { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(40) } },
                                       .backgroundColor = gray }) {}
                    }
                }
            }
        }
        CLAY(footer, { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(40) } },
                       .backgroundColor = gray }) {
            CLAY(toast, { .layout = { .sizing = { CLAY_SIZING_FIXED(100), CLAY_SIZING_FIXED(30) } },
                          .backgroundColor = gray,
                          .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 3 } }) {}
        }
    }
    Clay_RenderCommandArray commands = Clay_EndLayout(0.0f);

    expect(commands, page.id, CLAY_RENDER_COMMAND_TYPE_RECTANGLE, 0);
    expect(commands, list.id, CLAY_RENDER_COMMAND_TYPE_RECTANGLE, list.id);
    expect(commands, viewport.id, CLAY_RENDER_COMMAND_TYPE_SCISSOR_START, list.id);
    expect_type(commands, CLAY_RENDER_COMMAND_TYPE_SCISSOR_END, list.id);
    expect(commands, row.id, CLAY_RENDER_COMMAND_TYPE_RECTANGLE, list.id);
    expect_type(commands, CLAY_RENDER_COMMAND_TYPE_BORDER, list.id);
    expect(commands, label.id, CLAY_RENDER_COMMAND_TYPE_SCISSOR_START, list.id);
    expect_type(commands, CLAY_RENDER_COMMAND_TYPE_TEXT, list.id);
    expect(commands, badge.id, CLAY_RENDER_COMMAND_TYPE_RECTANGLE, list.id);
    /* A floating root's clip is its clip element's (the viewport's) layer. */
    expect(commands, Clay__HashNumber(badge.id, 10).id,
           CLAY_RENDER_COMMAND_TYPE_SCISSOR_START, list.id);
    expect(commands, Clay__HashNumber(badge.id, 11).id,
           CLAY_RENDER_COMMAND_TYPE_SCISSOR_END, list.id);
    expect(commands, popup.id, CLAY_RENDER_COMMAND_TYPE_RECTANGLE, popup.id);
    expect(commands, option.id, CLAY_RENDER_COMMAND_TYPE_RECTANGLE, popup.id);
    /* Clay derives float clip ids from the root's child count (one here). */
    expect(commands, Clay__HashNumber(popup.id, 11).id,
           CLAY_RENDER_COMMAND_TYPE_SCISSOR_START, list.id);
    expect(commands, Clay__HashNumber(popup.id, 12).id,
           CLAY_RENDER_COMMAND_TYPE_SCISSOR_END, list.id);
    expect(commands, footer.id, CLAY_RENDER_COMMAND_TYPE_RECTANGLE, 0);
    expect(commands, toast.id, CLAY_RENDER_COMMAND_TYPE_RECTANGLE, 0);

    /* Pointer tests map into each element's layer, clips included. The
     * points avoid the floats, which capture the pointer. */
    moved_layer = list.id;
    Clay_SetLayerPointerFunction(unmap, 0);
    Clay_SetPointerState((Clay_Vector2){ 800, 40 }, false);
    if (!pointer_over(row.id) || pointer_over(page.id)) {
        fprintf(stderr, "pointer misses the moved row\n");
        ++failures;
    }
    Clay_SetPointerState((Clay_Vector2){ 300, 40 }, false);
    if (pointer_over(row.id) || !pointer_over(page.id)) {
        fprintf(stderr, "pointer hits the row at its layout position\n");
        ++failures;
    }
    /* Offscreen layer content can move into view without another layout.
     * Ordinary elements still use Clay's screen culling. */
    Clay_ElementId overscan = CLAY_ID("overscan");
    Clay_ElementId culled = CLAY_ID("culled");
    Clay_BeginLayout();
    CLAY(overscan, {
        .layer = true,
        .layout = {.sizing = {CLAY_SIZING_FIXED(100), CLAY_SIZING_FIXED(100)}},
        .backgroundColor = gray,
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {0, 600}},
    }) {
        CLAY_TEXT(CLAY_STRING("retained\nsecond line"),
            CLAY_TEXT_CONFIG({.fontSize = 16}));
    }
    CLAY(culled, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(100), CLAY_SIZING_FIXED(100)}},
        .backgroundColor = gray,
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {0, 600}},
    }) {}
    commands = Clay_EndLayout(0.0f);
    expect(commands, overscan.id, CLAY_RENDER_COMMAND_TYPE_RECTANGLE, overscan.id);
    unsigned int text_lines = 0;
    for (int32_t i = 0; i < commands.length; ++i) {
        Clay_RenderCommand *command = &commands.internalArray[i];
        if (command->layerId == overscan.id &&
            command->commandType == CLAY_RENDER_COMMAND_TYPE_TEXT) ++text_lines;
        if (command->id == culled.id) {
            fprintf(stderr, "ordinary offscreen element was not culled\n");
            ++failures;
        }
    }
    if (text_lines != 2) {
        fprintf(stderr, "offscreen layer retained %u text lines, expected 2\n", text_lines);
        ++failures;
    }
    return failures != 0;
}
