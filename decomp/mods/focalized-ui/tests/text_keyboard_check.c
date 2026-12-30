#include "assets.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "focal_layout_text.h"
#include "TextKeyboard.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "utest.h"

static int *check_result;

const char *x70_action_resource_caption(unsigned int resource, int omit_icon)
{
    (void)resource;
    (void)omit_icon;
    return "";
}

/* Structural layout checks reserve the glyph's nominal square. */
int FM_FocalRenderer_glyphBounds(unsigned int glyph, unsigned int size,
                              int *left, unsigned int *width)
{
    (void)glyph;
    *left = 0;
    *width = size;
    return 1;
}

#define LAYER_CAPACITY 64u
#define ELEMENT_CAPACITY 1024u
static struct Focal_DLItem items[4096];
static char text[8192];
static struct Focal_Layer layers[LAYER_CAPACITY];
static struct Focal_DLSpan *compact[LAYER_CAPACITY];
static struct Focal_LayerMemo roots[LAYER_CAPACITY];
static struct Focal_Owner owners[LAYER_CAPACITY];
static struct Focal_DLArena arena;
static struct Focal_LayerTree tree;
static struct Focal_UI *ui;
static void *ui_storage;
static void *layout_memory;

static void *allocate(unsigned int bytes) { return malloc(bytes); }

/* Half the font size per byte. */
static Clay_Dimensions measure(Clay_StringSlice value,
                               Clay_TextElementConfig *config, void *context)
{
    (void)context;
    return (Clay_Dimensions){value.length * config->fontSize / 2.0f,
                             config->fontSize};
}

/* What the keyboard's model was told. */
/* The app key the keyboard takes as a long press on its focused key. */
#define HOLD_KEY 3u
#define DELETE_KEY 6u
static unsigned int taps, holds, releases, buttons, places;
static int last_key = -1, last_button = -1, released_type = -1, last_place = -1;
static void model_tap(void *context, unsigned int key) { (void)context; ++taps; last_key = (int)key; }
static int model_hold(void *context, unsigned int key)
{
    (void)context;
    ++holds;
    last_key = (int)key;
    return 1;
}
static void model_release(void *context, int type) { (void)context; ++releases; released_type = type; }
static void model_button(void *context, unsigned int button)
{
    (void)context;
    ++buttons;
    last_button = (int)button;
}
static void model_place(void *context, unsigned int cursor)
{
    (void)context;
    ++places;
    last_place = (int)cursor;
}
static const struct Focal_KeyboardDelegate model = {
    .tap = model_tap, .hold = model_hold, .release = model_release, .button = model_button,
    .place = model_place};

static void keyboard_page(const void *props)
{
    FOCAL_THEME(Focalized_theme()) {
        FOCAL_TEXT_KEYBOARD(.keyboard = props, .delegate = &model, .presented = 1,
                            .hold_key = HOLD_KEY, .delete_key = DELETE_KEY);
    }
}

static void initialize(unsigned int width, unsigned int height)
{
    struct Focal_LayerLayoutHooks hooks = {
        .measure = measure,
        .pass_begin = Focal_layoutPassBegin,
    };
    layout_memory = malloc(Focal_LayerLayout_memorySize(ELEMENT_CAPACITY));
    assert(layout_memory);
    Focal_DLArena_init(&arena, items, sizeof items / sizeof items[0],
                       text, sizeof text);
    Focal_LayerTree_init(&tree, layers, LAYER_CAPACITY, &arena, compact);
    uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1u, 0);
    assert(root == 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, (float)width, (float)height);
    ui_storage = calloc(1, Focal_storageSize());
    assert(ui_storage);
    ui = Focal_create(ui_storage, Focal_storageSize());
    assert(ui);
    assert(Focal_init(ui, &tree, owners, layout_memory, ELEMENT_CAPACITY,
                      roots, &hooks) == 0);
    Focal_setAllocator(ui, allocate, free);
}

static double now_ms;

