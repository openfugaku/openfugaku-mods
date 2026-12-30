/* One SD card is one medium, over a sleep too; another SD card, or one that a
 * computer changed, is a new one. The real lib/cardio, medium.c, presence.c
 * and directory.c run on the stock storage service of stock.c. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "stock.h"
#include "fake.h"
#include "fm_camera_state.h"
#include "fm_cardio_events.h"
#include "fm_cardio_folder.h"
#include "fm_work.h"
#include "fm_cardio.h"

void host_emit(const char *event, const void *payload);
void host_subscribe(const char *event, void (*handler)(const void *));
void FM_Work_phaseArrived(unsigned int arrived);

static struct stock_sd_card one = {.identity = {0, 3, 'S', 'D', 1}}, other = {.identity = {0, 3, 'S', 'D', 2}};

/* ---- A settings document, kept as lib/settings keeps one ------------------ */
static char ram[FILE_BYTES + 1], previous[FILE_BYTES + 1];
static struct FM_CardioJob loader, writer;
static FM_CardioMedium loaded_from;
static unsigned int loads;
static struct FM_CardioFileContent content = {.job = &writer, .data = ram, .previous = previous};
static struct FM_CardioFolder document = {.folder = "FUJIMOD", .pattern = "SETTINGS.JSN", .content = &content};
static struct FM_CardioFolder films = {.folder = "FUJIMOD\\FILMS", .pattern = "*.*"};

static void load(void)
{
    static char text[FILE_BYTES + 1];
    const FM_CardioMedium medium = FM_CardioCurrentMedium();
    assert(!FM_Cardio_read(&loader, "FUJIMOD", "SETTINGS.JSN", text, sizeof text));
    stock_run();
    assert(loader.state == FM_CARDIO_DONE);
    strcpy(ram, text);
    content.length = (unsigned int)strlen(ram);
    loaded_from = medium;
    loads++;
}

static void write_document(void)
{
    assert(!FM_Cardio_writeAt(&writer, loaded_from, "FUJIMOD", "SETTINGS.JSN", ram, (int)strlen(ram), 0));
}

/* A write in place never shortens the file: newlines fill it to its size. */
static void edit(const char *text)
{
    strcpy(previous, ram);
    strcpy(ram, text);
    for (size_t at = strlen(ram); at < content.length; ram[++at] = 0) ram[at] = '\n';
    content.previous_length = content.length;
    content.length = (unsigned int)strlen(ram);
    write_document();
}

/* What the owner does once the SD card can be used. */
static void follow(void)
{
    stock_run();
    assert(FM_CardioCurrentMedium());
    if (FM_CardioCheckMedium(loaded_from) == FM_CARDIO_STALE_MEDIUM) load();
    else if (writer.state == FM_CARDIO_FAILED) write_document();
    stock_run();
    assert(writer.state != FM_CARDIO_FAILED || writer.status == FM_CARDIO_WRITES_REFUSED);
}

static bool on_sd_card(struct stock_sd_card *sd_card, const char *text)
{
    const struct stock_file *file = stock_file(sd_card, "FUJIMOD", "SETTINGS.JSN");
    return file && file->bytes >= strlen(text) && !memcmp(file->data, text, strlen(text));
}

static void quiet(int idle)
{
    stock_rec_idle = idle;
    host_emit("FM_CameraStateChanged", 0);
}

/* 2.5 sectors of one letter. */
static const char *filled(char letter, unsigned int bytes)
{
    static char text[2][FILE_BYTES + 1];
    static int turn;
    char *out = text[turn ^= 1];
    memset(out, letter, bytes);
    out[bytes] = 0;
    return out;
}

