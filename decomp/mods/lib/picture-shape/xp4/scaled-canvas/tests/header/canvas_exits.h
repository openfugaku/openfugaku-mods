/* A border around the photo from header to the encoder's end, with capture.c, canvas.c and stock's image pool as it was read: a photo
 * leaves in every way there is, and its canvas is back in the pool once and no later than it may be. */
enum { TOO_LARGE = 0x10B5D00, SLOTS = 74, SLOT_SIZE = 0x600000, POOL0 = 0x2023A000 };
static struct { int number; unsigned int kind, slot, count, pitch, height; } stock_list[8];
static bool slot_taken[SLOTS];
static unsigned int takes, gives, empty_gives;
static bool read_only;          /* the cores may not write to it */
static bool elsewhere;          /* the pool answers with a run that is not ours to use */
uint8_t pool_layout;
bool hook_there = true;
struct name { int16_t number, spare[3]; uint8_t bank, unused[3]; };
struct entry { uint32_t bank, address, bytes, pitch, width, height, kind; };
int POOL_take(struct name *name, uint32_t pool, uint32_t kind, uint32_t bytes, uint32_t at_once, uint32_t banks, struct entry *picture);
void POOL_find(struct name *name, uint32_t pool, uint32_t kind, struct entry *out);
void POOL_give(struct name *name, uint32_t pool, uint32_t kind, uint32_t bytes);
void stock_encode_ended(uint8_t *event);
void FM_PictureShape_encodeEnded(uint8_t *event);
FM_EVENT_DEFINE(FM_XppOSDLayoutChanging)
bool FM_StillMemoryWritable(const void *memory, uint32_t bytes) { return (uintptr_t)memory >= POOL0 && bytes && !read_only; }
extern volatile unsigned int FM_PictureShape_canvasState[22];
enum { OUT, STATE_TAKEN, STATE_GIVEN, STATE_PHOTOS, STATE_REFUSED, STATE_WHY, STATE_DROPPED, STATE_LOST, STATE_KEPT, STATE_TRIES = 14, STATE_UNSENT = 20, STATE_TOO_LARGE };

static int listed(int number, unsigned int kind)
{
    for (int i = 0; i < 8; ++i)
        if (stock_list[i].number == number && stock_list[i].kind == kind && stock_list[i].count)
            return i;
    return -1;
}
int POOL_take(struct name *name, uint32_t pool, uint32_t kind, uint32_t bytes, uint32_t at_once, uint32_t banks, struct entry *picture)
{
    const unsigned int count = (bytes + SLOT_SIZE - 1) / SLOT_SIZE;
    assert(pool == 0x53 && kind >= 0x40 && at_once == 1 && banks == 4 && !name->bank && name->number && name->number != -1 && picture);
    assert(picture->pitch * picture->height <= bytes);
    if (listed(name->number, kind) >= 0)
        return 0;
    for (int first = elsewhere ? 1 : (int)(SLOTS - count); first >= 0; --first) {
        unsigned int k = 0;
        /* Slot 62 belongs to Focal, whose hook answers for it. */
        while (k < count && !slot_taken[first + (int)k] && (elsewhere || first + (int)k != 62))
            ++k;
        if (k < count)
            continue;
        for (int i = 0; i < 8; ++i)
            if (!stock_list[i].count) {
                stock_list[i].number = name->number; stock_list[i].kind = kind; stock_list[i].slot = (unsigned int)first;
                stock_list[i].count = count; stock_list[i].pitch = picture->pitch; stock_list[i].height = bytes;
                memset(slot_taken + first, 1, count);
                ++takes;
                return 1;
            }
    }
    return 0;
}
void POOL_find(struct name *name, uint32_t pool, uint32_t kind, struct entry *out)
{
    const int i = listed(name->number, kind);
    assert(pool == 0x53);
    memset(out, 0, sizeof *out);
    if (i >= 0)
        *out = (struct entry){0, POOL0 + stock_list[i].slot * SLOT_SIZE, stock_list[i].height, stock_list[i].pitch, 0, 0, 0};
}
void POOL_give(struct name *name, uint32_t pool, uint32_t kind, uint32_t bytes)
{
    const int i = listed(name->number, kind);
    (void)bytes;
    assert(pool == 0x53);
    if (i < 0) {
        ++empty_gives;
        return;
    }
    memset(slot_taken + stock_list[i].slot, 0, stock_list[i].count);
    stock_list[i].count = 0;
    ++gives;
}
static void stock_clears(void)
{
    memset(stock_list, 0, sizeof stock_list);
    memset(slot_taken, 0, sizeof slot_taken);
}
uint32_t RESZ_microseconds(void) { static uint32_t now; return now += 7; }
uint32_t RESZ_address(const volatile void *at) { return (uint32_t)(uintptr_t)at; }

