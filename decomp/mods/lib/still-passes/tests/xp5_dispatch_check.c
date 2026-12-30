#include <assert.h>
#include <string.h>
#include "../xp5/dispatch.h"

static unsigned runs;
static bool enabled;
static const FM_StillFilm film = {.recorded = true, .film = 20};

static int hidden(unsigned int owner)
{
    return owner != 1;
}

static bool active(void *ctx, const FM_StillShot *shot)
{
    (void)ctx;
    assert(shot->origin == FM_STILL_CAPTURE && shot->output == FM_STILL_JPEG);
    assert(shot->film == &film);
    ++runs;
    return enabled;
}

static uint32_t band_rows(void *ctx, const FM_StillDescription *desc)
{
    (void)ctx;
    assert(desc->saved.width == desc->width && desc->saved.height == desc->height);
    return desc->height;
}

static const FM_StillXP5Layout layout = {
    .window_start = 0x2a800000, .second_buffer_start = 0x2f600000, .window_end = 0x34670000,
    .page_size = 4096, .max_buffer_bytes = 0x4d5b000,
};

static const FM_StillXP5Frame large = {
    .plane = 0x2a800000, .bytes = 0x4d5b000, .width_bytes = 15456,
    .height = 5152, .stride = 15744, .flags = 0x03100402,
};

static void check_window(void)
{
    FM_StillXP5Frame view;
    FM_StillRect panoramic = {0, 1148, 7728, 2856};
    assert(FM_StillXP5Window(&layout, &large, panoramic, &view));
    assert(view.plane == large.plane + 1148 * large.stride && view.width_bytes == large.width_bytes);
    assert(view.height == 2856 && view.stride == large.stride && view.flags == large.flags);
    assert(view.bytes == large.bytes - 1148 * large.stride);

    FM_StillRect inset = {128, 0, 7472, 5152};
    assert(FM_StillXP5Window(&layout, &large, inset, &view));
    assert(view.plane == large.plane + 256 && view.bytes == large.bytes - 256);
    assert(view.width_bytes == 14944 && view.height == 5152);
    assert(view.bytes >= (view.height - 1) * view.stride + view.width_bytes);
    FM_StillRect invalid[] = {
        {0, 0, 0, 8}, {2, 0, 100, 8}, {64, 0, 7728, 8}, {0, 1, 640, 120},
        {0, 0, 7711, 8}, {0, 0, 64, 7}, {0, 5150, 64, 8}, {0, 0, 64, 0},
        {0, 0, UINT32_MAX - 1, 8}, {0, UINT32_MAX - 1, 64, 8},
    };
    for (unsigned int i = 0; i < sizeof invalid / sizeof invalid[0]; ++i)
        assert(!FM_StillXP5Window(&layout, &large, invalid[i], &view));
    FM_StillXP5Frame bad = large;
    bad.bytes--;
    assert(!FM_StillXP5Window(&layout, &bad, inset, &view));
    bad = large;
    bad.primary_selector = 1;
    assert(!FM_StillXP5Window(&layout, &bad, inset, &view));
    assert(view.plane == large.plane + 256 && view.bytes == large.bytes - 256);
}