/* What our tasks may do at any moment, here while stock opens storage. */
static unsigned int openings;
static void tick_while_opening(void)
{
    static struct FM_CardioJob probe;
    static char text[16];
    const unsigned int before = stock_waiting();
    openings++;
    assert(!FM_CardioCurrentMedium() && !FM_CardioCurrentMount() && !FM_Cardio_ready());
    assert(!FM_cardState().mounted);
    assert(FM_CardioCheckMedium(loaded_from) != FM_CARDIO_MEDIUM_OK);
    probe.state = FM_CARDIO_IDLE;
    assert(FM_Cardio_read(&probe, "FUJIMOD", "SETTINGS.JSN", text, sizeof text));
    /* Refused, or answered as for a medium that is gone. */
    (void)FM_Cardio_writeAt(&probe, loaded_from, "FUJIMOD", "SETTINGS.JSN", ram, (int)strlen(ram), 0);
    probe.state = FM_CARDIO_IDLE;
    host_emit("FM_CameraStateChanged", 0);
    if (fake_armed) {
        fake_advance(fake_last_ms);
        fake_fire();
    }
    assert(stock_waiting() == before);
}

/* What the owners of the two folders are asked to read again. */
static unsigned int document_again, films_again;
static void read_document_again(struct FM_CardioFolder *folder)
{
    assert(folder == &document && !FM_Cardio_ready());
    document_again++;
}
static void read_films_again(struct FM_CardioFolder *folder)
{
    assert(folder == &films && !FM_Cardio_ready());
    films_again++;
}

static void start_up(void)
{
    stock_opening = tick_while_opening;
    stock_put(&one, "FUJIMOD", "SETTINGS.JSN", filled('a', 1280), 10);
    stock_put(&one, "FUJIMOD\\FILMS", "CLASSIC.CUB", "film", 11);
    stock_put(&other, "FUJIMOD", "SETTINGS.JSN", filled('o', 1280), 10);
    stock_put(&other, "FUJIMOD\\FILMS", "CLASSIC.CUB", "film", 11);
    host_emit("FM_BootSettings", 0);
    assert(FM_Work_prepare());
    FM_Work_phaseArrived(FM_PHASE_MAIN);
    FM_Cardio_watchFolder(&document, read_document_again);
    FM_Cardio_watchFolder(&films, read_films_again);
    stock_insert(&one);
}

static void power_on(void)
{
    start_up();
    load();
    stock_run();
    assert(on_sd_card(&one, ram));
}

/* ---- Scenarios ------------------------------------------------------------ */
static void expect_same(FM_CardioMedium medium)
{
    assert(FM_CardioCurrentMedium() == medium && loads == 1);
    assert(FM_CardioCheckMedium(loaded_from) == FM_CARDIO_MEDIUM_OK);
}

static void same_sd_card(void)
{
    const FM_CardioMedium medium = loaded_from;
    for (int i = 0; i < 3; i++) {
        const unsigned int before = stock_listings;
        const FM_CardioMount mount = FM_CardioCurrentMount();
        stock_sleep();
        assert(mount && !FM_CardioCurrentMount());
        assert(FM_CardioCheckMedium(medium) == FM_CARDIO_NO_MEDIUM);
        stock_wake(&one);
        follow();
        expect_same(medium);
        assert(stock_listings == before + 2);      /* one for each folder */
        assert(FM_CardioCurrentMount() && FM_CardioCurrentMount() != mount);
        edit(filled((char)('b' + i), 1280));
        stock_run();
        assert(writer.state == FM_CARDIO_DONE && on_sd_card(&one, ram));
    }
}

static void expect_other(struct stock_sd_card *sd_card, FM_CardioMedium before)
{
    static char kept[FILE_BYTES + 1];
    strcpy(kept, ram);
    stock_run();
    /* A save that still belongs to the SD card before may not land here. */
    assert(FM_CardioCheckMedium(before) == FM_CARDIO_STALE_MEDIUM);
    write_document();
    stock_run();
    assert(writer.state == FM_CARDIO_FAILED && writer.status == FM_CARDIO_WRITES_REFUSED);
    follow();
    assert(loads == 2 && loaded_from != before && on_sd_card(sd_card, ram) && strcmp(kept, ram));
    /* Saving works again, without a power cycle. */
    edit(filled('z', 1280));
    stock_run();
    assert(writer.state == FM_CARDIO_DONE && on_sd_card(sd_card, ram));
}

