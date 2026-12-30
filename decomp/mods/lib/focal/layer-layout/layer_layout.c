/* Layout: Clay passes converted into layer display lists. The contract is in
 * include/focal_layer_layout.h. */
#include "focal_layer_layout.h"
#include "x70_glyphs.h"
#include "x70_clay.h"

#include <string.h>

/* Layers one pass may declare, its root included. A pass keeps its table on
 * the stack of the run that lays it out. */
char Focal_LayerLayout_pixelBorder;

#define PASS_LAYERS 32

/* Clay's built-in defaults, restored after a layout sets its own limits. The
 * values match focalized-ui/row_cells.c, which sets them the same way. */
#define CLAY_DEFAULT_ELEMENTS 8192
#define CLAY_DEFAULT_MEASURE_WORDS 16384

/* The memo store in words; struct Focal_LayerMemo's props_at and props_size
 * are 12-bit fields. */
#define STORE_WORDS (FOCAL_LAYER_MEMO_STORE_BYTES / 4u)
#if STORE_WORDS > 4096u || FOCAL_LAYER_PROPS_BYTES > 4095u
#error "struct Focal_LayerMemo cannot address the memo store"
#endif

/* Values of layout->error. */
enum {
    /* Clay reported an error: element or text measurement capacity. */
    LAYOUT_ERROR_CLAY = 1,
    /* The display-list arena or its text is full, or a value does not fit an
     * item field. */
    LAYOUT_ERROR_ARENA,
    /* The layer table is full, or a pass declares more than PASS_LAYERS. */
    LAYOUT_ERROR_TREE,
    /* A run inside a pass, or of a layer that is not in the tree. */
    LAYOUT_ERROR_MISUSE,
    /* The memo props arena or the memo store is full. */
    LAYOUT_ERROR_PROPS,
};

/* A layer one pass declares. Entry 0 is the pass root. */
struct declared {
    uint32_t id;
    uint8_t parent;  /* entry of the parent layer */
    uint8_t root;    /* 0 inline, 1 root component, 2 retained subtree */
    uint8_t added;   /* added to the tree by this pass */
    uint8_t has_box; /* its element was found among the commands */
    uint8_t masks;   /* its element clips (a scissor carries its id) */
    uint8_t hits;    /* its list has a HIT item */
    uint8_t opaque;  /* its own rectangle is opaque with square corners */
    /* Its list has a text command (Clay measured it during this pass). */
    uint8_t has_text;
    /* Its text was measured with estimated advances: lay it out again once
     * the glyphs arrive. */
    uint8_t estimates;
    /* A root laid out on each pass that declares it. */
    uint8_t every_pass;
    uint16_t index;  /* tree slot */
    Clay_BoundingBox box;        /* element box, in the pass's coordinates */
    int32_t command_first, command_end;
    float old_width, old_height; /* frame size before this pass */
    /* The sublayer's props size, component, props and the environment
     * current where it was declared, for root entries. */
    uint32_t props_size;
    Focal_LayerComponent component;
    const void *props;
    const void *environment;
    struct Focal_DLSpan span;
};

struct pass_allocation {
    struct pass_allocation *next;
    /* Keep the payload aligned for caller-owned structures. */
    uint64_t alignment;
};

struct pass {
    struct pass_allocation *allocations;
    struct Focal_LayerLayout *layout;
    struct declared layers[PASS_LAYERS];
    unsigned int count;
    unsigned int stack[PASS_LAYERS]; /* open declarations, root first */
    unsigned int depth;
    int failed;                      /* error raised during the Clay pass */
    /* The pass running its roots that this pass's run_roots nests in. */
    struct pass *rooting_outer;
};

/* The pass whose component is running. Declarations reach their pass here,
 * because the declaration macros take no layout. */
static struct pass *current_pass;
/* The innermost pass running its roots: its roots, and those of the passes
 * it nests in, keep their memo store bytes while they run. */
static struct pass *rooting;
/* Whether a Clay pass is between Clay_BeginLayout and Clay_EndLayout. */
static int clay_busy;

struct custom_data {
    Focal_LayerPaint paint;
    const void *payload;
    uint32_t drawer, size;
};

/* A per-pass gradient copy, its colors packed as display list colors. */
struct packed_gradient {
    uint32_t from, to, flags;
};
/* The last Clay error, for native probes and service reads. */
volatile int Focal_LayerLayout_clayErrorType = -1, Focal_LayerLayout_clayFirstErrorType = -1;

static void clay_error(Clay_ErrorData data)
{
    struct Focal_LayerLayout *layout = data.userData;
    if (Focal_LayerLayout_clayFirstErrorType < 0) Focal_LayerLayout_clayFirstErrorType = (int)data.errorType;
    Focal_LayerLayout_clayErrorType = (int)data.errorType;
    if (layout) layout->error = LAYOUT_ERROR_CLAY;
    if (current_pass) current_pass->failed = LAYOUT_ERROR_CLAY;
}

/* FNV-1a over the bytes of a props struct. Props are aligned structures, so
 * the bulk is hashed a word at a time. */
uint32_t Focal_LayerLayout_propsHash(const void *bytes, uint32_t size)
{
    const unsigned char *p;
    const uint32_t *words = bytes;
    uint32_t hash = 2166136261u;
    while (size >= 4) {
        hash = (hash ^ *words++) * 16777619u;
        size -= 4;
    }
    p = (const unsigned char *)words;
    while (size--) hash = (hash ^ *p++) * 16777619u;
    return hash;
}

/* Clay's limits are global while no context is current. */
static void set_clay_limits(uint32_t max_elements)
{
    Clay_SetMaxElementCount((int32_t)max_elements);
    Clay_SetMaxMeasureTextCacheWordCount((int32_t)(max_elements * 4));
}

static void restore_clay_defaults(void)
{
    Clay_SetCurrentContext(0);
    Clay_SetMaxElementCount(CLAY_DEFAULT_ELEMENTS);
    Clay_SetMaxMeasureTextCacheWordCount(CLAY_DEFAULT_MEASURE_WORDS);
}

static uint32_t clay_bytes(uint32_t max_elements)
{
    Clay_Context *previous = Clay_GetCurrentContext();
    uint32_t bytes;
    Clay_SetCurrentContext(0);
    set_clay_limits(max_elements);
    bytes = Clay_MinMemorySize();
    restore_clay_defaults();
    Clay_SetCurrentContext(previous);
    return (bytes + 7u) & ~7u;
}

/* Clay's memory, then the memo props arena and memo store. */
uint32_t Focal_LayerLayout_memorySize(uint32_t max_elements)
{
    uint32_t bytes = clay_bytes(max_elements);
    return bytes ? bytes + FOCAL_LAYER_PROPS_BYTES + STORE_WORDS * 4u : 0;
}

int Focal_LayerLayout_init(struct Focal_LayerLayout *layout,
                          struct Focal_LayerTree *tree, void *clay_memory,
                          uint32_t max_elements, struct Focal_LayerMemo *roots,
                          const struct Focal_LayerLayoutHooks *hooks)
{
    Clay_Context *previous = Clay_GetCurrentContext();
    uint32_t bytes;
    Clay_Context *context;
    if (!clay_memory || !roots || !hooks) return -1;
    bytes = clay_bytes(max_elements);
    if (!bytes) return -1;
    Clay_SetCurrentContext(0);
    set_clay_limits(max_elements);
    context = Clay_Initialize(
        Clay_CreateArenaWithCapacityAndMemory(bytes, clay_memory),
        (Clay_Dimensions){1.0f, 1.0f}, (Clay_ErrorHandler){clay_error, layout});
    restore_clay_defaults();
    Clay_SetCurrentContext(previous);
    if (!context) return -1;
    memset(layout, 0, sizeof *layout);
    layout->clay = context;
    layout->clay_memory = clay_memory;
    layout->tree = tree;
    layout->hooks = *hooks;
    layout->roots = roots;
    layout->running = FOCAL_LAYER_NONE;
    layout->props_arena = (unsigned char *)clay_memory + bytes;
    layout->memo_store = layout->props_arena + FOCAL_LAYER_PROPS_BYTES;
    return 0;
}