/* One frame, drawn and presented, so the presentation's motion runs. */
static void frame_keyboard(const struct Focal_Keyboard *keyboard, unsigned int revision)
{
    int *utest_result = check_result;
    now_ms += 16.0;
    ASSERT_TRUE(Focal_frame(ui, keyboard_page, keyboard, revision, now_ms) >= 0);
    const struct Focal_FramePass *pass = Focal_captureFrame(ui);
    Focal_frameDrawn(ui, pass->sequence);
    Focal_framePresented(ui, (uint32_t)now_ms);
}

static const struct Focal_GestureParams tap_params = {
    .clock_per_ms = 3000.0f,
    .pan_threshold = 17.6687f,
    .tap_movement = 17.6687f,
    .tap_max_ms = 1500.0f,
    .long_press_ms = 50.0f,
    .long_press_slop = 17.6687f,
    .content_touch_delay_ms = 150.0f,
    .velocity_previous_weight = 0.8f,
    .velocity_limit = 20000.0f,
    .release_still_ms = 50.0f,
    .prediction_ms = 20.0f,
    .edge_width = 35.337f,
    .edge_threshold = 26.503f,
    .edge_corridor = 79.687f,
    .edge_corridor_floor = 35.337f,
    .edge_corridor_ms = 500.0f,
    .swipe_fraction = 0.1f,
    .swipe_velocity = 550.0f,
};
static struct Focal_TouchReport tap_reports[2];
static unsigned int tap_report_count, tap_report_next;

static int read_tap_report(void *context, struct Focal_TouchReport *out)
{
    (void)context;
    if (tap_report_next >= tap_report_count) return 0;
    *out = tap_reports[tap_report_next++];
    return 1;
}

static void dispatch_tap_report(uint8_t phase, float x, float y, double now)
{
    const struct Focal_TouchInput input = {read_tap_report, 0};
    struct Focal_TouchFrame touches = {&input, &tap_params,
        (uint32_t)(now * tap_params.clock_per_ms), now, 0};
    struct Focal_Event event = {0};
    tap_reports[0] = (struct Focal_TouchReport){
        .time = touches.now,
        .time_ms = now,
        .x = x,
        .y = y,
        .finger = 0,
        .phase = phase,
        .timed = 1,
    };
    tap_report_count = 1;
    tap_report_next = 0;
    event.kind = FOCAL_TOUCHES;
    event.time_ms = now;
    event.touches = &touches;
    (void)Focal_dispatch(ui, &event);
}

/* The letter layer as lib/text-entry lays it out, under the bar of caret
 * keys. */
static void letters(struct Focal_Keyboard *keyboard)
{
    static const char *const rows[] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
    unsigned int count = 0;
    keyboard->keys[count++] = (struct Focal_KeyboardKey){FOCAL_KEYBOARD_CARET_LEFT, 0, 0, 15, ""};
    keyboard->keys[count++] = (struct Focal_KeyboardKey){FOCAL_KEYBOARD_CARET_RIGHT, 0, 85, 15, ""};
    for (unsigned int row = 1; row < 4u; ++row) {
        const unsigned int first = row == 2u ? 5u : 15u * (row == 3u);
        if (row == 3u)
            keyboard->keys[count++] = (struct Focal_KeyboardKey){FOCAL_KEYBOARD_SHIFT, 3, 0, 15, ""};
        for (unsigned int i = 0; rows[row - 1u][i]; ++i)
            keyboard->keys[count++] = (struct Focal_KeyboardKey){FOCAL_KEYBOARD_CHARACTER, (uint8_t)row,
                (uint8_t)(first + 10u * i), 10, {rows[row - 1u][i]}};
        if (row == 3u)
            keyboard->keys[count++] = (struct Focal_KeyboardKey){FOCAL_KEYBOARD_DELETE, 3, 85, 15, ""};
    }
    keyboard->keys[count++] = (struct Focal_KeyboardKey){FOCAL_KEYBOARD_LAYER, 4, 0, 25, "123"};
    keyboard->keys[count++] = (struct Focal_KeyboardKey){FOCAL_KEYBOARD_SPACE, 4, 25, 50, "space"};
    keyboard->keys[count++] = (struct Focal_KeyboardKey){FOCAL_KEYBOARD_RETURN, 4, 75, 25, "JOIN"};
    keyboard->key_count = (uint8_t)count;
}