static void swapped_asleep(void)
{
    const FM_CardioMedium before = loaded_from;
    stock_sleep();
    stock_wake(&other);
    expect_other(&other, before);
    assert(on_sd_card(&one, filled('a', 1280)));
}

static void swapped_awake(void)
{
    const FM_CardioMedium before = loaded_from;
    stock_eject();
    stock_run();
    stock_insert(&other);
    expect_other(&other, before);
    assert(on_sd_card(&one, filled('a', 1280)));
}

static void removed_asleep(void)
{
    const FM_CardioMedium before = loaded_from;
    stock_sleep();
    stock_wake(0);
    stock_run();
    assert(!FM_CardioCurrentMedium());
    stock_put(&one, "FUJIMOD", "SETTINGS.JSN", filled('c', 1280), 10);
    stock_insert(&one);
    expect_other(&one, before);
}

static void changed_on_a_computer(void)
{
    const FM_CardioMedium before = loaded_from;
    stock_sleep();
    stock_put(&one, "FUJIMOD", "SETTINGS.JSN", filled('c', 1280), 40);
    stock_wake(&one);
    expect_other(&one, before);
}

static void film_added_on_a_computer(void)
{
    stock_sleep();
    stock_put(&one, "FUJIMOD\\FILMS", "NEW.CUB", "film", 40);
    stock_wake(&one);
    follow();
    assert(loads == 2);
}

/* The camera sleeps before each request of a save, and inside its write. */
static void cut(unsigned int bytes, int before, int inside, bool missing)
{
    if (missing) {
        stock_file(&one, "FUJIMOD", "SETTINGS.JSN")->exists = false;
        stock_sleep();
        stock_wake(&one);
        stock_run();
        loaded_from = FM_CardioCurrentMedium();
        assert(!FM_Cardio_read(&loader, "FUJIMOD", "SETTINGS.JSN", previous, sizeof previous));
        stock_run();
        assert(loader.state == FM_CARDIO_FAILED && loader.status == 6);
        ram[0] = 0;
        content.length = 0;
    }
    const FM_CardioMedium medium = loaded_from;
    stock_sleep_before = before;
    stock_sleep_inside_bytes = inside;
    edit(filled('n', bytes));
    stock_run();
    stock_sleep_before = -1;
    if (!stock_asleep) {
        assert(writer.state == FM_CARDIO_DONE);
        printf("complete\n");                       /* the save has fewer requests */
        return;
    }
    /* Done: the camera slept before the listing that follows the save. */
    assert(writer.state == FM_CARDIO_DONE || writer.status == FM_CARDIO_INTERRUPTED);
    stock_wake(&one);
    follow();
    expect_same(medium);
    assert(!strncmp(ram, filled('n', bytes), bytes));
    assert(writer.state == FM_CARDIO_DONE && on_sd_card(&one, ram));
}

/* The save was cut off, and then a computer replaced the file. */
static void cut_then_changed(void)
{
    const FM_CardioMedium before = loaded_from;
    stock_sleep_inside_bytes = 512;
    edit(filled('n', 1280));
    stock_run();
    stock_put(&one, "FUJIMOD", "SETTINGS.JSN", filled('c', 1280), 40);
    stock_wake(&one);
    expect_other(&one, before);
}

static void unreadable_identity(void)
{
    memset(one.identity, 0, sizeof one.identity);
    stock_sleep();
    stock_wake(&one);
    follow();
    assert(loads == 2);
    /* Two unreadable ones are not equal either. */
    stock_sleep();
    stock_wake(&one);
    follow();
    assert(loads == 3);
}