void Focal_LayerLayout_setAllocator(struct Focal_LayerLayout *layout,
                                   void *(*allocate)(unsigned int), void (*release)(void *))
{
    layout->allocate = allocate;
    layout->release = release;
}

static void release_allocations(struct pass *pass)
{
    while (pass->allocations) {
        struct pass_allocation *allocation = pass->allocations;
        pass->allocations = allocation->next;
        pass->layout->release(allocation);
    }
}

void Focal_LayerLayout_beginFrame(struct Focal_LayerLayout *layout)
{
    layout->laid_out = 0;
}

/* Clamp to a byte, rounding to nearest. */
static uint8_t clamp_byte(float value)
{
    if (!(value > 0.0f)) return 0;
    if (value >= 255.0f) return 255;
    return (uint8_t)(value + 0.5f);
}

static uint32_t pack_color(Clay_Color color)
{
    return (uint32_t)clamp_byte(color.r) | (uint32_t)clamp_byte(color.g) << 8 |
        (uint32_t)clamp_byte(color.b) << 16 | (uint32_t)clamp_byte(color.a) << 24;
}

static uint32_t pack_radii(const Clay_CornerRadius *radius)
{
    return (uint32_t)clamp_byte(radius->topLeft) |
        (uint32_t)clamp_byte(radius->topRight) << 8 |
        (uint32_t)clamp_byte(radius->bottomLeft) << 16 |
        (uint32_t)clamp_byte(radius->bottomRight) << 24;
}

/* Whole 1/8 pixel units, rounded to nearest; false when they do not fit. */
static int eighths(float pixels, int *out)
{
    float units = pixels * FOCAL_DL_SUBPIXEL;
    if (!(units > -32768.0f && units < 32767.0f)) return 0;
    *out = (int)(units >= 0.0f ? units + 0.5f : units - 0.5f);
    return 1;
}

/* The list being written for one layer. */
struct conv {
    struct pass *pass;
    unsigned int entry;
    uint32_t own;            /* the layer's element id */
    Clay_BoundingBox origin; /* the layer element's box */
    struct Focal_DLWriter writer;
    int failed;              /* a value did not fit an item field */
    int has_image;
    uint32_t image;          /* element of the last IMAGE: its RECTANGLE is skipped */
    /* Right edges of the open clips, innermost last, for fitting text. */
    float clip_right[8];
    unsigned int clips;
};

/* Set an item's box from `box`, relative to the layer element's box. */
static int place(struct conv *conv, struct Focal_DLItem *item,
                 const Clay_BoundingBox *box)
{
    int x0, y0, x1, y1;
    if (!eighths(box->x - conv->origin.x, &x0) ||
        !eighths(box->y - conv->origin.y, &y0) ||
        !eighths(box->x + box->width - conv->origin.x, &x1) ||
        !eighths(box->y + box->height - conv->origin.y, &y1) ||
        x1 - x0 > 32767 || y1 - y0 > 32767) {
        conv->failed = 1;
        return 0;
    }
    item->x = (int16_t)x0;
    item->y = (int16_t)y0;
    item->w = (int16_t)(x1 - x0);
    item->h = (int16_t)(y1 - y0);
    return 1;
}

/* Append an item of `op` for `box` (NULL: no box) in `rgba`, and return it, or
 * 0 when it does not fit. */
static struct Focal_DLItem *put(struct conv *conv, enum Focal_DLOp op,
                               const Clay_BoundingBox *box, uint32_t rgba)
{
    struct Focal_DLItem *item = Focal_DL_write(&conv->writer, op);
    if (!item) return 0;
    if (box && !place(conv, item, box)) return 0;
    item->rgba = rgba;
    return item;
}

struct Focal_LayerPainter {
    struct conv *conv;
    Clay_BoundingBox box;
    unsigned int in_frame;
};

void Focal_LayerPainter_fill(struct Focal_LayerPainter *painter, Clay_BoundingBox local_box,
                             Clay_Color from, Clay_Color to, int across)
{
    struct conv *conv = painter->conv;
    if (conv->failed || conv->writer.overflow) return;
    const uint32_t first = pack_color(from), last = pack_color(to);
    local_box.x += painter->box.x;
    local_box.y += painter->box.y;
    struct Focal_DLItem *item = put(conv, first == last ? FOCAL_DL_RECT : FOCAL_DL_GRADIENT,
                                    &local_box, first);
    if (!item) return;
    if (first != last) {
        item->arg = last;
        item->c = across ? FOCAL_DL_GRADIENT_ACROSS : 0;
    }
    if (painter->in_frame) item->op |= FOCAL_DL_IN_FRAME;
}

void Focal_LayerPainter_custom(struct Focal_LayerPainter *painter, uint32_t drawer,
                               const void *payload, uint32_t size)
{
    struct conv *conv = painter->conv;
    if (conv->failed || conv->writer.overflow) return;
    struct Focal_DLItem *item = Focal_DL_writeCustom(&conv->writer, drawer, payload, size);
    if (!item || !place(conv, item, &painter->box)) return;
    if (painter->in_frame) item->op |= FOCAL_DL_IN_FRAME;
}

void Focal_LayerPainter_roundedFill(struct Focal_LayerPainter *painter, Clay_Color fill,
                                    Clay_CornerRadius corners)
{
    struct conv *conv = painter->conv;
    if (conv->failed || conv->writer.overflow) return;
    struct Focal_DLItem *item = put(conv, FOCAL_DL_RECT, &painter->box, pack_color(fill));
    if (!item) return;
    item->arg = pack_radii(&corners);
    if (painter->in_frame) item->op |= FOCAL_DL_IN_FRAME;
}

/* The entry of the declared sublayer of `parent` with element id `id`, or 0. */
static unsigned int declared_child(const struct pass *pass, unsigned int parent,
                                   uint32_t id)
{
    unsigned int entry;
    for (entry = 1; entry < pass->count; ++entry) {
        const struct declared *d = &pass->layers[entry];
        if (d->id == id && d->parent == parent) return entry;
    }
    return 0;
}

/* Levels measured after the estimated one before taking the most condensed:
 * a text whose width does not follow its cell width (stock's logo glyphs)
 * fits at no level. */
#define FIT_MEASURED_LEVELS 2u

/* Fitting text condenses in steps of this many 32nds of its size, so a
 * screen draws a few shared levels instead of one atlas entry per glyph per
 * label (see layer_layout.h); 0 measures every level from the weakest. */
unsigned int Focal_LayerLayout_fitStep;

/* Fitting text that no condense level fits (glyphs whose width does not
 * follow their cell's: stock's pictures) is drawn at a smaller size
 * instead, not below this many 32nds of its own (see layer_layout.h); 0
 * leaves it at the most condensed level. */
unsigned int Focal_LayerLayout_fitShrink;
struct Focal_LayerLayoutFits Focal_LayerLayout_fits;

