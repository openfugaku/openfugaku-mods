/* Which files playback decodes at full and at half size, where the JPEG goes, what the decoder's job then says, and that everybody else gets stock. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../playback.c"

static uint8_t record[0x40], out_of_time, stopped, kind, jpeg[0x400], info[0xA00], printed[0x400];
static uint8_t playbacks = 1;
static uint32_t stream, file, file_size[2], kept, count_at, busy, list[3][9];
static uint8_t reads, is_main, source, is_read;
static uint32_t photo, out, hook, asked_width, asked_height, first, second;
uint32_t called_from;

uint8_t *play_memory(uint32_t address)
{
    if (address >= JOB && address < JOB + sizeof record) return record + (address - JOB);
    if (address >= BUSY_LIST && address < BUSY_LIST + sizeof list) return (uint8_t *)list + (address - BUSY_LIST);
    if (address == 0x40000088 || address == 0x4000008C) return (uint8_t *)&file_size[(address - 0x40000088) / 4];
    switch (address) {
    case REQUEST_JPEG: return (uint8_t *)&stream;
    case REQUEST_READS: return &reads;
    case REQUEST_MAIN: return &is_main;
    case REQUEST_SOURCE: return &source;
    case REQUEST_FILE: return (uint8_t *)&file;
    case REQUEST_READ: return (uint8_t *)&count_at;
    case READ_KEPT: return (uint8_t *)&kept;
    case REQUEST_IS_READ: return &is_read;
    case BUSY_COUNT: return (uint8_t *)&busy;
    case MEMORY_IS_PLAYBACKS: return &playbacks;
    case JPEG_ELSEWHERE: return jpeg;
    case JOB_TIMEOUT: return &out_of_time;
    case JOB_LEFT: return &stopped;
    case READER_KIND: return &kind;
    case REQUEST_PHOTO: return (uint8_t *)&photo;
    case REQUEST_OUT: return (uint8_t *)&out;
    case JOB_FILLED: return (uint8_t *)&hook;
    case 0x0FC3F000: return jpeg;
    case SCREEN + 0x1C: return printed;
    }
    assert(!"an address this has no business with");
    return 0;
}

uint32_t stock_check(uint8_t *at)
{
    memcpy(&asked_width, at + 0x2C, 4); memcpy(&asked_height, at + 0x30, 4);
    return asked_width > 6240 || asked_height > 4160 ? 1 : at[0x48] == 2 ? 2 : 0;
}

void stock_fill(const uint8_t *job) { (void)job; memset(record, 0, 0x20), memset(record + 0x24, 0, 0x1C); out_of_time = stopped = 0; }
void show_first(uint32_t size) { first = size; }
void show_second(uint32_t size) { second = size; }
static uint8_t told_own, convertible;
void let_convert(bool yes) { convertible = yes; }
void stock_describe(const uint8_t *from) { told_own = from[0x36D]; memcpy(&first, from + ((from[0x364] & 1) ? 0 : 4), 4); memcpy(&second, from + ((from[0x364] & 1) ? 4 : 0), 4); }

uint32_t stock_own(uint32_t width, uint32_t height) { return (width == 6240 && height == 4160) || (width == 4416 && height == 2488) || (width == 9600 && height == 1440); }

static uint32_t check(uint32_t width, uint32_t height)
{
    memcpy(info + 0x2C, &width, 4); memcpy(info + 0x30, &height, 4);
    return FM_PlaybackLargePhoto_check(info, called_from);
}

static bool holds(uint32_t width, uint32_t height)
{
    return !memcmp(info + 0x2C, &width, 4) && !memcmp(info + 0x30, &height, 4);
}

/* A JPEG's head of this size, sampling byte included; the frame lies `gap` bytes behind the first segment's start. */
static void head(uint32_t width, uint32_t height, uint8_t sampling, uint32_t gap)
{
    memset(jpeg, 0, sizeof jpeg);
    memcpy(jpeg, (uint8_t[]){ 0xFF, 0xD8, 0xFF, 0xE1, gap >> 8, gap }, 6);
    memcpy(jpeg + 4 + gap, (uint8_t[]){ 0xFF, 0xC0, 0, 17, 8, height >> 8, height, width >> 8, width, 3, 1, sampling, 0, 2, 0x11, 1, 3, 0x11, 1 }, 19);
}