static unsigned int more_tries;
void stock_encode_ended(uint8_t *event)
{
    if (more_tries)
        --more_tries;
    else
        event[7] = 0;
}
static unsigned int request_words[0x100 / 4];
/* The encode of what the request names, all its tries; how many canvases were out during the last one. */
static unsigned int encode(unsigned int retries)
{
    static uint8_t event[0x20] __attribute__((aligned(8))), owner[0x30] __attribute__((aligned(8)));
    const void *at = owner;
    memcpy(event + 0x14, &at, sizeof at);
    at = request_words;
    memcpy(owner + 0x20, &at, sizeof at);
    event[7] = 1;
    more_tries = retries;
    unsigned int out = FM_PictureShape_canvasState[OUT];
    for (unsigned int k = 0; k <= retries; ++k) {
        assert(FM_PictureShape_canvasState[OUT] == out);
        FM_PictureShape_encodeEnded(event);
    }
    assert(!event[7]);
    return out;
}
/* As lib/still-passes tells the encoder. */
bool FM_StillSourceReplace(const FM_StillSource *source, const FM_StillPlaneWindow *plane)
{
    unsigned int *channel = (unsigned int *)source->encode;
    if (channel[6] != source->plane.address || channel[7])
        return false;
    channel[0] = plane->stride / 2;
    channel[1] = plane->window.x; channel[2] = plane->window.y;
    channel[3] = plane->window.width; channel[4] = plane->window.height;
    channel[6] = plane->address;
    return true;
}
static unsigned int *aim(unsigned int plane)
{
    unsigned int *channel = request_words + 0xa0 / 4;
    memset(request_words, 0, sizeof request_words);
    request_words[0xcc / 4] = TOO_LARGE;
    channel[0] = PITCH; channel[3] = WIDTH; channel[4] = HEIGHT; channel[6] = plane;
    return channel;
}
enum way { DRAWN, RETRIED, MOST_TRIES, NOT_LATCHED, PLANE_REFUSED, SIZE_CHANGED, WINDOW_CHANGED, STOPPED, DRAW_REFUSED, LIST_CLEARED, CLEARED_DRAWING,
           BANK_SET, NEW_HEADER, LAYOUT_CHANGE, STUCK, WAYS };