/* The font of fitting text `c` (X70_FONT_FIT): condensed until it fits
 * `available` pixels, or fully condensed when it cannot. With a fit shrink,
 * text that no measured level fits keeps its font and gets the size its
 * width fits at in `*shrunk` (its glyphs scale with their height), when
 * that is no less than the floor. With a fit step,
 * the first shared level that fits: the start is the level cell widths scale
 * the text's width to, so the levels in between are never measured (a
 * measure wants its glyphs rasterized); the measure confirms it. */
static unsigned int fitted_font(const struct conv *conv, const Clay_RenderCommand *c,
                                float available, unsigned int *shrunk)
{
    const Clay_TextRenderData *data = &c->renderData.text;
    const struct Focal_LayerLayoutHooks *hooks = &conv->pass->layout->hooks;
    Clay_TextElementConfig config = {.fontId = data->fontId, .fontSize = data->fontSize,
        .letterSpacing = data->letterSpacing, .wrapMode = CLAY_TEXT_WRAP_NONE};
    unsigned int condense = X70_FONT_CONDENSE(data->fontId), measured = 0;
    unsigned int step = Focal_LayerLayout_fitStep;
    /* Clay leaves the last letter spacing out of a text's box, but the glyphs
     * advance past it: fit the pen's end, which is what draws past the clip. */
    float width = c->boundingBox.width + (float)data->letterSpacing;
    if (width <= available + 0.5f || !hooks->measure) return data->fontId;
    if (!step) {
        while (condense < X70_FONT_CONDENSE_MAX) {
            config.fontId = (uint16_t)X70_FONT_CONDENSED(data->fontId, ++condense);
            if (hooks->measure(data->stringContents, &config, hooks->measure_context).width <=
                available + 0.5f) break;
        }
        return config.fontId;
    }
    if (condense < X70_FONT_CONDENSE_MAX && data->fontSize > 1) {
        unsigned int size = data->fontSize, glyphs = 0;
        const unsigned char *text = (const unsigned char *)data->stringContents.chars;
        for (int32_t i = 0; i < data->stringContents.length; ++i) glyphs += (text[i] & 0xc0u) != 0x80u;
        float spacing = (float)data->letterSpacing * (float)glyphs;
        float ink = width - spacing;
        float from = (float)(size - (size * condense + 16u) / 32u);
        while (condense < X70_FONT_CONDENSE_MAX) {
            unsigned int cell = size - (size * condense + 16u) / 32u;
            if (condense != X70_FONT_CONDENSE(data->fontId) &&
                ink * (float)cell / from + spacing <= available) break;
            condense = (condense / step + 1u) * step;
        }
    } else condense = X70_FONT_CONDENSE_MAX;
    while (condense < X70_FONT_CONDENSE_MAX && measured++ < FIT_MEASURED_LEVELS) {
        config.fontId = (uint16_t)X70_FONT_CONDENSED(data->fontId, condense);
        if (hooks->measure(data->stringContents, &config, hooks->measure_context).width <=
            available + 0.5f) return config.fontId;
        condense += step;
    }
    if (Focal_LayerLayout_fitShrink && data->fontSize > 1) {
        const unsigned int size = data->fontSize;
        const unsigned int floor = (size * Focal_LayerLayout_fitShrink + 31u) / 32u;
        unsigned int smaller = (unsigned int)((float)size * available / width), tries = 0;
        if (smaller >= size) smaller = size - 1u;
        config.fontId = data->fontId;
        for (; smaller >= floor && smaller && tries < FIT_MEASURED_LEVELS; --smaller, ++tries) {
            config.fontSize = (uint16_t)smaller;
            if (hooks->measure(data->stringContents, &config, hooks->measure_context).width <=
                available + 0.5f) {
                *shrunk = smaller;
                ++Focal_LayerLayout_fits.shrunk;
                return data->fontId;
            }
        }
    }
    ++Focal_LayerLayout_fits.unfitted;
    return X70_FONT_CONDENSED(data->fontId, X70_FONT_CONDENSE_MAX);
}

/* One Clay command of the layer `conv` writes. Commands of other layers are
 * skipped, and so are deeper layers' markers. */