/* The shutter goes first: no request runs, and what is in RAM stays. */
static void photo_after_the_wake(void)
{
    const FM_CardioMedium medium = loaded_from;
    stock_sleep();
    quiet(0);
    stock_wake(&one);
    const unsigned int before = stock_requests;
    stock_run();
    assert(stock_requests == before);
    assert(FM_CardioCheckMedium(medium) == FM_CARDIO_NO_MEDIUM);    /* not stale: nothing unloads */
    quiet(1);
    follow();
    expect_same(medium);
}

/* The shutter is pressed while the listing waits in stock's queue. */
static void photo_during_the_listing(void)
{
    const FM_CardioMedium medium = loaded_from;
    stock_sleep();
    stock_wake(&one);
    const unsigned int before = stock_listings;
    while (stock_listings == before) {
        assert(fake_armed);
        fake_advance(fake_last_ms);
        fake_fire();
    }
    quiet(0);
    stock_run();
    assert(FM_CardioCheckMedium(medium) == FM_CARDIO_NO_MEDIUM && stock_listings == before + 1);
    quiet(1);
    follow();
    expect_same(medium);
}

static void asleep_again_during_the_listing(void)
{
    const FM_CardioMedium medium = loaded_from;
    stock_sleep();
    stock_sleep_before = 0;
    stock_wake(&one);
    stock_run();
    assert(stock_asleep);
    stock_wake(&one);
    follow();
    expect_same(medium);
}

/* A read that the sleep ended says nothing about the file. */
static void read_cut_off(void)
{
    static char text[64];
    for (int request = 0; request < 3; request++) {
        const FM_CardioMedium medium = loaded_from;
        assert(!FM_Cardio_read(&loader, "FUJIMOD\\FILMS", "CLASSIC.CUB", text, sizeof text));
        stock_sleep_before = request;
        stock_run();
        assert(stock_asleep && loader.state == FM_CARDIO_FAILED && loader.status == FM_CARDIO_INTERRUPTED);
        stock_wake(&one);
        follow();
        expect_same(medium);
    }
}

/* Without a write time nothing proves the file unchanged: it is read again. */
static void no_write_time(void)
{
    stock_sleep();
    stock_file(&one, "FUJIMOD\\FILMS", "CLASSIC.CUB")->written = 0;
    stock_wake(&one);
    follow();
    assert(loads == 2 && !films_again);         /* the list before had one */
    for (unsigned int i = 1; i < 4; i++) {
        stock_sleep();
        stock_wake(&one);
        follow();
        assert(loads == 2 && films_again == i);
    }
}

/* No request of ours may reach the slot, and nobody is told of an SD card. */
static void expect_unusable(void)
{
    static struct FM_CardioJob probe;
    static char text[16];
    const unsigned int before = stock_requests;
    stock_run();
    assert(!FM_CardioCurrentMedium() && !FM_CardioCurrentMount() && !FM_Cardio_ready());
    assert(!FM_cardState().mounted);
    assert(FM_CardioCheckMedium(loaded_from) != FM_CARDIO_MEDIUM_OK);
    probe.state = FM_CARDIO_IDLE;
    assert(FM_Cardio_read(&probe, "FUJIMOD", "SETTINGS.JSN", text, sizeof text));
    probe.state = FM_CARDIO_IDLE;
    (void)FM_Cardio_writeAt(&probe, loaded_from, "FUJIMOD", "SETTINGS.JSN", ram, (int)strlen(ram), 0);
    stock_run();
    assert(probe.state != FM_CARDIO_DONE && stock_requests == before);
}

/* The contact bounces, stock opens storage again, and the next sleep brings another SD card. */
static void swapped_after_a_bounce(void)
{
    stock_bounce();
    expect_unusable();
    stock_reopen();
    follow();
    assert(loads == 2);
    loads = 1;
    const FM_CardioMedium before = loaded_from;
    stock_sleep();
    stock_wake(&other);
    expect_other(&other, before);
}