static void check_qualification(void)
{
    FM_StillXP5Mapping mapped = {0};
    assert(FM_StillXP5Qualify(&layout, &large, &mapped) == FM_STILL_XP5_QUALIFIED);
    assert(mapped.page_start == large.plane && mapped.page_bytes == large.bytes);
    assert(mapped.crop_offset == 0);
    FM_StillXP5Frame frame = large;
    frame.plane = 0x2f600000;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_QUALIFIED);

    /* SP2 trial 2 at 70 s and 80 s retained the last primary descriptor. */
    frame = large;
    frame.width_bytes = 10944;
    frame.height = 3648;
    frame.bytes = 0x36c6000;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_QUALIFIED);
    frame.width_bytes = 7776;
    frame.height = 2592;
    frame.bytes = 0x26eb000;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_QUALIFIED);

    /* Alternate aspect ratio geometry and padded pitches are synthetic. */
    const uint32_t sizes[][2] = {
        {7728, 4344}, {5472, 3080}, {3888, 2184},
        {5152, 5152}, {3648, 3648}, {2592, 2592},
        {6864, 5152}, {4864, 3648}, {3456, 2592}, {7728, 2856},
    };
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        frame.width_bytes = sizes[i][0] * 2;
        frame.height = sizes[i][1];
        frame.stride = (frame.width_bytes + 255) & ~255u;
        frame.bytes = frame.height * frame.stride;
        frame.flags = 0x0b100402;
        assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_QUALIFIED);
        assert(mapped.page_bytes == ((frame.bytes + 4095u) & ~4095u));
    }

    /* V1 recorded a RAW preview in the same format family as the primary. */
    frame = (FM_StillXP5Frame){
        .plane = 0x72001000, .bytes = 0x18cc000, .width_bytes = 8832,
        .height = 2944, .stride = 8832, .flags = 0x03100402, .secondary_selector = 1,
    };
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_SELECTORS);
    frame = (FM_StillXP5Frame){
        .plane = 0x77d73000, .bytes = 0x9600, .width_bytes = 320,
        .height = 120, .stride = 320, .flags = 0x100402, .primary_selector = 1,
    };
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_SELECTORS);
    /* HEIF trial 3 recorded the two plane addresses and packed 10-bit pitch. */
    frame = (FM_StillXP5Frame){
        .plane = 0x2a800000, .second_plane = 0x2dbe4000,
        .bytes = 0x3392000, .width_bytes = 15456, .height = 5152,
        .stride = 10496, .flags = 0x03080402,
    };
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_FLAGS);
    frame = large;
    frame.second_plane = 0x2c000000;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_FLAGS);

    frame = large;
    frame.width_bytes |= 2;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_GEOMETRY);
    frame.width_bytes = large.width_bytes;
    frame.stride = frame.width_bytes - 4;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_GEOMETRY);
    frame.stride = large.stride;
    --frame.bytes;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_SIZE);
    frame.height = UINT32_MAX;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_SIZE);
    frame = large;
    frame.plane = layout.window_start - 4096;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_BUFFER);
    frame.plane = layout.window_start + 2;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_GEOMETRY);
    frame.plane = layout.window_start + 300;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_GEOMETRY);
    frame.plane = layout.window_start + large.stride;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_SIZE);
    frame.plane = layout.window_end - 4096;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) != FM_STILL_XP5_QUALIFIED);
    frame.plane = layout.window_start;
    frame.bytes = layout.second_buffer_start - layout.window_start + 1;
    assert(FM_StillXP5Qualify(&layout, &frame, &mapped) == FM_STILL_XP5_MAPPING);

    /* A gap after the first slot must never be treated as image data. */
    FM_StillXP5Layout separated = layout;
    separated.second_buffer_start += 0x1000000;
    separated.window_end += 0x1000000;
    frame = large;
    frame.plane += 5200 * frame.stride;
    frame.height = 1;
    frame.bytes = frame.stride;
    assert(FM_StillXP5Qualify(&separated, &frame, &mapped) == FM_STILL_XP5_SIZE);
    frame.plane = separated.second_buffer_start;
    assert(FM_StillXP5Qualify(&separated, &frame, &mapped) == FM_STILL_XP5_QUALIFIED);

    FM_StillXP5Layout single = layout;
    single.window_end = single.second_buffer_start;
    assert(FM_StillXP5Qualify(&single, &large, &mapped) == FM_STILL_XP5_QUALIFIED);
    frame.plane = single.window_end;
    assert(FM_StillXP5Qualify(&single, &frame, &mapped) == FM_STILL_XP5_BUFFER);
}