static void touch(float x, float y, double down_ms, double up_ms)
{
    dispatch_tap_report(FOCAL_TOUCH_BEGAN, x, y, down_ms);
    dispatch_tap_report(FOCAL_TOUCH_ENDED, x, y, up_ms);
}

UTEST(text_keyboard, keys_fill_the_width_and_take_touches)
{
    check_result = utest_result;
    static struct Focal_Keyboard keyboard;
    initialize(720, 480);
    strcpy(keyboard.title.label.utf8, "PASSWORD");
    strcpy(keyboard.text, "fujimod");
    keyboard.cursor = 3;
    letters(&keyboard);
    ASSERT_EQ(keyboard.key_count, 33);

    /* Ten letter keys span the tray; its rows end at the same edges, and
     * the caret keys sit at the ends of the bar above them. */
    const float tray = Focal_TextKeyboard_trayHeight(480.0f), top = 480.0f - tray;
    struct Focal_KeyboardBox q, p, shift, del, ret, back, forward;
    ASSERT_TRUE(Focal_TextKeyboard_keyBox(&keyboard, 0, 720.0f, tray, &back));
    ASSERT_TRUE(Focal_TextKeyboard_keyBox(&keyboard, 1, 720.0f, tray, &forward));
    ASSERT_TRUE(Focal_TextKeyboard_keyBox(&keyboard, 2, 720.0f, tray, &q));
    ASSERT_TRUE(Focal_TextKeyboard_keyBox(&keyboard, 11, 720.0f, tray, &p));
    ASSERT_TRUE(Focal_TextKeyboard_keyBox(&keyboard, 21, 720.0f, tray, &shift));
    ASSERT_TRUE(Focal_TextKeyboard_keyBox(&keyboard, 29, 720.0f, tray, &del));
    ASSERT_TRUE(Focal_TextKeyboard_keyBox(&keyboard, 32, 720.0f, tray, &ret));
    ASSERT_TRUE(q.width > 60.0f && q.height > 50.0f);
    ASSERT_NEAR(q.x, shift.x, 0.01f);
    ASSERT_NEAR(q.x, back.x, 0.01f);
    ASSERT_NEAR(p.x + p.width, del.x + del.width, 0.01f);
    ASSERT_NEAR(p.x + p.width, ret.x + ret.width, 0.01f);
    ASSERT_NEAR(p.x + p.width, forward.x + forward.width, 0.01f);
    ASSERT_NEAR(720.0f - (p.x + p.width), q.x, 0.01f);
    ASSERT_TRUE(back.y + back.height < q.y && back.height > 30.0f);
    ASSERT_TRUE(ret.y + ret.height <= tray);
    ASSERT_TRUE(!Focal_TextKeyboard_keyBox(&keyboard, 33, 720.0f, tray, &q));

    /* Once it has slid in, a tap types the key under the finger. */
    for (unsigned int i = 0; i < 60; ++i) frame_keyboard(&keyboard, 1);
    for (unsigned int i = 0; i < keyboard.key_count; ++i) {
        struct Focal_KeyboardBox box;
        ASSERT_TRUE(Focal_TextKeyboard_keyBox(&keyboard, i, 720.0f, tray, &box));
        const double at = now_ms;
        touch(box.x + box.width / 2.0f, top + box.y + box.height / 2.0f, at, at + 10.0);
        frame_keyboard(&keyboard, 2 + i);
        ASSERT_EQ(taps, i + 1u);
        ASSERT_EQ(last_key, (int)i);
    }
    /* A tap in the text places the caret there: before the text at its
     * left, after it at its right. Nothing reaches the page under it. */
    touch(2.0f, 90.0f, now_ms, now_ms + 10.0);
    frame_keyboard(&keyboard, 100);
    ASSERT_EQ(places, 1u);
    ASSERT_EQ(last_place, 0);
    touch(700.0f, 90.0f, now_ms, now_ms + 10.0);
    frame_keyboard(&keyboard, 100);
    ASSERT_EQ(places, 2u);
    ASSERT_EQ(last_place, 7);
    ASSERT_EQ(taps, (unsigned int)keyboard.key_count);
    ASSERT_EQ(buttons, 0u);

    /* A long press on space makes the keys a trackpad: the caret moves by
     * the finger's travel, two of the test font's 16-pixel bytes. */
    struct Focal_KeyboardBox space;
    ASSERT_TRUE(Focal_TextKeyboard_keyBox(&keyboard, 31, 720.0f, tray, &space));
    const float sx = space.x + space.width / 2.0f, sy = top + space.y + space.height / 2.0f;
    const unsigned int holds_before = holds;
    dispatch_tap_report(FOCAL_TOUCH_BEGAN, sx, sy, now_ms);
    for (unsigned int i = 0; i < 6; ++i) frame_keyboard(&keyboard, 100 + i);
    dispatch_tap_report(FOCAL_TOUCH_MOVED, sx + 32.0f, sy, now_ms);
    frame_keyboard(&keyboard, 100);
    ASSERT_EQ(holds, holds_before);
    ASSERT_EQ(last_place, 5);
    dispatch_tap_report(FOCAL_TOUCH_ENDED, sx + 32.0f, sy, now_ms + 10.0);
    frame_keyboard(&keyboard, 100);
    ASSERT_EQ(taps, (unsigned int)keyboard.key_count);

    /* A held key asks the model for its choices. */
    struct Focal_KeyboardBox e;
    ASSERT_TRUE(Focal_TextKeyboard_keyBox(&keyboard, 4, 720.0f, tray, &e));
    dispatch_tap_report(FOCAL_TOUCH_BEGAN, e.x + 10.0f, top + e.y + 10.0f, now_ms);
    frame_keyboard(&keyboard, 101);
    for (unsigned int i = 0; i < 6; ++i) frame_keyboard(&keyboard, 102 + i);
    dispatch_tap_report(FOCAL_TOUCH_MOVED, e.x + 10.0f, top + e.y + 10.0f, now_ms);
    ASSERT_EQ(holds, 1u);
    ASSERT_EQ(last_key, 4);
    dispatch_tap_report(FOCAL_TOUCH_ENDED, e.x + 10.0f, top + e.y + 10.0f, now_ms + 10.0);
    frame_keyboard(&keyboard, 110);

    /* Its hold key holds the focused key; other app keys pass it by. */
    struct Focal_Event key = {.kind = FOCAL_KEY, .key = HOLD_KEY, .time_ms = now_ms};
    const unsigned int before = buttons;
    ASSERT_TRUE(Focal_dispatch(ui, &key));
    ASSERT_EQ(buttons, before + 1u);
    ASSERT_EQ(last_button, (int)FOCAL_KEYBOARD_HOLD);
    key.key = HOLD_KEY + 1u;
    (void)Focal_dispatch(ui, &key);
    ASSERT_EQ(buttons, before + 1u);
    /* Its delete key deletes; the dial moves the caret. */
    key.key = DELETE_KEY;
    ASSERT_TRUE(Focal_dispatch(ui, &key));
    ASSERT_EQ(last_button, (int)FOCAL_KEYBOARD_DELETE_BACKWARD);
    struct Focal_Event dial = {.kind = FOCAL_ADJUST, .amount = -1, .time_ms = now_ms};
    ASSERT_TRUE(Focal_dispatch(ui, &dial));
    ASSERT_EQ(last_button, (int)FOCAL_KEYBOARD_CARET_BACKWARD);
    dial.amount = 1;
    ASSERT_TRUE(Focal_dispatch(ui, &dial));
    ASSERT_EQ(last_button, (int)FOCAL_KEYBOARD_CARET_FORWARD);

    Focal_reset(ui);
    free(layout_memory);
    free(ui_storage);
    layout_memory = ui_storage = 0;
    ui = 0;
}

UTEST_MAIN()