/* The still passes' part and the encode. True: the encoder read a canvas of the header's size. */
static bool finish_photo(unsigned int plane, enum way way)
{
    unsigned int *channel = aim(plane);
    if (way == WINDOW_CHANGED)
        channel[1] = 8;
    if (way == LIST_CLEARED)
        stock_clears();
    const FM_StillSource source = {.encode = channel, .plane = {channel[6], 2 * channel[0], {channel[1], channel[2], channel[3], channel[4]}}};
    const FM_StillShot still = {.source = &source, .origin = FM_STILL_CAPTURE};
    const Picture *taken = FM_PictureShape_scaledShot(&still);
    if (taken && way != PLANE_REFUSED) {
        Run run = {0};
        size_t bytes[1] = {0};
        const FM_StillShot shot = {.settings = taken};
        const FM_StillDescription d = {.width = WIDTH - 16 * (way == SIZE_CHANGED), .height = HEIGHT};
        engine.step = way == DRAW_REFUSED ? AROUND_REFUSED : AROUND_DONE;
        engine.stuck = way == STUCK;
        if (prepare(NULL, &shot, &d, &run, bytes)) {
            assert(run.around && !bytes[0]);
            if (way == CLEARED_DRAWING)
                stock_clears();
            const FM_StillWriteView view = {.rect = {0, 0, WIDTH, HEIGHT}};
            const FM_StillProgress p = draw(NULL, &run, &view, (FM_StillScratch){0});
            if (way == BANK_SET)
                channel[7] = 1;
            cleanup(NULL, &run, p.action == FM_STILL_DONE && way != STOPPED ? FM_STILL_COMPLETED : FM_STILL_STOPPED);
        }
        engine.stuck = false;
    }
    const bool canvas = channel[6] != plane;
    if (canvas)
        assert(!channel[1] && !channel[2] && channel[3] == size()[0] && channel[4] == size()[1] && !channel[7] && !(channel[6] & 63) &&
               2 * channel[0] >= 2 * channel[3] && !(channel[0] & 31) && channel[6] >= POOL0 + 63u * SLOT_SIZE - 12u * SLOT_SIZE);
    else
        assert(channel[0] == PITCH && channel[3] == WIDTH && channel[4] == HEIGHT);
    const unsigned int out = encode(way == RETRIED ? 1 : way == MOST_TRIES ? 10 : 0);
    assert(!canvas || FM_PictureShape_canvasState[STATE_TOO_LARGE] == TOO_LARGE);
    if (canvas)
        assert(out && FM_PictureShape_canvasState[STATE_TRIES] == (way == RETRIED ? 2u : way == MOST_TRIES ? 11u : 1u));
    return canvas;
}
static void balanced_at(unsigned int out, int line)
{
    if (FM_PictureShape_canvasState[OUT] != out)
        printf("line %d: %u canvases out, not %u; taken %u given %u lost %u\n", line, FM_PictureShape_canvasState[OUT], out,
               FM_PictureShape_canvasState[STATE_TAKEN], FM_PictureShape_canvasState[STATE_GIVEN], FM_PictureShape_canvasState[STATE_LOST]);
    assert(FM_PictureShape_canvasState[OUT] == out && FM_PictureShape_canvasState[STATE_TAKEN] == FM_PictureShape_canvasState[STATE_GIVEN] + FM_PictureShape_canvasState[STATE_LOST] + out);
    unsigned int held = 0;
    for (int i = 0; i < 8; ++i)
        held += stock_list[i].count != 0;
    assert(held == out && takes == gives + held + FM_PictureShape_canvasState[STATE_LOST]);
}

#define balanced(out) balanced_at(out, __LINE__)