static void emit_command(struct conv *conv, const Clay_RenderCommand *c)
{
    struct Focal_DLItem *item;
    unsigned int child;

    if (c->commandType == CLAY_RENDER_COMMAND_TYPE_LAYER) {
        /* A direct sublayer, inline or root, is drawn at its marker. */
        child = c->id == conv->own ? 0 :
            declared_child(conv->pass, conv->entry, c->id);
        if (child) {
            item = Focal_DL_write(&conv->writer, FOCAL_DL_SUBLAYER);
            if (item) item->arg = conv->pass->layers[child].index;
        }
        return;
    }
    /* Elements floating at Clay's root sit outside every layer element
     * (layerId 0); they belong to the pass's own layer. */
    if ((c->layerId ? c->layerId : conv->pass->layers[0].id) != conv->own) return;
    switch (c->commandType) {
    case CLAY_RENDER_COMMAND_TYPE_RECTANGLE:
        /* An element's image is drawn in place of its rectangle; the image's
         * backgroundColor is its tint. */
        if (conv->has_image && conv->image == c->id) return;
        item = put(conv, FOCAL_DL_RECT, &c->boundingBox,
                   pack_color(c->renderData.rectangle.backgroundColor));
        if (item) {
            item->arg = pack_radii(&c->renderData.rectangle.cornerRadius);
            if (c->id == conv->own) {
                item->op |= FOCAL_DL_IN_FRAME;
                /* Core Animation's opaque: the layer's own background
                 * paints every pixel of its frame. */
                conv->pass->layers[conv->entry].opaque =
                    !item->arg && (item->rgba >> 24) == 255u;
            }
        }
        return;
    case CLAY_RENDER_COMMAND_TYPE_BORDER: {
        const Clay_BorderRenderData *data = &c->renderData.border;
        item = put(conv, FOCAL_DL_BORDER, &c->boundingBox, pack_color(data->color));
        if (item) {
            const float radii[4] = {data->cornerRadius.topLeft, data->cornerRadius.topRight,
                                    data->cornerRadius.bottomLeft, data->cornerRadius.bottomRight};
            item->arg = (uint32_t)clamp_byte((float)data->width.left) |
                (uint32_t)clamp_byte((float)data->width.right) << 8 |
                (uint32_t)clamp_byte((float)data->width.top) << 16 |
                (uint32_t)clamp_byte((float)data->width.bottom) << 24;
            if (c->userData == &Focal_LayerLayout_pixelBorder) item->c = FOCAL_DL_PIXEL_BORDER;
            /* One radius for the rounded corners: the largest. */
            for (unsigned int i = 0; i < 4; ++i) {
                uint8_t radius = clamp_byte(radii[i]);
                if (!radius) continue;
                if (radius > item->a) item->a = radius;
                item->b |= (uint8_t)(1u << i);
            }
            if (c->id == conv->own) item->op |= FOCAL_DL_IN_FRAME;
        }
        return;
    }
    case CLAY_RENDER_COMMAND_TYPE_TEXT: {
        const Clay_TextRenderData *data = &c->renderData.text;
        int32_t length = data->stringContents.length;
        int spacing = data->letterSpacing > 127 ? 127 : data->letterSpacing;
        if (length < 0) length = 0;
        item = Focal_DL_writeText(&conv->writer, data->stringContents.chars,
                                 (uint32_t)length);
        unsigned int size = data->fontSize;
        if (!item || !place(conv, item, &c->boundingBox)) return;
        item->rgba = pack_color(data->textColor);
        item->a = clamp_byte((float)((data->fontId & X70_FONT_FIT) && conv->clips ?
            fitted_font(conv, c, conv->clip_right[conv->clips < 8 ? conv->clips - 1 : 7] - c->boundingBox.x, &size) :
            data->fontId));
        /* Shrunk text keeps the middle of its line (places are in eighths). */
        if (size != data->fontSize) item->y = (int16_t)(item->y + (int)(data->fontSize - size) * 4);
        item->b = clamp_byte((float)size);
        item->c = (uint8_t)(int8_t)spacing;
        return;
    }
    case CLAY_RENDER_COMMAND_TYPE_IMAGE:
        item = put(conv, FOCAL_DL_IMAGE, &c->boundingBox,
                   pack_color(c->renderData.image.backgroundColor));
        if (item) {
            item->arg = (uint32_t)(uintptr_t)c->renderData.image.imageData;
            /* A component asks for a stock place's colors with a paint-set
             * number in the element's user data. */
            item->a = item->arg ? (uint8_t)(uintptr_t)c->userData : 0;
        }
        conv->has_image = item != 0;
        conv->image = c->id;
        return;
    case CLAY_RENDER_COMMAND_TYPE_CUSTOM: {
        uintptr_t data = (uintptr_t)c->renderData.custom.customData;
        if ((data & 3u) == 3u) {
            const struct packed_gradient *gradient =
                (const struct packed_gradient *)(data & ~(uintptr_t)3u);
            item = put(conv, FOCAL_DL_GRADIENT, &c->boundingBox, gradient->from);
            if (item) {
                item->arg = gradient->to;
                item->c = (uint8_t)gradient->flags;
                if (c->id == conv->own) item->op |= FOCAL_DL_IN_FRAME;
            }
            return;
        }
        if ((data & 3u) == 2u) {
            const struct Focal_LayerGradient *gradient =
                (const struct Focal_LayerGradient *)(data & ~(uintptr_t)3u);
            item = put(conv, FOCAL_DL_GRADIENT, &c->boundingBox, pack_color(gradient->from));
            if (item) {
                item->arg = pack_color(gradient->to);
                item->c = gradient->across ? (uint8_t)FOCAL_DL_GRADIENT_ACROSS : 0u;
                if (c->id == conv->own) item->op |= FOCAL_DL_IN_FRAME;
            }
            return;
        }
        if (data & 1u) {
            const struct custom_data *custom = (const struct custom_data *)(data & ~(uintptr_t)1u);
            struct Focal_LayerPainter painter = {conv, c->boundingBox, c->id == conv->own};
            if (custom->paint)
                custom->paint(&painter, custom->payload);
            else
                Focal_LayerPainter_custom(&painter, custom->drawer, custom->payload, custom->size);
            return;
        }
        const struct Focal_LayerShadow *shadow = c->renderData.custom.customData;
        if (!shadow) return;
        Clay_BoundingBox box = c->boundingBox;
        box.x -= shadow->spread;
        box.y -= shadow->spread;
        box.width += 2 * shadow->spread;
        box.height += 2 * shadow->spread;
        item = put(conv, FOCAL_DL_SHADOW, &box, pack_color(shadow->color));
        if (item) {
            item->a = clamp_byte((float)shadow->radius);
            item->arg = (uint32_t)(int32_t)shadow->offset_y;
        }
        return;
    }
    case CLAY_RENDER_COMMAND_TYPE_SCISSOR_START: {
        float right = c->boundingBox.x + c->boundingBox.width;
        put(conv, FOCAL_DL_CLIP_PUSH, &c->boundingBox, 0);
        if (conv->clips && conv->clip_right[conv->clips < 8 ? conv->clips - 1 : 7] < right)
            right = conv->clip_right[conv->clips < 8 ? conv->clips - 1 : 7];
        if (conv->clips < sizeof conv->clip_right / sizeof conv->clip_right[0])
            conv->clip_right[conv->clips] = right;
        ++conv->clips;
        return;
    }
    case CLAY_RENDER_COMMAND_TYPE_SCISSOR_END:
        put(conv, FOCAL_DL_CLIP_POP, 0, 0);
        if (conv->clips) --conv->clips;
        return;
    case CLAY_RENDER_COMMAND_TYPE_HIT_REGION:
        item = put(conv, FOCAL_DL_HIT, &c->boundingBox, 0);
        if (item) {
            item->arg = c->id;
            conv->pass->layers[conv->entry].hits = 1;
        }
        return;
    case CLAY_RENDER_COMMAND_TYPE_FOCUS_REGION:
        item = put(conv, FOCAL_DL_FOCUS, &c->boundingBox, 0);
        if (item) item->arg = c->id;
        return;
    default:
        return;
    }
}

/* Write entry `entry`'s list into the arena. Returns 0, or the error code;
 * nothing is published until every layer of the pass converts. */
static int convert_layer(struct pass *pass, unsigned int entry,
                         Clay_RenderCommandArray commands)
{
    struct declared *d = &pass->layers[entry];
    struct Focal_DLSpan span;
    struct conv conv;
    int32_t i;

    memset(&conv, 0, sizeof conv);
    conv.pass = pass;
    conv.entry = entry;
    conv.own = d->id;
    conv.origin = d->box;
    Focal_DLWriter_begin(&conv.writer, pass->layout->tree->arena);
    {
        const struct Focal_LayerLayoutHooks *hooks = &pass->layout->hooks;
        const int before = hooks->estimated ?
            hooks->estimated(hooks->measure_context) : 0;
        for (i = d->command_first; i < d->command_end; ++i)
            emit_command(&conv, &commands.internalArray[i]);
        if (hooks->estimated && hooks->estimated(hooks->measure_context) != before)
            d->estimates = 1;
    }
    if (conv.failed || Focal_DLWriter_end(&conv.writer, &span))
        return LAYOUT_ERROR_ARENA;
    d->span = span;
    return 0;
}

/* Give every declared layer its tree slot: a layer with its id under the same
 * parent keeps its slot and properties, and any other is added. */
static int resolve(struct pass *pass)
{
    struct Focal_LayerTree *tree = pass->layout->tree;
    unsigned int entry;
    for (entry = 1; entry < pass->count; ++entry) {
        struct declared *d = &pass->layers[entry];
        uint16_t parent = pass->layers[d->parent].index;
        uint16_t found = Focal_Layer_find(tree, d->id);
        if (found != FOCAL_LAYER_NONE && tree->layers[found].model.parent == parent) {
            d->index = found;
            d->added = 0;
            d->old_width = tree->layers[found].model.width;
            d->old_height = tree->layers[found].model.height;
            continue;
        }
        if (d->root == 2) return LAYOUT_ERROR_MISUSE;
        if (found != FOCAL_LAYER_NONE) Focal_Layer_remove(tree, found);
        d->index = Focal_Layer_add(tree, parent, d->id, FOCAL_LAYER_INLINE);
        if (d->index == FOCAL_LAYER_NONE) return LAYOUT_ERROR_TREE;
        d->added = 1;
        d->old_width = d->old_height = 0.0f;
        pass->layout->roots[d->index] = (struct Focal_LayerMemo){0};
    }
    return 0;
}

/* Undo a pass that failed before any content was published: remove the
 * layers it added, and give back its arena space. */
