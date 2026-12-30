/* Hit and focus regions: a clipped, interactive and focusable element emits
 * both regions after its scissor start and its rectangle, before its children.
 * An offscreen element emits no regions. A layer element emits a LAYER command
 * before its own commands, carrying its own id as layerId, and an offscreen
 * layer element is not culled. */
#define CLAY_IMPLEMENTATION
#include "clay.h"

#include <stdio.h>
#include <stdlib.h>

static int failures;

static void error(Clay_ErrorData data)
{
    fprintf(stderr, "clay: %.*s\n", (int)data.errorText.length,
            data.errorText.chars);
    exit(1);
}

static int32_t find_command(Clay_RenderCommandArray commands, uint32_t id,
                            Clay_RenderCommandType type)
{
    for (int32_t i = 0; i < commands.length; ++i) {
        const Clay_RenderCommand *command = &commands.internalArray[i];
        if (command->id == id && command->commandType == type) return i;
    }
    return -1;
}

static int32_t count_commands(Clay_RenderCommandArray commands,
                              Clay_RenderCommandType type)
{
    int32_t count = 0;
    for (int32_t i = 0; i < commands.length; ++i)
        if (commands.internalArray[i].commandType == type) ++count;
    return count;
}

static void expect_region(Clay_RenderCommandArray commands, int32_t index,
                          Clay_RenderCommandType type, uint32_t id,
                          uint32_t layer, Clay_BoundingBox box)
{
    if (index < 0) {
        fprintf(stderr, "region type %d for %08x missing\n", type, id);
        ++failures;
        return;
    }
    const Clay_RenderCommand *command = &commands.internalArray[index];
    if (command->commandType != type || command->id != id ||
        command->layerId != layer || command->boundingBox.x != box.x ||
        command->boundingBox.y != box.y ||
        command->boundingBox.width != box.width ||
        command->boundingBox.height != box.height) {
        fprintf(stderr, "region type %d for %08x: wrong type, id, layer or box\n",
                type, id);
        ++failures;
    }
}