static void canvas_exits(void)
{
    const struct { unsigned int width, height, percent; enum FM_PictureBorderRatio ratio; unsigned int w, h; } files[] = {
        {6880, 4592, 5, FM_PICTURE_BORDER_AS_PHOTO, 0, 0}, {6880, 4800, 5, FM_PICTURE_BORDER_EQUAL, 0, 0},
        {7136, 4768, 7, FM_PICTURE_BORDER_AS_PHOTO, 0, 0}, {6432, 4288, 1, FM_PICTURE_BORDER_FIXED, 3, 2}};
    memset(contexts, 0, sizeof contexts);
    context = contexts[0];
    for (unsigned int f = 0; f < sizeof files / sizeof *files; ++f) {
        border = (struct FM_PictureBorder){files[f].percent, files[f].ratio, files[f].w, files[f].h, 255, true};
        if (f == 3) {
            assert(header(ORDINARY, PLANE) && size()[0] * 2 / 3 <= size()[1] + 8);
            assert(finish_photo(PLANE, DRAWN));
            continue;
        }
        assert(header(ORDINARY, PLANE) && size()[0] == files[f].width && size()[1] == files[f].height && FM_PictureShape_canvasState[OUT] == 1);
        assert(finish_photo(PLANE, DRAWN));
        balanced(0);
    }
    border = (struct FM_PictureBorder){.percent = 5, .ratio = FM_PICTURE_BORDER_AS_PHOTO, .luma = 255, .around = true};
    for (enum way way = DRAWN; way < STUCK; ++way) {
        assert(header(way & 1 ? FINISHED : ORDINARY, PLANE) && size()[0] == 6880 && FM_PictureShape_canvasState[OUT] == 1);
        bool sent = false;
        if (way == NOT_LATCHED) {               /* another main picture's encode is nothing to it; the next header gives it back */
            aim(PLANE + 64 * MEGABYTE);
            encode(0);
            balanced(1);
            aim(PLANE);                         /* its own picture's, which the still passes never saw: PLAY was pressed */
            encode(1);
            balanced(0);
            assert(header(way & 1 ? FINISHED : ORDINARY, PLANE));
            assert(header(way & 1 ? FINISHED : ORDINARY, PLANE));
            balanced(1);
            sent = finish_photo(PLANE, DRAWN);
            assert(sent);
        } else if (way == NEW_HEADER) {         /* its context has another photo now, without a border */
            border.percent = 0;
            assert(!header(ORDINARY, PLANE + 64 * MEGABYTE));
            border.percent = 5;
        } else if (way == LAYOUT_CHANGE) {
            FM_XppOSDLayoutChanging_emit(&(const struct FM_XppOSDLayoutChanging){6});
            balanced(0);
            assert(!finish_photo(PLANE, DRAWN));        /* and should it come after all, it stays as it is */
        } else {
            sent = finish_photo(PLANE, way);
            assert(sent == (way <= MOST_TRIES));
        }
        balanced(0);
    }
    /* Not to be had: the photo is shrunk, and its header says so. */
    const unsigned int refusals = FM_PictureShape_canvasState[STATE_REFUSED];
    pool_layout = 5;
    assert(!header(ORDINARY, PLANE) && FM_PictureShape_canvasState[STATE_REFUSED] == refusals + 1);
    pool_layout = 0;
    elsewhere = true;
    assert(!header(ORDINARY, PLANE) && FM_PictureShape_canvasState[STATE_REFUSED] == refusals + 2);
    elsewhere = false;
    hook_there = false;
    assert(!header(ORDINARY, PLANE) && FM_PictureShape_canvasState[STATE_REFUSED] == refusals + 3 && FM_PictureShape_canvasState[STATE_WHY] == 6);
    hook_there = true;
    read_only = true;
    assert(!header(ORDINARY, PLANE) && FM_PictureShape_canvasState[STATE_REFUSED] == refusals + 4 && FM_PictureShape_canvasState[STATE_WHY] == 5);
    read_only = false;
    memset(slot_taken, 1, sizeof slot_taken);
    assert(!header(ORDINARY, PLANE) && FM_PictureShape_canvasState[STATE_REFUSED] == refusals + 5);
    memset(slot_taken, 0, sizeof slot_taken);
    border.percent = 8;               /* 7232 columns */
    assert(!header(ORDINARY, PLANE) && FM_PictureShape_canvasState[STATE_REFUSED] == refusals + 6);
    border.percent = 5;
    for (input_cont_mode = 1; input_cont_mode < 9; ++input_cont_mode)
        assert(!header(ORDINARY, PLANE));
    input_cont_mode = 0;
    engine.off = true;
    assert(!header(ORDINARY, PLANE));
    engine.off = false;
    balanced(0);
    /* Three photos at once: two canvases and a shrunk one, finished in any order. */
    for (unsigned int k = 0; k < 3; ++k) {
        context = contexts[k];
        assert(header(ORDINARY, PLANE + k * 64 * MEGABYTE) == (k < 2));
    }
    balanced(2);
    assert(picture(PLANE + 2 * 64 * MEGABYTE));
    size()[0] = 6880; size()[1] = 4592;
    assert(finish_photo(PLANE + 64 * MEGABYTE, RETRIED) && finish_photo(PLANE, DRAWN));
    balanced(0);
    /* A list that stock cleared under a waiting photo is noticed at the next one. */
    context = contexts[0];
    assert(header(ORDINARY, PLANE));
    stock_clears();
    context = contexts[1];
    assert(header(ORDINARY, PLANE + 64 * MEGABYTE));
    balanced(1);
    assert(finish_photo(PLANE + 64 * MEGABYTE, DRAWN));
    context = contexts[0];
    assert(!finish_photo(PLANE, DRAWN));
    balanced(0);
    /* An engine that cannot be stopped: this photo is right, and its canvas never comes back. */
    assert(header(ORDINARY, PLANE) && finish_photo(PLANE, STUCK));
    assert(FM_PictureShape_canvasState[OUT] == 1 && FM_PictureShape_canvasState[STATE_KEPT] == 1);
    FM_XppOSDLayoutChanging_emit(&(const struct FM_XppOSDLayoutChanging){6});
    balanced(1);
    assert(header(ORDINARY, PLANE) && finish_photo(PLANE, DRAWN));
    balanced(1);
}