static void roll_back(struct pass *pass, uint32_t items, uint32_t text)
{
    struct Focal_LayerTree *tree = pass->layout->tree;
    unsigned int entry;
    for (entry = 1; entry < pass->count; ++entry) {
        const struct declared *d = &pass->layers[entry];
        /* A removed layer takes its added children with it. */
        if (d->added && !pass->layers[d->parent].added)
            Focal_Layer_remove(tree, d->index);
    }
    tree->arena->items_used = items;
    tree->arena->text_used = text;
}

/* Set each declared sublayer's frame from its element's box, relative to its
 * parent's element box, and the flags the pass decides: declared sublayers
 * draw at their items, clip when their element does, and every converted
 * layer is interactive when its list has a HIT item. */
static void apply_frames(struct pass *pass)
{
    struct Focal_LayerTree *tree = pass->layout->tree;
    unsigned int entry;
    for (entry = 0; entry < pass->count; ++entry) {
        const struct declared *d = &pass->layers[entry];
        uint16_t flags = tree->layers[d->index].model.flags, wanted = flags;
        if (entry) {
            wanted = (uint16_t)((wanted & ~FOCAL_LAYER_MASKS_TO_BOUNDS) | FOCAL_LAYER_INLINE |
                                (d->masks ? FOCAL_LAYER_MASKS_TO_BOUNDS : 0));
        }
        if (!d->root)
            wanted = (uint16_t)((wanted & ~(FOCAL_LAYER_INTERACTIVE | FOCAL_LAYER_OPAQUE)) |
                                (d->hits ? FOCAL_LAYER_INTERACTIVE : 0) |
                                (d->opaque ? FOCAL_LAYER_OPAQUE : 0));
        if (wanted != flags) Focal_Layer_setFlags(tree, d->index, wanted);
    }
    for (entry = 1; entry < pass->count; ++entry) {
        const struct declared *d = &pass->layers[entry];
        const struct declared *parent = &pass->layers[d->parent];
        Focal_Layer_setFrame(tree, d->index,
                            d->box.x - parent->box.x, d->box.y - parent->box.y,
                            d->box.width, d->box.height);
    }
}

/* The props bytes a root slot keeps, when it keeps `size` of them. */
static const unsigned char *kept_props(const struct Focal_LayerLayout *layout,
                                       const struct Focal_LayerMemo *slot,
                                       uint32_t size)
{
    if ((slot->flags & FOCAL_LAYER_MEMO_HOSTED) || slot->props_size != size) return 0;
    return layout->memo_store + slot->props_at * 4u;
}

static uint32_t store_words(uint32_t size)
{
    return (size + 3u) / 4u;
}

/* Whether a running pass declares tree slot `index` as a root. */
static int root_running(uint16_t index)
{
    const struct pass *pass;
    unsigned int entry;
    for (pass = rooting; pass; pass = pass->rooting_outer)
        for (entry = 1; entry < pass->count; ++entry)
            if (pass->layers[entry].root == 1 && pass->layers[entry].index == index)
                return 1;
    return 0;
}

/* Move the props bytes slots keep to the start of the store, in store
 * order. Slots whose layers are gone or hosted drop theirs first, so a slot
 * can never claim bytes the store has given away; with `evict`, so do roots
 * no running pass declares, which lay out once when declared again. */
static void compact_store(struct Focal_LayerLayout *layout, int evict)
{
    const struct Focal_LayerTree *tree = layout->tree;
    struct Focal_LayerMemo *roots = layout->roots;
    uint32_t used = 0, from = 0;
    uint16_t index;
    for (index = 0; index < tree->count; ++index)
        if (!tree->layers[index].model.id || (roots[index].flags & FOCAL_LAYER_MEMO_HOSTED) ||
            (evict && roots[index].props_size && !root_running(index)))
            roots[index].props_size = 0;
    for (;;) {
        uint16_t next = FOCAL_LAYER_NONE;
        for (index = 0; index < tree->count; ++index)
            if (roots[index].props_size && roots[index].props_at >= from &&
                (next == FOCAL_LAYER_NONE || roots[index].props_at < roots[next].props_at))
                next = index;
        if (next == FOCAL_LAYER_NONE) break;
        const uint32_t at = roots[next].props_at, words = store_words(roots[next].props_size);
        if (at != used)
            memmove(layout->memo_store + used * 4u, layout->memo_store + at * 4u, words * 4u);
        roots[next].props_at = used;
        used += words;
        from = at + words;
    }
    layout->store_used = used;
}

/* Give root slot `index` room for `size` props bytes in the memo store.
 * Return -1 when the roots the running passes declare do not fit. */
static int reserve_props(struct Focal_LayerLayout *layout, uint16_t index, uint32_t size)
{
    struct Focal_LayerMemo *slot = &layout->roots[index];
    const uint32_t words = store_words(size);
    slot->flags &= ~FOCAL_LAYER_MEMO_HOSTED;
    slot->props_size = 0;
    if (layout->store_used + words > STORE_WORDS) compact_store(layout, 0);
    if (layout->store_used + words > STORE_WORDS) compact_store(layout, 1);
    if (layout->store_used + words > STORE_WORDS) return -1;
    slot->props_at = layout->store_used;
    slot->props_size = size;
    layout->store_used += words;
    return 0;
}

/* Lay out each root sublayer whose props bytes, component or size changed,
 * or that is laid out on every pass, after the pass's own lists are
 * published. Return -1 if one fails; it keeps its previous content and the
 * others still run. */
static int run_roots(struct pass *pass)
{
    struct Focal_LayerLayout *layout = pass->layout;
    unsigned int entry;
    int status = 0, error = 0;
    pass->rooting_outer = rooting;
    rooting = pass;
    for (entry = 1; entry < pass->count; ++entry) {
        struct declared *d = &pass->layers[entry];
        struct Focal_LayerMemo *slot;
        const unsigned char *kept;
        int changed;
        if (d->root != 1) continue;
        slot = &layout->roots[d->index];
        kept = kept_props(layout, slot, d->props_size);
        changed = d->every_pass || slot->id != d->id || !kept ||
            slot->component != d->component || slot->environment != d->environment ||
            d->old_width != d->box.width || d->old_height != d->box.height ||
            memcmp(kept, d->props, d->props_size);
        if (!changed) continue;
        if (!kept && reserve_props(layout, d->index, d->props_size)) {
            *slot = (struct Focal_LayerMemo){0};
            status = -1;
            if (!error) error = LAYOUT_ERROR_PROPS;
            continue;
        }
        const void *environment = layout->environment;
        layout->environment = d->environment;
        int failed = Focal_LayerLayout_run(layout, d->index, d->component, d->props);
        layout->environment = environment;
        if (failed) {
            /* Lay it out again next time, whatever the props. */
            *slot = (struct Focal_LayerMemo){0};
            status = -1;
            if (!error) error = layout->error;
            continue;
        }
        /* Its own pass may have compacted the store: read where its props
         * are kept now. */
        memcpy(layout->memo_store + slot->props_at * 4u, d->props, d->props_size);
        slot->id = d->id;
        slot->component = d->component;
        slot->environment = d->environment;
        slot->flags &= ~FOCAL_LAYER_MEMO_HOSTED;
    }
    rooting = pass->rooting_outer;
    layout->error = error;
    return status;
}

static int declared_index(const struct pass *pass, uint16_t index)
{
    unsigned int entry;
    for (entry = 0; entry < pass->count; ++entry)
        if (pass->layers[entry].index == index) return 1;
    return 0;
}