static uint8_t job(uint8_t part, uint32_t width, uint32_t height, uint32_t to)
{
    struct job made = { part, 0, 0, 0, width, height, 0x0FC3F000, sizeof jpeg, to };
    FM_PlaybackLargePhoto_job((const uint8_t *)&made);
    return record[0x30];
}

/* A request for the main picture as playback makes it, its head read; then the read of the rest, and the decoder's job. */
static uint32_t full_check(uint32_t width, uint32_t height)
{
    stream = JPEG; reads = is_main = 1; source = is_read = 0; kept = HEAD; count_at = READ_KEPT;
    return check(width, height);
}
static uint8_t full_job(uint32_t width, uint32_t height, uint32_t bytes, uint32_t from)
{
    struct job made = { 0, 0, 0, 0, width, height, from, bytes, PICTURE };
    kept += bytes;
    FM_PlaybackLargePhoto_job((const uint8_t *)&made);
    return record[0x30];
}

static void full_size(void)
{
    enum { TEN_MB = 10 * 1024 * 1024 };
    static const struct { uint32_t width, height; enum half_why why; } sizes[] = {
        { 6880, 4592, NOT_HALF }, { 6880, 4800, NOT_HALF }, { 6368, 4240, NOT_HALF }, { 7136, 4768, NOT_HALF }, { 7200, 4160, NOT_HALF },
        { 4160, 4800, NOT_HALF }, { 7200, 4800, HALF_REDUCTION },
    };
    file = 0x40000000; file_size[0] = TEN_MB; file_size[1] = 0; busy = 0;
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; ++k) {
        const uint32_t w = sizes[k].width, h = sizes[k].height, before = state.not_full, full = state.full;
        assert(!full_check(w, h));
        printf("%u x %u: %s, the picture ends at %#x\n", w, h, sizes[k].why ? "half" : "full", PICTURE + 2 * w * h);
        head(w, h, 0x21, 300);
        if (sizes[k].why) {
            assert(state.not_full == before + 1 && state.not_full_why == sizes[k].why && holds(w / 2, h / 2) && stream == JPEG && kept == HEAD);
            assert(job(0, w / 2, h / 2, PICTURE) == HALF && state.full == full);
            continue;
        }
        assert(holds(w, h) && stream == JPEG_ELSEWHERE && !kept && state.not_full == before);
        assert(PICTURE + 2 * w * (h + 4) <= PICTURE_END && JPEG_ELSEWHERE + JPEG_ROOM < 0x246C5000u);
        assert(full_job(w, h, TEN_MB, JPEG_ELSEWHERE) == FULL && state.full == full + 1 && state.running == 2 && !kept);
        /* What is printed: the file's own size, also when the photo's data have not been filled in again yet. */
        memcpy(printed, (uint32_t[]){ w, h }, 8); printed[0x364] = 1; FM_PlaybackLargePhoto_describe(printed); assert(first == w && second == h);
    }
    assert(PICTURE + 2u * 6880 * 4800 == 0x109AC000u);

    /* The reduction in two steps: 7200 across is one too many for its memory, and 8 times is still one step. */
    assert(reduction_fits(6240, 4160) && reduction_fits(7136, 4768) && reduction_fits(6880, 4800) && !reduction_fits(7200, 4800) && reduction_fits(4800, 7200));

    /* Everything that is not as it was found: half size, and the request stays as it is. */
    #define STAYS(change, back, reason) do { \
        stream = JPEG; reads = is_main = 1; source = is_read = 0; kept = HEAD; count_at = READ_KEPT; change; const uint32_t was = stream; \
        assert(!check(6880, 4800) && holds(3440, 2400) && stream == was && kept == HEAD && state.not_full_why == (reason)); back; state.not_full_why = 0; \
        head(6880, 4800, 0x21, 300); assert(job(0, 3440, 2400, PICTURE) == HALF); } while (0)
    STAYS(stream = 0x0FC40000, , HALF_REQUEST);
    STAYS(reads = 0, , HALF_REQUEST);
    STAYS(is_read = 1, , HALF_REQUEST);
    STAYS(count_at = READ_KEPT + 4, , HALF_REQUEST);
    STAYS(is_main = 0, , NOT_HALF);                                     /* the quick look: half as ever, and not counted */
    STAYS(source = 2, , NOT_HALF);
    STAYS(file = 0, file = 0x40000000, HALF_FILE);
    STAYS(file_size[0] = JPEG_ROOM + 1, file_size[0] = TEN_MB, HALF_FILE);
    STAYS(file_size[1] = 1, file_size[1] = 0, HALF_FILE);
    STAYS(file_size[0] = 0, file_size[0] = TEN_MB, HALF_FILE);
    file_size[0] = JPEG_ROOM; assert(!full_check(6880, 4800) && holds(6880, 4800)); file_size[0] = TEN_MB;

    /* What else is in work. The third entry is looked at, one behind the end is not. */
    #define ENTRY(bank, address, size) (memset(list, 0, sizeof list), list[2][2] = (bank), list[2][3] = (address), list[2][4] = (size), busy = 3)
    const uint32_t end = 0x2A8C4000u + 2 * 6880 * 4800;
    STAYS(ENTRY(0, JPEG_ELSEWHERE, 1), busy = 0, HALF_BUSY);
    STAYS(ENTRY(0, 0x21A3A000, 0x600000), busy = 0, HALF_BUSY);
    STAYS(ENTRY(0, end - 1, 0x600000), busy = 0, HALF_BUSY);
    STAYS(busy = 0x201, busy = 0, HALF_BUSY);
    STAYS(playbacks = 0, playbacks = 1, HALF_BUSY);                     /* photos are still being finished */
    STAYS(playbacks = 2, playbacks = 1, HALF_BUSY);
    #define GOES() (!full_check(6880, 4800) && holds(6880, 4800))
    ENTRY(0, 0x2023A000, JPEG_ELSEWHERE - 0x2023A000); assert(GOES());
    ENTRY(0, end, 0x600000); assert(GOES());
    ENTRY(1, JPEG_ELSEWHERE, 0x600000); assert(GOES());
    ENTRY(0, JPEG_ELSEWHERE, 1); busy = 2; assert(GOES()); busy = 0;

    /* The job is not what was promised: never a full decode. */
    const uint32_t full = state.full;
    head(6880, 4800, 0x21, 300);
    assert(GOES() && full_job(6880, 4800, TEN_MB, JPEG) == EIGHTH);
    assert(GOES() && full_job(6880, 4800, TEN_MB - 1, JPEG_ELSEWHERE) == EIGHTH);
    assert(GOES() && full_job(6880, 4592, TEN_MB, JPEG_ELSEWHERE) == EIGHTH);
    assert(GOES()); kept = 1; assert(full_job(6880, 4800, TEN_MB, JPEG_ELSEWHERE) == EIGHTH);       /* read behind what was there */
    head(6880, 4592, 0x21, 300); assert(GOES() && full_job(6880, 4800, TEN_MB, JPEG_ELSEWHERE) == EIGHTH);
    head(6880, 4800, 0x22, 300); assert(GOES() && full_job(6880, 4800, TEN_MB, JPEG_ELSEWHERE) == EIGHTH);
    memset(jpeg, 0, sizeof jpeg); assert(GOES() && full_job(6880, 4800, TEN_MB, JPEG_ELSEWHERE) == EIGHTH);
    head(6880, 4800, 0x21, 300);
    kept = 0; assert(full_job(6880, 4800, TEN_MB, JPEG_ELSEWHERE) == EIGHTH);                       /* a second job without a check */
    assert(state.full == full && state.running != 2 && GOES() && full_job(6880, 4800, 5, JPEG) == EIGHTH && !kept);

    /* Accepted, but the decode never came, and the next request is another user's: his panorama stays stock's. */
    assert(GOES()); photo = 0x03926538; info[0x904] = 0x20; (void)check(9600, 2160); info[0x904] = 0; photo = SCREEN;
    head(9600, 2160, 0x21, 300); kept = 77;
    { const uint32_t odd = state.odd; assert(full_job(9600, 2160, TEN_MB, JPEG) == 0 && state.odd == odd && kept == 77 + TEN_MB); }
    head(6880, 4800, 0x21, 300);

    /* How it ends. A failure leaves half size, and a failure of that the thumbnail. */
    const uint32_t done = state.full_done, left = state.full_left, halves = state.done;
    assert(GOES() && full_job(6880, 4800, TEN_MB, JPEG_ELSEWHERE) == FULL); memcpy(record + 0x20, (uint32_t[]){ 66048000 }, 4);
    assert(!check(6240, 4160) && state.full_done == done + 1 && state.end == 66048000);
    assert(GOES() && full_job(6880, 4800, TEN_MB, JPEG_ELSEWHERE) == FULL); stopped = 1;
    assert(!check(6240, 4160) && state.full_left == left + 1 && !state.full_failed);
    assert(GOES() && full_job(6880, 4800, TEN_MB, JPEG_ELSEWHERE) == FULL); out_of_time = 2; stopped = 1;
    assert(!full_check(6880, 4800) && holds(3440, 2400) && state.full_failed == 1 && !state.failed && state.not_full_why == HALF_FAILED && state.result == 0x20);
    assert(job(0, 3440, 2400, PICTURE) == HALF && state.done == halves);
    state.full_failed = 0; state.running = 0; is_main = 0; stream = JPEG;
    /* A normal photo and a panorama leave the request alone. */
    stream = JPEG; reads = is_main = 1; kept = HEAD; count_at = READ_KEPT;
    assert(!check(6240, 4160) && stream == JPEG && kept == HEAD);
    info[0x904] = 0x20; (void)check(9600, 2160); assert(stream == JPEG && kept == HEAD && holds(9600, 2160)); info[0x904] = 0; is_main = 0;
}