/* A save waits for the SD card that the camera slept with. */
static void leave_a_save(void)
{
    stock_sleep_before = 0;
    edit(filled('n', 1280));
    stock_run();
    assert(stock_asleep && writer.state == FM_CARDIO_FAILED && writer.status == FM_CARDIO_INTERRUPTED);
}

static void save_waits_same(void)
{
    const FM_CardioMedium medium = loaded_from;
    leave_a_save();
    stock_wake(&one);
    assert(openings == 6);
    follow();
    expect_same(medium);
    assert(writer.state == FM_CARDIO_DONE && on_sd_card(&one, filled('n', 1280)));
}

static void save_waits_swapped(void)
{
    const FM_CardioMedium before = loaded_from;
    leave_a_save();
    stock_wake(&other);
    expect_other(&other, before);
    assert(on_sd_card(&one, filled('a', 1280)));
}

/* Stock opens the workspace again without a close, for a sleep that ended early. */
static void reopened(void)
{
    const FM_CardioMedium medium = loaded_from;
    const FM_CardioMount mount = FM_CardioCurrentMount();
    stock_reopen();
    follow();
    expect_same(medium);
    assert(FM_CardioCurrentMount() != mount);
}

/* The next SD card is in while stock still holds the file system and the
 * identity of the last one. */
static void swap(void)
{
    stock_contact(0);
    stock_slot = &other;
    stock_contact(1);
}

static void swapped_before_the_close(void)
{
    const FM_CardioMedium before = loaded_from;
    swap();
    expect_unusable();
    stock_close();
    expect_unusable();
    stock_mount();
    expect_other(&other, before);
    assert(on_sd_card(&one, filled('a', 1280)));
}

/* As above, and stock opens storage again without a close. */
static void swapped_before_a_reopen(void)
{
    const FM_CardioMedium before = loaded_from;
    swap();
    expect_unusable();
    stock_reopen();
    expect_other(&other, before);
}

/* The swap falls into stock's opening: what it has read is of either SD card. */
static int swap_at_opening;
static void swap_while_opening(void)
{
    if (swap_at_opening-- == 0) swap();
}
static void swapped_during_the_opening(void)
{
    const FM_CardioMedium before = loaded_from;
    stock_opening = swap_while_opening;
    for (int i = 0; i < 3; i++) {
        stock_sleep();
        swap_at_opening = i;
        stock_wake(&one);
        expect_unusable();
    }
    stock_reopen();
    expect_other(&other, before);
    assert(on_sd_card(&one, filled('a', 1280)));
}

/* Storage closes, and opens on another SD card, just after a save was let in. */
static bool swap_at_the_start;
static void job_started(const void *event)
{
    (void)event;
    if (!swap_at_the_start) return;
    swap_at_the_start = false;
    stock_close();
    stock_slot = &other;
    stock_mount();
}

static void swapped_after_the_check(void)
{
    const FM_CardioMedium before = loaded_from;
    host_subscribe("FM_CardJobStarted", job_started);
    swap_at_the_start = true;
    edit(filled('n', 1280));
    assert(writer.state == FM_CARDIO_FAILED && writer.status == FM_CARDIO_INTERRUPTED && !stock_waiting());
    expect_other(&other, before);
}

/* The contact bounces while the mount is still being compared. */
static void bounce_while_deciding(void)
{
    stock_sleep();
    stock_wake(&one);
    stock_bounce();
    expect_unusable();
    stock_reopen();
    follow();
    assert(loads == 2 && FM_cardState().mounted);
    edit(filled('z', 1280));
    stock_run();
    assert(writer.state == FM_CARDIO_DONE && on_sd_card(&one, ram));
}

/* Out means out, also before stock has closed storage. */
static void taken_out_and_not_closed(void)
{
    stock_contact(0);
    assert(!FM_CardioCurrentMedium() && !FM_Cardio_ready());
    write_document();
    assert(writer.state == FM_CARDIO_FAILED && writer.status == FM_CARDIO_WRITES_REFUSED && !stock_waiting());
}