/* Remove the declared (inline-flagged) sublayers a pass no longer declares.
 * Hosted sublayers belong to their owner and stay. */
static void remove_stale(struct pass *pass)
{
    struct Focal_LayerTree *tree = pass->layout->tree;
    unsigned int entry;
    for (entry = 0; entry < pass->count; ++entry) {
        /* Root components reconcile their own descendants in their pass;
         * retained roots deliberately keep all of theirs. */
        if (entry && pass->layers[entry].root) continue;
        uint16_t child = tree->layers[pass->layers[entry].index].model.first_child;
        while (child < tree->count) {
            uint16_t next = tree->layers[child].model.next_sibling;
            if ((tree->layers[child].model.flags & FOCAL_LAYER_INLINE) &&
                !declared_index(pass, child))
                Focal_Layer_remove(tree, child);
            child = next;
        }
    }
}

static void include_command(struct declared *layer, int32_t index)
{
    if (!layer->command_end) layer->command_first = index;
    layer->command_end = index + 1;
}

/* Find each element's frame and the range that can emit paint for it. A
 * floating element can extend that range past intervening sibling commands.
 * The converter still filters the commands in the range in paint order. */
static int find_boxes(struct pass *pass, Clay_RenderCommandArray commands)
{
    int32_t i;
    unsigned int entry, current = 0;
    uint32_t current_id = 0;
    for (i = 0; i < commands.length; ++i) {
        const Clay_RenderCommand *c = &commands.internalArray[i];
        if (c->commandType == CLAY_RENDER_COMMAND_TYPE_SCISSOR_START) {
            for (entry = 1; entry < pass->count; ++entry)
                if (pass->layers[entry].id == c->id) pass->layers[entry].masks = 1;
        }
        if (c->commandType == CLAY_RENDER_COMMAND_TYPE_LAYER) {
            for (entry = 0; entry < pass->count; ++entry) {
                struct declared *d = &pass->layers[entry];
                if (d->id != c->id) continue;
                if (entry) include_command(&pass->layers[d->parent], i);
                if (d->has_box) continue;
                d->box = c->boundingBox;
                d->has_box = 1;
                break;
            }
            continue;
        }
        if (current_id != c->layerId) {
            current_id = c->layerId;
            current = 0;
            while (current_id && current < pass->count && pass->layers[current].id != current_id)
                ++current;
        }
        if (current < pass->count) {
            include_command(&pass->layers[current], i);
            if (c->commandType == CLAY_RENDER_COMMAND_TYPE_TEXT)
                pass->layers[current].has_text = 1;
        }
    }
    for (entry = 0; entry < pass->count; ++entry)
        if (!pass->layers[entry].has_box) return 0;
    return 1;
}

/* The items of published layers are collected for the caller's assets. */
static void collect_pass(struct pass *pass)
{
    const struct Focal_LayerLayoutHooks *hooks = &pass->layout->hooks;
    const struct Focal_DLArena *arena = pass->layout->tree->arena;
    unsigned int entry;
    uint32_t i;
    if (!hooks->collect) return;
    for (entry = 0; entry < pass->count; ++entry) {
        const struct Focal_DLSpan *span = &pass->layers[entry].span;
        /* A collected glyph the atlas lacks is an estimate in this layer's
         * text, even when its measurement came from the cache. */
        const int before = hooks->estimated ?
            hooks->estimated(hooks->measure_context) : 0;
        for (i = 0; i < span->count; ++i) {
            const struct Focal_DLItem *item = &arena->items[span->first + i];
            if (FOCAL_DL_OP(item) == FOCAL_DL_TEXT)
                hooks->collect(item, Focal_DL_text(arena, item),
                               hooks->collect_context);
            else if (FOCAL_DL_OP(item) == FOCAL_DL_IMAGE)
                hooks->collect(item, 0, hooks->collect_context);
        }
        if (hooks->estimated && hooks->estimated(hooks->measure_context) != before)
            pass->layers[entry].estimates = 1;
    }
}

/* Painted overflow beyond its owning layer (a shadow's expanded silhouette,
 * blur and drop, or any item placed outside [0..width, 0..height] on an
 * unclipped layer, such as scrolled grid marks). Keep it in the layer's
 * damage halo so Focal_LayerTree_damage never misses pixels outside the frame. */
static float content_halo(const struct Focal_LayerTree *tree, uint16_t index,
                          const struct Focal_DLSpan *span)
{
    const struct Focal_Layer *layer = &tree->layers[index];
    if (layer->model.flags & FOCAL_LAYER_MASKS_TO_BOUNDS) return 0.0f;
    float halo = 0.0f;
    struct { float x0, y0, x1, y1; } clip_stack[8];
    unsigned clip_depth = 0;
    uint32_t i;
    for (i = 0; i < span->count; ++i) {
        const struct Focal_DLItem *item = &tree->arena->items[span->first + i];
        enum Focal_DLOp op = FOCAL_DL_OP(item);
        if (op == FOCAL_DL_CLIP_PUSH) {
            if (clip_depth < 8u) {
                float cx0 = (float)item->x / FOCAL_DL_SUBPIXEL - layer->model.bounds_origin_x;
                float cy0 = (float)item->y / FOCAL_DL_SUBPIXEL - layer->model.bounds_origin_y;
                float cx1 = (float)(item->x + item->w) / FOCAL_DL_SUBPIXEL - layer->model.bounds_origin_x;
                float cy1 = (float)(item->y + item->h) / FOCAL_DL_SUBPIXEL - layer->model.bounds_origin_y;
                if (clip_depth > 0) {
                    if (cx0 < clip_stack[clip_depth - 1].x0) cx0 = clip_stack[clip_depth - 1].x0;
                    if (cy0 < clip_stack[clip_depth - 1].y0) cy0 = clip_stack[clip_depth - 1].y0;
                    if (cx1 > clip_stack[clip_depth - 1].x1) cx1 = clip_stack[clip_depth - 1].x1;
                    if (cy1 > clip_stack[clip_depth - 1].y1) cy1 = clip_stack[clip_depth - 1].y1;
                }
                clip_stack[clip_depth].x0 = cx0;
                clip_stack[clip_depth].y0 = cy0;
                clip_stack[clip_depth].x1 = cx1;
                clip_stack[clip_depth].y1 = cy1;
            }
            ++clip_depth;
            continue;
        }
        if (op == FOCAL_DL_CLIP_POP) {
            if (clip_depth > 0) --clip_depth;
            continue;
        }
        if (!Focal_DLOp_paints(op)) continue;
        float x0 = (float)item->x / FOCAL_DL_SUBPIXEL - layer->model.bounds_origin_x;
        float y0 = (float)item->y / FOCAL_DL_SUBPIXEL - layer->model.bounds_origin_y;
        float x1 = (float)(item->x + item->w) / FOCAL_DL_SUBPIXEL - layer->model.bounds_origin_x;
        float y1 = (float)(item->y + item->h) / FOCAL_DL_SUBPIXEL - layer->model.bounds_origin_y;
        if (op == FOCAL_DL_SHADOW) {
            int32_t offset = (int32_t)item->arg;
            float pad = (float)item->a + (float)(offset < 0 ? -offset : offset);
            x0 -= pad; y0 -= pad; x1 += pad; y1 += pad;
        }
        if (clip_depth > 0) {
            const unsigned top = clip_depth <= 8u ? clip_depth - 1u : 7u;
            if (x0 < clip_stack[top].x0) x0 = clip_stack[top].x0;
            if (y0 < clip_stack[top].y0) y0 = clip_stack[top].y0;
            if (x1 > clip_stack[top].x1) x1 = clip_stack[top].x1;
            if (y1 > clip_stack[top].y1) y1 = clip_stack[top].y1;
            if (x1 <= x0 || y1 <= y0) continue;
        }
        float left = -x0;
        float top = -y0;
        float right = x1 - layer->model.width;
        float bottom = y1 - layer->model.height;
        float outside = left > top ? left : top;
        if (right > outside) outside = right;
        if (bottom > outside) outside = bottom;
        if (outside > halo) halo = outside;
    }
    return halo;
}