/* Nobody has asked for a size: all four are stock's. Then the size that was asked for is the limit, and never more than was
 * counted out. */
static void nobody_asked(void)
{
    uint8_t described[0x400] = {0};
    const uint32_t before = state.refused;
    assert(check(6880, 4592) == 1 && holds(6880, 4592) && state.refused == before && !state.accepted);
    head(6880, 4592, 0x21, 300);
    assert(job(0, 3440, 2296, PICTURE) == 0 && job(0, 6880, 4592, PICTURE) == 0 && !state.odd && !state.half);
    assert(!FM_PlaybackLargePhoto_own(5968, 4160) && FM_PlaybackLargePhoto_own(6240, 4160) == 1);
    memcpy(described, (uint32_t[]){ 5968, 4160 }, 8); described[PHOTO_OWN] = 1;
    FM_PlaybackLargePhoto_describe(described);
    assert(!convertible && told_own == 1 && first == 4160 && second == 5968);

    FM_PlaybackLargePhoto_show(6400, 4240);
    assert(!check(6368, 4240) && holds(3184, 2120) && check(6880, 4592) == 1 && check(6400, 4248) == 1);
    assert(FM_PlaybackLargePhoto_own(6400, 4240) && !FM_PlaybackLargePhoto_own(6416, 4240));
    FM_PlaybackLargePhoto_show(7200, 100);
    assert(FM_PlaybackLargePhoto_asked.width == 7200 && FM_PlaybackLargePhoto_asked.height == 4240);
    FM_PlaybackLargePhoto_show(16000, 16000);
    assert(check(7232, 4800) == 1 && check(7200, 4808) == 1 && !FM_PlaybackLargePhoto_own(7216, 4800));
    memset(record, 0, sizeof record);
    memset((void *)&state, 0, sizeof state);
}