/* One read of ours, and the camera sleeps before anything was listed. */
static FM_CardioMedium read_and_sleep(void)
{
    static char text[FILE_BYTES + 1];
    const FM_CardioMedium medium = FM_CardioCurrentMedium();
    const unsigned int before = stock_listings;
    writer.state = FM_CARDIO_IDLE;
    assert(!FM_Cardio_read(&writer, "FUJIMOD", "SETTINGS.JSN", text, sizeof text));
    while (stock_step()) {}
    assert(writer.state == FM_CARDIO_DONE && stock_listings == before);
    strcpy(ram, text);
    content.length = (unsigned int)strlen(ram);
    loaded_from = medium;
    loads = 1;
    stock_sleep();
    return medium;
}

/* Power on, and POWER off within seconds: the first start of a release. */
static void asleep_before_the_first_list(void)
{
    const FM_CardioMedium medium = read_and_sleep();
    stock_wake(&one);
    follow();
    expect_same(medium);
    assert(!document_again && films_again == 1);        /* the document's text is its own proof */
    /* The list taken at that mount holds: the next sleep reads nothing again. */
    stock_sleep();
    stock_wake(&one);
    follow();
    expect_same(medium);
    assert(!document_again && films_again == 1);
}

static void asleep_before_the_first_read(void)
{
    const FM_CardioMedium medium = loaded_from = FM_CardioCurrentMedium();
    loads = 1;
    stock_sleep();
    stock_wake(&one);
    follow();
    expect_same(medium);
    assert(document_again == 1 && films_again == 1);
}

/* It is the same SD card, and what a computer changed is read again. */
static void film_added_before_the_first_list(void)
{
    const FM_CardioMedium medium = read_and_sleep();
    stock_put(&one, "FUJIMOD\\FILMS", "NEW.CUB", "film", 40);
    stock_wake(&one);
    follow();
    expect_same(medium);
    assert(films_again == 1);
}

static void changed_before_the_first_list(void)
{
    const FM_CardioMedium before = read_and_sleep();
    stock_put(&one, "FUJIMOD", "SETTINGS.JSN", filled('c', 1280), 40);
    stock_wake(&one);
    expect_other(&one, before);
    assert(!films_again);                               /* all of it is read for the new medium */
}

static void swapped_before_the_first_list(void)
{
    const FM_CardioMedium before = read_and_sleep();
    stock_wake(&other);
    expect_other(&other, before);
    assert(!films_again && on_sd_card(&one, filled('a', 1280)));
}

/* The request survives a mount that ends before it was settled. */
static void asleep_twice_before_the_first_list(void)
{
    const FM_CardioMedium medium = read_and_sleep();
    for (int request = 0; request < 8; request++) {
        stock_sleep_before = request;
        stock_wake(&one);
        stock_run();
        stock_sleep_before = -1;
        if (!stock_asleep) break;
        assert(!FM_CardioCurrentMedium());
    }
    if (stock_asleep) stock_wake(&one);
    follow();
    expect_same(medium);
    assert(films_again == 1);
}

/* A film is saved, and the sleep comes before the list, or inside the save. */
static void film_save_then_sleep(void)
{
    static struct FM_CardioJob save;
    static char text[] = "a film of ours";
    const FM_CardioMedium medium = loaded_from;
    for (int request = 0; request < 12; request++) {
        const unsigned int before = films_again;
        save.state = FM_CARDIO_IDLE;
        assert(!FM_Cardio_writeAt(&save, medium, "FUJIMOD\\FILMS", "MINE.CUB", text, sizeof text - 1, 0));
        for (int i = 0; i < request && stock_step(); i++) {}
        const bool done = save.state == FM_CARDIO_DONE;
        stock_sleep();
        stock_run();                                    /* stock's answers to what was still queued */
        assert(done || (save.state == FM_CARDIO_FAILED && save.status == FM_CARDIO_INTERRUPTED));
        stock_wake(&one);
        follow();
        expect_same(medium);
        assert(films_again == before + 1);
        if (done) return;
    }
    assert(!"the save never ends");
}