static int run_pass(struct Focal_LayerLayout *layout, uint16_t index,
                    Focal_LayerComponent component, const void *props);

/* A pass and the root sublayers it runs keep their memo props until it
 * returns. */
int Focal_LayerLayout_run(struct Focal_LayerLayout *layout, uint16_t index,
                         Focal_LayerComponent component, const void *props)
{
    const uint32_t mark = layout->props_used;
    const int status = run_pass(layout, index, component, props);
    layout->props_used = mark;
    return status;
}

static int run_pass(struct Focal_LayerLayout *layout, uint16_t index,
                    Focal_LayerComponent component, const void *props)
{
    struct Focal_LayerTree *tree = layout->tree;
    struct pass pass;
    struct pass *outer = current_pass;
    Clay_Context *previous = Clay_GetCurrentContext();
    Clay_RenderCommandArray commands;
    float width, height;
    uint32_t items, text;
    unsigned int entry;
    int status, estimates = layout->hooks.estimated ?
        layout->hooks.estimated(layout->hooks.measure_context) : 0;

    layout->error = 0;
    if (clay_busy || !component || index >= tree->count) {
        layout->error = LAYOUT_ERROR_MISUSE;
        return -1;
    }
    width = tree->layers[index].model.width;
    height = tree->layers[index].model.height;
    memset(&pass, 0, sizeof pass);
    pass.layout = layout;
    pass.count = 1;
    pass.depth = 1;
    pass.layers[0].id = tree->layers[index].model.id;
    pass.layers[0].index = index;

    Clay_SetCurrentContext(layout->clay);
    /* Passes are independent: one pass's elements never share the id map
     * with the previous pass's. */
    x70_clay_forget_element_ids();
    Clay_SetMeasureTextFunction(layout->hooks.measure,
                                layout->hooks.measure_context);
    Clay_SetLayoutDimensions((Clay_Dimensions){width, height});
    current_pass = &pass;
    clay_busy = 1;
    ++layout->passes;
    layout->running = index;
    if (layout->hooks.pass_begin)
        layout->hooks.pass_begin(layout, index, layout->hooks.pass_begin_context);
    Clay_BeginLayout();
    /* The layer's own element: its frame decoration is its rectangle and
     * border, and its box is the origin of the list's coordinates. */
    Clay__OpenElementWithId((Clay_ElementId){.id = pass.layers[0].id});
    Clay__ConfigureOpenElement(CLAY__CONFIG_WRAPPER(Clay_ElementDeclaration, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
        .layer = true}));
    component(props);
    Clay__CloseElement();
    commands = Clay_EndLayout(0);
    clay_busy = 0;
    layout->running = FOCAL_LAYER_NONE;
    current_pass = outer;
    Clay_SetCurrentContext(previous);

    if (pass.failed) {
        layout->error = pass.failed;
        release_allocations(&pass);
        return -1;
    }
    if (!find_boxes(&pass, commands)) {
        layout->error = LAYOUT_ERROR_CLAY;
        release_allocations(&pass);
        return -1;
    }
    /* Clay measured this pass's text before converting it: a text it measured
     * with an estimate belongs to the layers that hold text commands. */
    if (layout->hooks.estimated &&
        layout->hooks.estimated(layout->hooks.measure_context) != estimates)
        for (entry = 0; entry < pass.count; ++entry)
            if (pass.layers[entry].has_text) pass.layers[entry].estimates = 1;

    /* A root sublayer's content is its own pass's: this pass only reserves
     * its box, so its entry is neither converted nor given content here. */
    items = tree->arena->items_used;
    text = tree->arena->text_used;
    status = resolve(&pass);
    for (entry = 0; !status && entry < pass.count; ++entry)
        if (!pass.layers[entry].root)
            status = convert_layer(&pass, entry, commands);
    if (status) {
        roll_back(&pass, items, text);
        layout->error = status;
        release_allocations(&pass);
        return -1;
    }
    release_allocations(&pass);
    collect_pass(&pass);
    /* A layer whose own text was measured with estimated advances — a glyph
     * it draws is not in the atlas — is laid out again when its glyphs
     * arrive; one whose text used real metrics is not. */
    for (entry = 0; entry < pass.count; ++entry) {
        struct declared *d = &pass.layers[entry];
        if (d->root) continue;
        if (d->estimates) layout->roots[d->index].flags |= FOCAL_LAYER_MEMO_ESTIMATED;
        else layout->roots[d->index].flags &= ~FOCAL_LAYER_MEMO_ESTIMATED;
    }
    apply_frames(&pass);
    for (entry = 0; entry < pass.count; ++entry)
        if (!pass.layers[entry].root) {
            Focal_Layer_setContent(tree, pass.layers[entry].index,
                                  pass.layers[entry].span);
            Focal_Layer_setHalo(tree, pass.layers[entry].index,
                               content_halo(tree, pass.layers[entry].index, &pass.layers[entry].span));
        }
    remove_stale(&pass);
    ++layout->laid_out;
    if (layout->hooks.pass_end)
        layout->hooks.pass_end(layout, index, layout->hooks.pass_context);
    return run_roots(&pass);
}

uint16_t Focal_LayerLayout_host(struct Focal_LayerLayout *layout, uint16_t host,
                               uint32_t id, uint32_t revision, float width,
                               float height, Focal_LayerComponent component,
                               const void *props)
{
    struct Focal_LayerTree *tree = layout->tree;
    struct Focal_LayerMemo *slot;
    uint16_t index;
    float old_width, old_height, x, y;
    int changed;

    layout->error = 0;
    if (clay_busy || host >= tree->count) {
        layout->error = LAYOUT_ERROR_MISUSE;
        return FOCAL_LAYER_NONE;
    }
    index = Focal_Layer_find(tree, id);
    if (index != FOCAL_LAYER_NONE && tree->layers[index].model.parent != host) {
        layout->error = LAYOUT_ERROR_MISUSE;
        return FOCAL_LAYER_NONE;
    }
    if (index == FOCAL_LAYER_NONE) {
        index = Focal_Layer_add(tree, host, id, 0);
        if (index == FOCAL_LAYER_NONE) {
            layout->error = LAYOUT_ERROR_TREE;
            return FOCAL_LAYER_NONE;
        }
        layout->roots[index] = (struct Focal_LayerMemo){0};
    }
    old_width = tree->layers[index].model.width;
    old_height = tree->layers[index].model.height;
    x = tree->layers[index].model.frame_x;
    y = tree->layers[index].model.frame_y;
    slot = &layout->roots[index];
    changed = slot->id != id || slot->revision != revision ||
        slot->component != component || slot->environment != layout->environment ||
        old_width != width || old_height != height;
    Focal_Layer_setFrame(tree, index, x, y, width, height);
    if (changed) {
        if (Focal_LayerLayout_run(layout, index, component, props)) {
            *slot = (struct Focal_LayerMemo){0};
            return FOCAL_LAYER_NONE;
        }
        slot->id = id;
        slot->revision = revision;
        slot->component = component;
        slot->environment = layout->environment;
        slot->flags |= FOCAL_LAYER_MEMO_HOSTED;
        slot->props_size = 0;
    }
    return index;
}