int main(void)
{
    uint32_t size = Clay_MinMemorySize();
    Clay_Arena arena = Clay_CreateArenaWithCapacityAndMemory(size, malloc(size));
    Clay_Initialize(arena, (Clay_Dimensions){ 720, 480 },
                    (Clay_ErrorHandler){ error, 0 });

    Clay_ElementId page = CLAY_ID("page"), parent = CLAY_ID("parent");
    Clay_ElementId clipped = CLAY_ID("clipped"), inner = CLAY_ID("inner");
    Clay_ElementId culled = CLAY_ID("culled"), layered = CLAY_ID("layered");
    Clay_ElementId culled_layer = CLAY_ID("culled-layer");
    Clay_Color gray = { 128, 128, 128, 255 };

    Clay_BeginLayout();
    CLAY(page, { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } } }) {
        CLAY(parent, { .layout = { .sizing = { CLAY_SIZING_FIXED(300), CLAY_SIZING_FIXED(120) },
                                   .padding = CLAY_PADDING_ALL(10) },
                       .layer = true }) {
            CLAY(clipped, { .layout = { .sizing = { CLAY_SIZING_FIXED(200), CLAY_SIZING_FIXED(80) } },
                            .backgroundColor = gray,
                            .clip = { .horizontal = true },
                            .interactive = true,
                            .focusable = true }) {
                CLAY(inner, { .layout = { .sizing = { CLAY_SIZING_FIXED(250), CLAY_SIZING_FIXED(20) } },
                              .backgroundColor = gray }) {}
            }
        }
        CLAY(layered, { .layout = { .sizing = { CLAY_SIZING_FIXED(50), CLAY_SIZING_FIXED(40) } },
                        .backgroundColor = gray,
                        .layer = true }) {}
        CLAY(culled, { .layout = { .sizing = { CLAY_SIZING_FIXED(100), CLAY_SIZING_FIXED(100) } },
                       .backgroundColor = gray,
                       .interactive = true,
                       .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .offset = { 0, 600 } } }) {}
        CLAY(culled_layer, { .layout = { .sizing = { CLAY_SIZING_FIXED(100), CLAY_SIZING_FIXED(100) } },
                             .backgroundColor = gray,
                             .layer = true,
                             .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .offset = { 0, 600 } } }) {}
    }
    Clay_RenderCommandArray commands = Clay_EndLayout(0.0f);

    /* The clipped element's scissor starts before its rectangle, then its
     * regions follow in hit, focus order, all before its child. */
    int32_t scissor = find_command(commands, clipped.id, CLAY_RENDER_COMMAND_TYPE_SCISSOR_START);
    int32_t rectangle = find_command(commands, clipped.id, CLAY_RENDER_COMMAND_TYPE_RECTANGLE);
    int32_t hit = find_command(commands, clipped.id, CLAY_RENDER_COMMAND_TYPE_HIT_REGION);
    int32_t focus = find_command(commands, clipped.id, CLAY_RENDER_COMMAND_TYPE_FOCUS_REGION);
    int32_t child = find_command(commands, inner.id, CLAY_RENDER_COMMAND_TYPE_RECTANGLE);
    if (!(scissor >= 0 && scissor < rectangle && rectangle + 1 == hit &&
          hit + 1 == focus && focus < child)) {
        fprintf(stderr, "clipped regions out of order: scissor %d rectangle %d hit %d focus %d child %d\n",
                scissor, rectangle, hit, focus, child);
        ++failures;
    }

    /* The clipped element is at (10, 10) inside the layer's padding. Its
     * regions carry the parent's id as layerId. */
    Clay_BoundingBox clipped_box = { 10, 10, 200, 80 };
    expect_region(commands, hit, CLAY_RENDER_COMMAND_TYPE_HIT_REGION,
                  clipped.id, parent.id, clipped_box);
    expect_region(commands, focus, CLAY_RENDER_COMMAND_TYPE_FOCUS_REGION,
                  clipped.id, parent.id, clipped_box);

    /* Only the clipped element has regions: the culled element emits nothing. */
    if (count_commands(commands, CLAY_RENDER_COMMAND_TYPE_HIT_REGION) != 1 ||
        count_commands(commands, CLAY_RENDER_COMMAND_TYPE_FOCUS_REGION) != 1) {
        fprintf(stderr, "expected one hit region and one focus region\n");
        ++failures;
    }
    for (int32_t i = 0; i < commands.length; ++i) {
        if (commands.internalArray[i].id == culled.id) {
            fprintf(stderr, "offscreen element emitted a command\n");
            ++failures;
        }
    }

    /* The layered element's LAYER command precedes its rectangle; both carry
     * its id as layerId and its box. */
    int32_t marker = find_command(commands, layered.id, CLAY_RENDER_COMMAND_TYPE_LAYER);
    int32_t layered_rectangle = find_command(commands, layered.id, CLAY_RENDER_COMMAND_TYPE_RECTANGLE);
    Clay_BoundingBox layered_box = { 300, 0, 50, 40 };
    if (!(marker >= 0 && marker < layered_rectangle)) {
        fprintf(stderr, "layer marker %d not before its rectangle %d\n",
                marker, layered_rectangle);
        ++failures;
    }
    expect_region(commands, marker, CLAY_RENDER_COMMAND_TYPE_LAYER,
                  layered.id, layered.id, layered_box);
    expect_region(commands, layered_rectangle, CLAY_RENDER_COMMAND_TYPE_RECTANGLE,
                  layered.id, layered.id, layered_box);

    /* A layer element is never culled: the offscreen one still emits its
     * marker. The three layer elements (parent, layered, culled-layer) emit
     * three markers. */
    if (find_command(commands, culled_layer.id, CLAY_RENDER_COMMAND_TYPE_LAYER) < 0) {
        fprintf(stderr, "offscreen layer element emitted no LAYER command\n");
        ++failures;
    }
    if (count_commands(commands, CLAY_RENDER_COMMAND_TYPE_LAYER) != 3) {
        fprintf(stderr, "expected three LAYER commands\n");
        ++failures;
    }
    return failures != 0;
}