static int registered(FM_WorkDrain drain, void *context_) { (void)drain; (void)context_; return 0; }
static int never(void) { return 0; }
static const struct FM_WorkWiring wiring = {registered, never};

/* A file that was open when the camera went to sleep must not count as open in
 * the next session, and an open that still waits in stock's queue must. */
static void open_files_end_with_their_session(void)
{
    static struct FM_CardioJob queued_read;
    static char text[64];
    stock_sleep_inside_bytes = 512;
    edit(filled('n', 1280));
    stock_run();
    assert(stock_asleep && writer.status == FM_CARDIO_INTERRUPTED && stock_open_files() == 1);
    stock_wake(&one);
    assert(stock_open_files() == 0);
    follow();
    assert(!FM_Cardio_read(&queued_read, "FUJIMOD", "SETTINGS.JSN", text, sizeof text));
    assert(stock_waiting() == 1 && stock_open_files() == 1);
    stock_reopen();
    assert(stock_open_files() == 1);
    stock_run();
}

/* Whatever happened, no file of ours stays open and stock is not kept busy. */
static int at_rest(void)
{
    stock_run();
    assert(stock_asleep || !stock_open_files());
    return 0;
}

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*run)(void); } scenarios[] = {
        {"same", same_sd_card}, {"swapped-asleep", swapped_asleep}, {"swapped-awake", swapped_awake},
        {"removed-asleep", removed_asleep}, {"changed", changed_on_a_computer},
        {"film-added", film_added_on_a_computer}, {"cut-then-changed", cut_then_changed},
        {"unreadable-identity", unreadable_identity}, {"photo-after-the-wake", photo_after_the_wake},
        {"photo-during-the-listing", photo_during_the_listing},
        {"asleep-again", asleep_again_during_the_listing}, {"read-cut-off", read_cut_off},
        {"no-write-time", no_write_time}, {"swapped-after-a-bounce", swapped_after_a_bounce},
        {"save-waits-same", save_waits_same}, {"save-waits-swapped", save_waits_swapped},
        {"reopened", reopened}, {"swapped-before-the-close", swapped_before_the_close},
        {"swapped-before-a-reopen", swapped_before_a_reopen},
        {"swapped-during-the-opening", swapped_during_the_opening},
        {"swapped-after-the-check", swapped_after_the_check},
        {"bounce-while-deciding", bounce_while_deciding}, {"taken-out-not-closed", taken_out_and_not_closed},
        {"film-save-then-sleep", film_save_then_sleep},
        {"open-files", open_files_end_with_their_session},
    };
    static const struct { const char *name; void (*run)(void); } first_start[] = {
        {"asleep-before-the-first-list", asleep_before_the_first_list},
        {"asleep-before-the-first-read", asleep_before_the_first_read},
        {"film-added-before-the-first-list", film_added_before_the_first_list},
        {"changed-before-the-first-list", changed_before_the_first_list},
        {"swapped-before-the-first-list", swapped_before_the_first_list},
        {"asleep-twice-before-the-first-list", asleep_twice_before_the_first_list},
    };
    assert(argc > 1);
    FM_Work_setWiring(&wiring);
    for (unsigned int i = 0; i < sizeof first_start / sizeof *first_start; i++)
        if (!strcmp(argv[1], first_start[i].name)) return start_up(), first_start[i].run(), at_rest();
    power_on();
    if (!strcmp(argv[1], "cut")) {
        assert(argc == 6);
        cut((unsigned int)atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]));
        return at_rest();
    }
    for (unsigned int i = 0; i < sizeof scenarios / sizeof *scenarios; i++)
        if (!strcmp(argv[1], scenarios[i].name)) return scenarios[i].run(), at_rest();
    return 2;
}