/* The entry of the layer whose list holds the commands of the element
 * enclosing the open one, so a sublayer's marker is drawn in paint order with
 * its surroundings. That is the innermost open declaration, except inside an
 * element floating at Clay's root: its commands (layerId 0) belong to the
 * pass's own layer, and so does a sublayer declared in it. */
static int enclosing_entry(const struct pass *pass, unsigned int *out)
{
    const uint32_t layer = x70_clay_enclosing_layer();
    unsigned int entry;
    if (!layer) {
        *out = 0;
        return 1;
    }
    for (entry = 0; entry < pass->count; ++entry)
        if (pass->layers[entry].id == layer) {
            *out = entry;
            return 1;
        }
    return 0;
}

/* Open a declaration in the current pass under the layer that draws its
 * enclosing element; it is recorded in declaration order. */
static void declare(Clay_ElementId id, int root, uint32_t props_size,
                    int every_pass, Focal_LayerComponent component, const void *props)
{
    struct pass *pass = current_pass;
    struct declared *d;
    unsigned int entry, parent;
    if (!pass) return;
    if (pass->count == PASS_LAYERS || pass->depth == PASS_LAYERS) {
        pass->failed = LAYOUT_ERROR_TREE;
        return;
    }
    /* Every .layer element is declared, so the enclosing layer is one of the
     * pass's entries. */
    if (!enclosing_entry(pass, &parent)) {
        pass->failed = LAYOUT_ERROR_MISUSE;
        return;
    }
    entry = pass->count++;
    d = &pass->layers[entry];
    memset(d, 0, sizeof *d);
    d->id = id.id;
    d->parent = (uint8_t)parent;
    d->root = (uint8_t)root;
    d->props_size = props_size;
    d->every_pass = (uint8_t)every_pass;
    d->component = component;
    d->props = props;
    d->environment = pass->layout->environment;
    pass->stack[pass->depth++] = entry;
}

static void close_declaration(void)
{
    if (current_pass && current_pass->depth > 1) --current_pass->depth;
}

void Focal_LayerLayout_openInline(Clay_ElementId id)
{
    Clay__OpenElementWithId(id);
    declare(id, 0, 0, 0, 0, 0);
}

void Focal_LayerLayout_configureInline(Clay_ElementDeclaration config)
{
    struct pass *pass = current_pass;
    if (config.floating.attachTo == CLAY_ATTACH_TO_ROOT && pass && !pass->failed)
        pass->layers[pass->stack[pass->depth - 1]].parent = 0;
    Clay__ConfigureOpenElement(config);
}

void Focal_LayerLayout_closeInline(void)
{
    close_declaration();
}

/* A copy of a memo layer's props, kept until its declaring pass returns. */
static const void *keep_props(const void *props, uint32_t bytes)
{
    struct Focal_LayerLayout *layout = current_pass ? current_pass->layout : 0;
    uint32_t start;
    if (!layout) return props;
    start = (layout->props_used + 7u) & ~7u;
    if (start > FOCAL_LAYER_PROPS_BYTES || bytes > FOCAL_LAYER_PROPS_BYTES - start) {
        current_pass->failed = LAYOUT_ERROR_PROPS;
        return 0;
    }
    unsigned char *copy = layout->props_arena + start;
    if (bytes) memcpy(copy, props, bytes);
    layout->props_used = start + bytes;
    if (layout->props_used > layout->props_peak) layout->props_peak = layout->props_used;
    return copy;
}

static void *keep_custom(const struct custom_data *data)
{
    const void *copy = keep_props(data, sizeof *data);
    return copy ? (void *)((uintptr_t)copy | 1u) : 0;
}

void *Focal_LayerLayout_custom(uint32_t drawer, const void *payload, uint32_t size)
{
    if (!current_pass) return 0;
    if (size > FOCAL_DL_CUSTOM_PAYLOAD || (size && !payload)) {
        current_pass->failed = LAYOUT_ERROR_MISUSE;
        return 0;
    }
    const void *copy = keep_props(payload, size);
    if (!copy) return 0;
    const struct custom_data data = {.drawer = drawer, .size = size, .payload = copy};
    return keep_custom(&data);
}

void *Focal_LayerLayout_customAllocate(uint32_t drawer, uint32_t size, void **payload)
{
    if (payload) *payload = 0;
    if (!current_pass) return 0;
    struct Focal_LayerLayout *layout = current_pass->layout;
    if (!payload || size > FOCAL_DL_CUSTOM_PAYLOAD) {
        current_pass->failed = LAYOUT_ERROR_MISUSE;
        return 0;
    }
    if (!size) return Focal_LayerLayout_custom(drawer, 0, 0);
    if (!layout->allocate || !layout->release) {
        current_pass->failed = LAYOUT_ERROR_PROPS;
        return 0;
    }
    struct pass_allocation *allocation = layout->allocate(sizeof *allocation + size);
    if (!allocation) {
        current_pass->failed = LAYOUT_ERROR_PROPS;
        return 0;
    }
    allocation->next = current_pass->allocations;
    current_pass->allocations = allocation;
    const struct custom_data data = {.drawer = drawer,
                                     .size = size, .payload = allocation + 1};
    void *custom = keep_custom(&data);
    if (custom) *payload = allocation + 1;
    return custom;
}

void *Focal_LayerLayout_paint(Focal_LayerPaint paint, const void *context, uint32_t size)
{
    if (!current_pass || !paint) return 0;
    if (size && !context) {
        current_pass->failed = LAYOUT_ERROR_MISUSE;
        return 0;
    }
    const void *copy = size ? keep_props(context, size) : 0;
    if (size && !copy) return 0;
    const struct custom_data data = {.paint = paint, .payload = copy};
    return keep_custom(&data);
}

void *Focal_LayerLayout_gradient(const struct Focal_LayerGradient *gradient)
{
    return gradient ? (void *)((uintptr_t)gradient | 2u) : 0;
}

void *Focal_LayerLayout_gradientCopy(const struct Focal_LayerGradient *gradient)
{
    struct packed_gradient packed;
    const void *copy;
    if (!current_pass || !gradient) return 0;
    packed.from = pack_color(gradient->from);
    packed.to = pack_color(gradient->to);
    packed.flags = gradient->across ? FOCAL_DL_GRADIENT_ACROSS : 0u;
    copy = keep_props(&packed, sizeof packed);
    return copy ? (void *)((uintptr_t)copy | 3u) : 0;
}

void *Focal_LayerLayout_shadow(const struct Focal_LayerShadow *shadow)
{
    return current_pass && shadow ? (void *)keep_props(shadow, sizeof *shadow) : 0;
}

void Focal_LayerLayout_openMemo(Clay_ElementId id, Focal_LayerComponent component,
                                const void *props, uint32_t props_bytes,
                                int every_pass)
{
    Clay__OpenElementWithId(id);
    declare(id, 1, props_bytes, every_pass, component, keep_props(props, props_bytes));
}

void Focal_LayerLayout_closeMemo(void)
{
    close_declaration();
}

void Focal_LayerLayout_openRetained(Clay_ElementId id)
{
    Clay__OpenElementWithId(id);
    declare(id, 2, 0, 0, 0, 0);
}