int main(void)
{
    enum { NO = 99 };
    static const struct { uint32_t width, height; enum why why; } sizes[] = {
        { 6880, 4592, FINE }, { 6880, 4800, FINE }, { 6368, 4240, FINE }, { 7200, 4800, FINE }, { 6272, 4160, FINE }, { 6256, 4160, WHY_SIZE }, { 6240, 4168, FINE },
        { 7200, 4160, FINE }, { 4160, 4800, FINE }, { 7216, 4800, WHY_SIZE }, { 7200, 4808, WHY_SIZE }, { 7300, 4900, WHY_SIZE },
        { 6881, 4576, WHY_SIZE }, { 6880, 4577, WHY_SIZE }, { 6864, 4576, WHY_SIZE }, { 65520, 16, WHY_SIZE }, { 7200, 8, WHY_SIZE },
        { 0xFFFFFFF0, 0xFFFFFFF8, WHY_SIZE }, { 6240, 4160, NO }, { 6240, 2080, NO }, { 160, 120, NO }, { 0, 0, NO },
    };
    called_from = FROM_PLAYBACK; hook = LONG_BRANCH; info[0x47] = 2; photo = SCREEN; out = PICTURE;
    nobody_asked();
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; ++k) {
        const uint32_t w = sizes[k].width, h = sizes[k].height, accepted = state.accepted, refused = state.refused;
        const uint32_t answer = check(w, h);
        printf("%u x %u: %u\n", w, h, answer);
        if (sizes[k].why == FINE) {
            assert(!answer && holds(w / 2, h / 2) && state.accepted == accepted + 1);
            assert(state.pitch % 16 == 0 && state.pitch >= w / 2 && state.rows % 8 == 0 && state.rows >= h / 2);
            assert(2 * state.pitch * state.rows <= STOCK_BYTES);
            head(w, h, 0x21, 300);
            assert(job(0, state.pitch, state.rows, PICTURE) == HALF);
        } else {
            assert(holds(w, h) && state.accepted == accepted && asked_width == w && answer == (sizes[k].why != NO));
            assert(state.refused == refused + (sizes[k].why != NO) && (sizes[k].why == NO || state.why == sizes[k].why));
        }
    }
    /* The bound itself: this limit is never reached by a file of 7200x4800 or less, so ask it directly. */
    struct picture half;
    assert(half_of(7200, 4800, &half) == FINE && 2 * half.pitch * half.rows == 3600 * 2 * 2400);

    /* Everything that is not the picture on the screen. */
    #define STOCKS(change, back) do { change; assert(check(6880, 4592) == 1 && holds(6880, 4592)); back; } while (0)
    STOCKS(called_from = 0x04140400, called_from = FROM_PLAYBACK);
    STOCKS(photo = 0x03926538, photo = SCREEN);
    STOCKS(photo = 0x0392A724, photo = SCREEN);                         /* a neighbor, but into the screen's memory */
    STOCKS(out = NEIGHBOR, out = PICTURE);
    STOCKS(kind = 2, kind = 0);
    STOCKS(info[0x47] = 3, info[0x47] = 2);
    STOCKS(info[0x904] = 0x20, info[0x904] = 0);
    STOCKS(hook = 0xE92D4800, hook = LONG_BRANCH);
    info[0x48] = 2; assert(check(6880, 4592) == 1 && holds(6880, 4592) && state.why == WHY_STOCK); info[0x48] = 0;

    /* The size on the screen: the file's, only for that file. */
    uint8_t other[0x400];
    #define PRINTS(w, h) (FM_PlaybackLargePhoto_describe(printed), first == (w) && second == (h))
    assert(!check(6880, 4592)); memcpy(printed, (uint32_t[]){ 3440, 2296 }, 8); printed[0x364] = 1;
    assert(PRINTS(6880, 4592)); printed[0x364] = 6; assert(PRINTS(4592, 6880)); printed[0x364] = 1;
    memcpy(other, printed, sizeof other); FM_PlaybackLargePhoto_describe(other); assert(first == 3440 && second == 2296);
    printed[0] ^= 8; assert(PRINTS(3448, 2296)); printed[0] ^= 8;
    photo = 0x0392BDB4, out = NEIGHBOR; assert(!check(6368, 4240) && PRINTS(6880, 4592)); photo = SCREEN, out = PICTURE;
    assert(!check(3440, 2296) && PRINTS(3440, 2296));

    /* Whose file it is, and the image size RAW CONVERSION starts at. */
    static const struct { uint32_t width, height, own, code; } files[] = {
        { 5968, 4160, 1, 10 }, { 6880, 4800, 1, 10 }, { 6368, 4240, 1, 10 }, { 5328, 4144, 1, 10 }, { 4800, 3264, 1, 9 }, { 4224, 2944, 1, 9 }, { 3440, 2400, 1, 7 },
        { 2672, 2080, 1, 7 }, { 2080, 2080, 1, 7 }, { 4000, 3000, 0, 13 }, { 5961, 4160, 0, 13 }, { 5968, 4163, 0, 13 }, { 7216, 4800, 0, 13 }, { 640, 480, 0, 13 },
    };
    for (unsigned k = 0; k < sizeof files / sizeof *files; ++k) {
        assert(FM_PlaybackLargePhoto_own(files[k].width, files[k].height) == files[k].own);
        for (unsigned named = 0; named < 2; ++named) {
            memcpy(other, &files[k].width, 8); other[PHOTO_OWN] = named; other[PHOTO_SIZE] = 13; other[PHOTO_SHAPE] = 0xFF;
            FM_PlaybackLargePhoto_describe(other);
            assert(other[PHOTO_SIZE] == (named ? files[k].code : 13) && other[PHOTO_SHAPE] == (named && files[k].own ? 0 : 0xFF));
            /* The screens never hear that it is the camera's own; the record keeps what it was. */
            assert(convertible == (named && files[k].own) && other[PHOTO_OWN] == named && told_own == (named && !files[k].own));
            FM_PlaybackLargePhoto_describe(other); assert(convertible == (named && files[k].own) && other[PHOTO_OWN] == named);
        }
    }
    assert(FM_PlaybackLargePhoto_own(6240, 4160) == 1 && FM_PlaybackLargePhoto_own(9600, 1440) == 1 && !FM_PlaybackLargePhoto_own(9600, 1448));
    memcpy(other, (uint32_t[]){ 4416, 2488 }, 8); other[PHOTO_OWN] = 1; other[PHOTO_SIZE] = 9; other[PHOTO_SHAPE] = 1; FM_PlaybackLargePhoto_describe(other);
    assert(other[PHOTO_SIZE] == 9 && other[PHOTO_SHAPE] == 1 && !convertible);
    memcpy(other, (uint32_t[]){ 6240, 4160 }, 8); other[PHOTO_SIZE] = 10; FM_PlaybackLargePhoto_describe(other); assert(!convertible && told_own == 1 && other[PHOTO_OWN] == 1);

    /* Jobs. The JPEG decides, whatever the check has said. */
    head(6880, 4592, 0x21, 300);
    assert(job(0, 3440, 2296, PICTURE) == HALF && job(0, 3440, 2296, NEIGHBOR) == HALF);
    const uint32_t odd = state.odd;
    assert(job(1, 640, 480, PICTURE) == 0 && state.odd == odd);
    assert(job(0, 6880, 4592, PICTURE) == EIGHTH && job(0, 3440, 2280, PICTURE) == EIGHTH && job(0, 3456, 2288, PICTURE) == EIGHTH &&
         job(0, 3440, 2296, 0x0C000000) == EIGHTH);
    head(6880, 4592, 0x22, 300); assert(job(0, 3440, 2296, PICTURE) == EIGHTH);
    head(7300, 4900, 0x21, 300); assert(job(0, 3664, 2456, PICTURE) == EIGHTH && state.odd == odd + 6);
    head(6240, 4160, 0x21, 300); assert(job(0, 6240, 4160, PICTURE) == 0);
    head(3440, 2296, 0x21, 300); assert(job(0, 3440, 2296, PICTURE) == 0 && state.odd == odd + 6);

    /* The camera's own panoramas are wider and fit as they are; one that would not fit stays out. */
    static const uint32_t panoramas[][2] = { { 9600, 2160 }, { 9600, 1440 }, { 6400, 2160 }, { 6400, 1440 }, { 2160, 9600 }, { 1440, 6400 } };
    info[0x904] = 0x20;
    for (unsigned k = 0; k < 6; ++k) {
        const uint32_t pw = panoramas[k][0], ph = panoramas[k][1];
        (void)check(pw, ph); assert(holds(pw, ph));
        head(pw, ph, 0x21, 300); assert(job(0, pw, ph, PICTURE) == 0 && state.odd == odd + 6);
    }
    info[0x904] = 0;
    head(9600, 2720, 0x21, 300); assert(job(0, 9600, 2720, PICTURE) == EIGHTH);
    /* The same width as a panorama, but a file of ours: its job has half the size. */
    assert(!check(7200, 2160)); head(7200, 2160, 0x21, 300); assert(job(0, 3600, 1080, PICTURE) == HALF);

    /* A file read in pieces: a further piece leaves the decode in work as it is. */
    assert(!check(6880, 4800)); head(6880, 4800, 0x21, 300);
    const uint32_t halves = state.half, lefts = state.left, dones = state.done;
    assert(job(0, 3440, 2400, PICTURE) == HALF && state.running == 1);
    memset(jpeg, 0x5A, sizeof jpeg); assert(job(0, 3440, 2400, PICTURE) == 0 && state.running == 1 && state.half == halves + 1 && state.left == lefts);
    record[0x24] = 0; record[0x20] = 1; (void)check(6240, 4160); assert(state.done == dones + 1 && !state.running && !state.failed);

    /* A header nobody can read: half size when the check has promised it, else stock's own way. */
    assert(!check(6880, 4592)); assert(job(0, 3440, 2296, PICTURE) == HALF); (void)check(6240, 4160); assert(job(0, 3440, 2296, PICTURE) == 0);
    assert(!check(6880, 4592)); assert(job(0, 6240, 4160, PICTURE) == 0); (void)check(6240, 4160);

    /* The header's own edges. */
    uint32_t w, h; bool right;
    head(6880, 4592, 0x21, 300);
    assert(frame_of(jpeg, 4 + 300 + 19, &w, &h, &right) && w == 6880 && h == 4592 && right && !frame_of(jpeg, 4 + 300 + 18, &w, &h, &right));
    jpeg[305] = 0xDA; assert(!frame_of(jpeg, sizeof jpeg, &w, &h, &right));
    head(6880, 4592, 0x21, 0); assert(!frame_of(jpeg, sizeof jpeg, &w, &h, &right));
    for (unsigned k = 2; k + 4 <= sizeof jpeg; k += 4) memcpy(jpeg + k, (uint8_t[]){ 0xFF, 0xFE, 0, 2 }, 4);
    assert(!frame_of(jpeg, sizeof jpeg, &w, &h, &right));
    jpeg[0] = 0; assert(!frame_of(jpeg, sizeof jpeg, &w, &h, &right));

    /* How they end: fine, stopped by playback, and a failure, after which stock refuses them again. */
    head(6880, 4592, 0x21, 300);
    #define ENDS(result, time, stop) (job(0, 3440, 2296, PICTURE), record[0x24] = (result), record[0x21] = !(result) && !(stop), out_of_time = (time), stopped = (stop), check(6880, 4592))
    const uint32_t done = state.done, left = state.left;
    record[0x24] = 0; state.failed = 0; state.running = 0;
    assert(!ENDS(0, 0, 0) && state.done == done + 1 && !ENDS(0, 0, 1) && state.left == left + 1 && !ENDS(1, 0, 1) && state.left == left + 2 && !state.failed);
    job(0, 3440, 2296, PICTURE); assert(!check(6880, 4592) && state.left == left + 3 && state.done == done + 1);       /* stopped, and forgotten */
    assert(ENDS(0, 2, 1) == 1 && state.failed == 1 && state.result == 0x20 && state.why == WHY_FAILED && check(6880, 4592) == 1);
    state.failed = 0; assert(ENDS(1, 0, 0) == 1 && state.failed == 1 && check(6240, 4160) == 0);
    state.failed = 0; state.running = 0; memset(record, 0, sizeof record); out_of_time = stopped = 0;
    full_size();
    puts("fine");
    return 0;
}