static void check_crops(void)
{
    const struct {
        uint32_t offset, width, height, page_offset, page_bytes;
    } crops[] = {
        /* SP3 trial 1, X-E5 1.12 primary JPEGs in 16:9, 1:1, and 4:3. */
        {0x610e00, 15456, 4344, 0x610000, 0x413b000},
        {0xa20, 10304, 5152, 0, 0x4d5b000},
        {0x360, 13728, 5152, 0, 0x4d5b000},
        /* Synthetic 65:24 center crop, and a crop with both offsets. */
        {1148 * 15744, 15456, 2856, 0x113c000, 0x2ae3000},
        {2 * 15744 + 512, 400, 2, 0x7000, 0x5000},
    };
    FM_StillXP5Frame view_sized = large;
    view_sized.plane = 0x2ae10e00;
    view_sized.bytes = 0x4139400;
    view_sized.height = 4344;
    FM_StillXP5Mapping mapped = {0};
    assert(FM_StillXP5Qualify(&layout, &view_sized, &mapped) == FM_STILL_XP5_QUALIFIED);
    assert(mapped.page_start == 0x2ae10000 && mapped.page_bytes == 0x413b000);
    assert(mapped.crop_offset == 0x610e00);
    view_sized.plane += 1000u * view_sized.stride;
    assert(FM_StillXP5Qualify(&layout, &view_sized, &mapped) == FM_STILL_XP5_SIZE);

    for (size_t i = 0; i < sizeof(crops) / sizeof(crops[0]); ++i) {
        for (unsigned second = 0; second < 2; ++second) {
            uintptr_t base = second ? layout.second_buffer_start : layout.window_start;
            FM_StillXP5Frame frame = large;
            frame.plane = base + crops[i].offset;
            frame.width_bytes = crops[i].width;
            frame.height = crops[i].height;
            frame.flags = second ? 0x0b100402 : 0x03100402;
            FM_StillXP5Mapping mapping = {0};
            assert(FM_StillXP5Qualify(&layout, &frame, &mapping) == FM_STILL_XP5_QUALIFIED);
            assert(mapping.crop_offset == crops[i].offset);
            assert(mapping.page_start == base + crops[i].page_offset);
            assert(mapping.page_bytes == crops[i].page_bytes);
        }
    }
}

/* The photo record's numbers, not the menus' (there CLASSIC CHROME is 14 and ACROS 20). */
static void check_films(void)
{
    static const struct { uint32_t value; const char *name; } films[] = {
        {0x00, "PROVIA"}, {0x0b, "PRO Neg."}, {0x0d, "CLASSIC CHROME"}, {0x0e, "ACROS"}, {0x11, "ACROS"},
        {0x12, "ETERNA"}, {0x13, "CLASSIC Neg."}, {0x14, "ETERNA BLEACH BYPASS"}, {0x16, "REALA ACE"},
    };
    for (size_t i = 0; i < sizeof films / sizeof films[0]; ++i)
        assert(!strcmp(FM_StillXP5FilmName(FM_StillXP5Film(films[i].value).film), films[i].name));
    static const uint32_t unknown[] = {0x02, 0x17, UINT32_MAX};
    for (size_t i = 0; i < sizeof unknown / sizeof unknown[0]; ++i) {
        const FM_StillFilm none = FM_StillXP5Film(unknown[i]);
        assert(!none.recorded && none.film == FM_STILL_NO_FILM && !FM_StillXP5FilmName(none.film));
    }
}

/* A run of the passes on a counter: each step costs `step`, each sleep `nap`. */
static void check_share(void)
{
    const uint64_t step = 7, nap = 5, budget = 100;
    FM_StillXP5Share share = {.slice = 30, .resumed = 1000};
    uint64_t now = 1000, longest = 0, stretch = 0;
    unsigned int naps = 0, steps = 0;
    while (FM_StillXP5Worked(&share, 1000, now) < budget) {
        now += step;
        stretch += step;
        ++steps;
        longest = stretch > longest ? stretch : longest;
        if (FM_StillXP5ShareDue(&share, now)) {
            const uint64_t asleep = now;
            now += nap;
            FM_StillXP5ShareResume(&share, asleep, now);
            stretch = 0;
            ++naps;
        }
    }
    /* No stretch of work outlasts a slice by more than the step that ends it. */
    assert(naps == 3 && longest < share.slice + step);
    /* The time asleep is not the passes' own: the budget allows the same steps as without it. */
    assert(steps == (budget + step - 1) / step && share.lent == naps * nap);
    /* An unknown counter rate gives a slice of 0: due at once, so the passes still give way. */
    share = (FM_StillXP5Share){.resumed = 1000};
    assert(FM_StillXP5ShareDue(&share, 1000));
}

/* Bands worked of two. The counter starts at 1040 for a run begun at 1000; a sleep takes 100 and a band 60. */
static unsigned int bands_worked(bool shared, bool committed)
{
    FM_StillXP5Share share = {.slice = 30, .resumed = 1000};
    uint64_t now = 1040;
    unsigned int worked = 0;
    while (worked < 2) {
        if (shared && FM_StillXP5ShareDue(&share, now)) {
            const uint64_t asleep = now;
            now += 100;
            FM_StillXP5ShareResume(&share, asleep, now);
        }
        if (!FM_StillXP5MayGoOn(&share, 1000, now, 100, committed))
            break;
        now += 60;
        ++worked;
    }
    return worked;
}

/* The second checkpoint finds exactly the budget used, with or without sleep:
 * read-only work must not start another band, and a run that writes must. */
static void check_budget_edge(void)
{
    assert(bands_worked(true, false) == 1 && bands_worked(false, false) == 1);
    assert(bands_worked(true, true) == 2 && bands_worked(false, true) == 2);
}

int main(void)
{
    check_films();
    check_share();
    check_budget_edge();
    assert(FM_StillXP5Budget(9800000, 500) == 4900000);
    assert(FM_StillXP5Budget(1000000000, 500) == 500000000);
    assert(FM_StillXP5Budget(0, 500) == 0);
    assert(FM_StillXP5Budget(1ull << 32, 500) == 0);
    assert(FM_StillXP5ResolveFrequency(0) == 9800000);
    assert(FM_StillXP5ResolveFrequency(24000000) == 24000000);
    assert(FM_StillXP5ResolveFrequency(1000000000) == 1000000000);
    assert(FM_StillXP5Budget(FM_StillXP5ResolveFrequency(0), 500) == 4900000);
    check_qualification();
    check_window();
    check_crops();
    FM_StillXP5Frame frame = large;
    const FM_StillProvider provider = {.band_rows = band_rows};
    FM_StillEntry entry;
    FM_StillChain chain = {.provider = &provider, .entries = &entry, .capacity = 1};
    const FM_StillPass pass = {.active = active};
    assert(FM_StillRegister(&chain, 1, 1, &pass) == FM_STILL_REGISTERED);

    assert(!FM_StillXP5NeedsPlane(&chain, &frame, &film));
    enabled = true;
    assert(FM_StillXP5NeedsPlane(&chain, &frame, &film));
    const FM_StillFeature off = {.owner = 2, .hidden = hidden};
    entry.feature = &off;
    assert(!FM_StillXP5NeedsPlane(&chain, &frame, &film));
    assert(runs == 2);
    entry.feature = NULL;
    runs = 0;

    FM_StillXP5Counts counts = {0};
    for (unsigned index = 0; index < 6; ++index) {
        frame.width_bytes = 15456 - index * 512;
        frame.height = 5152 - index * 256;
        frame.bytes = frame.height * frame.stride;
        FM_StillReceipt receipt = {0};
        assert(FM_StillXP5Offer(&chain, &receipt, &counts, &frame, &film) == FM_STILL_UNCHANGED);
        assert(FM_StillXP5Offer(&chain, &receipt, &counts, &frame, &film) == FM_STILL_UNCHANGED);
        assert(counts.offered == index + 1 && runs == index + 1);
    }
    assert(counts.applied == 0 && counts.withheld == 0);
    return 0;
}
