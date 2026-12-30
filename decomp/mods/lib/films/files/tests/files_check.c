/* Loading, saving and removing the SD card's films, over the host's SD card
 * and the X-Processor Pro film table (ten films, no built-in documents of its
 * own, so the test registers one). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fm_cardio_host.h"
#include "fm_cardio_events.h"
#include "fm_cardio_live_view.h"
#include "fm_cardio_pace.h"
#include "fm_sd_card_hold.h"
#include "fm_event.h"
#include "fm_film_built_ins.h"
#include "fm_film_document.h"
#include "fm_film_files.h"
#include "fm_film_loading.h"
#include "fm_films.h"
#include "fm_work.h"

#define FOLDER "A:\\FUJIMOD\\FILMS\\"

/* ---- what surrounds the loader ---- */

static int live_view_idle = 1, menu_open, registry_ready, publishes, shown, publishing;
static int due = -1;
static const FM_Work *work;

int FM_Cardio_liveViewIdle(int menu) { return live_view_idle && (menu || !menu_open); }
void FM_Films_setReady(bool ready) { registry_ready = ready; }
int FM_Work_schedule(const FM_Work *item) { work = item; due = 0; return 1; }
int FM_Work_scheduleAfter(const FM_Work *item, unsigned int ms) { work = item; due = (int)ms; return 1; }

volatile unsigned int film_builtin_enabled, film_cards_enabled;
void film_user_publish(void) { ++publishes; shown = film_cards_enabled ? (int)film_users.count : 0; }
void film_register_cards(void) { film_cards_enabled = 1; film_user_publish(); }
int FM_FilmPicker_publishing(void) { return publishing; }
void FM_FilmPicker_releaseFilms(void) { film_user_publish(); }
int FM_FilmPicker_watching(void) { return 0; }
void FM_FilmPicker_sdCardChanged(void) {}

/* Stock's close of the SD card, held for a ticket (cardio/exr2/close-hold). */
static int closing, tickets, refuses_tickets;
int FM_SdCardTicket_open(struct FM_SdCardTicket *ticket)
{
    if (refuses_tickets) return 0;
    if (!ticket->open) { ticket->open = 1; ++tickets; }
    return 1;
}
void FM_SdCardTicket_close(struct FM_SdCardTicket *ticket) { if (ticket->open) { ticket->open = 0; --tickets; } }
int FM_SdCardHold_active(void) { return closing; }
FM_NOTICE_EVENT_DEFINE(FM_SdCardClosing);

/* The events nobody else hears need a listener for the host's linker. */
static void job_started(const struct FM_CardJobStarted *event) { (void)event; }
FM_ON(FM_CardJobStarted, job_started);

static struct FM_CardioPacer *pacer;
int FM_CardioPace_register(struct FM_CardioPacer *added) { pacer = added; return 0; }

/* Run work and answer requests until nothing is due; the time it took. */
static int settle(void)
{
    int elapsed = 0, runs;
    for (runs = 0; due >= 0; ++runs) {
        assert(runs < 5000);
        elapsed += due;
        FM_cardioHost.milliseconds += (unsigned int)due;
        due = -1;
        work->run();
        FM_CardioHost_answerAll();
    }
    return elapsed;
}

static void put(int id, const char *name)
{
    char path[48], text[96];
    snprintf(path, sizeof path, FOLDER "%03dFILM.JSN", id);
    snprintf(text, sizeof text, "{\"name\":\"%s\",\"matrix\":[1024,0,0,0,1024,0,0,0,1024]}", name);
    FM_CardioHost_put(path, text);
}

static const char *name_of(unsigned int id)
{
    const struct film_user *film = film_user_find(id);
    return film ? film->name : "";
}

static void load(int films)
{
    int i;
    FM_CardioHost_reset();
    for (i = 0; i < films; ++i) {
        char name[16];
        snprintf(name, sizeof name, "Film %d", 200 + i);
        put(200 + i, name);
    }
    FM_FilmFiles_reload();
    (void)settle();
    assert(FM_FilmFiles_ready() && !FM_FilmFiles_pending() && registry_ready);
    assert((int)film_users.count == films);
}

/* A film whose look is complete: a document written without a source gives every part. */
static struct film_user complete(unsigned int id)
{
    struct film_user film = *film_user_find(id);
    film.recipe = film_sources[11];
    return film;
}

/* A formatter that keeps nothing of the source but proves it was given. */
static char given[FILM_TEXT_SIZE];
static int busy_formats;
static int format(const struct film_user *film, const char *source, char *out, int capacity)
{
    if (busy_formats) { --busy_formats; return -16; }
    strcpy(given, source ? source : "(none)");
    return FM_FilmDocument_format(film, source, out, capacity);
}

/* ---- tests ---- */

static void a_failed_listing_is_unknown_and_retried(void)
{
    int runs;
    load(2);
    FM_FilmFiles_reload();
    due = -1;
    work->run();
    FM_cardioHost.fail = 5;                                 /* the scan ends in an error */
    FM_CardioHost_answerAll();
    due = -1;
    work->run();
    assert(FM_filmFiles.last_error == 5 && FM_filmFiles.failures == 1);
    /* Unknown, not empty: no film, no number, no save. */
    assert(!FM_FilmFiles_ready() && !FM_FilmFiles_pending() && film_users.count == 0);
    assert(FM_FilmFiles_newId() == FM_FILM_FILES_UNKNOWN && FM_FilmFiles_room() == 0);
    assert(FM_FilmFiles_saveId(200, false, true) == FM_FILM_FILES_UNKNOWN);
    for (runs = 1; !FM_CardioHost_pending(); ++runs) { assert(due == 300 && runs < 20); due = -1; work->run(); }
    assert(runs == 11);                                     /* 3 s */
    FM_CardioHost_answerAll();
    (void)settle();
    assert(FM_FilmFiles_ready() && film_users.count == 2);
}

static void no_folder_is_no_films(void)
{
    FM_CardioHost_reset();
    FM_FilmFiles_reload();
    (void)settle();
    assert(FM_FilmFiles_ready() && film_users.count == 0 && FM_FilmFiles_newId() == 200);
    assert(FM_FilmFiles_room() == 10);
}

static void a_swap_while_reading_starts_over(void)
{
    load(3);
    FM_FilmFiles_reload();
    due = -1;
    work->run();
    FM_CardioHost_answerAll();                              /* listed */
    due = -1;
    work->run();
    assert(FM_CardioHost_pending());                        /* the first read */
    FM_CardioHost_replace();
    (void)settle();
    assert(FM_filmFiles.last_error == FM_CARDIO_WRITES_REFUSED && FM_FilmFiles_ready());
    assert(film_users.count == 3 && !strcmp(name_of(202), "Film 202"));
}

static void starts_at_power_on(void)
{
    FM_CardioHost_reset();
    put(201, "One");
    put(203, "Three");
    FM_CardioHost_put(FOLDER "202A.JSN", "{\"name\":\"A\"}");     /* twice the same number: both stay out */
    FM_CardioHost_put(FOLDER "202B.JSN", "{\"name\":\"B\"}");
    FM_CardioHost_put(FOLDER "204BAD.JSN", "{\"name\":\"Bad\",\"matrix\":[1]}");
    FM_CardioHost_put(FOLDER "README.TXT", "not a film");
    FM_FilmRecords_offer(true);
    live_view_idle = 0;
    FM_Event_dispatchState(__start_fm_ev_FM_BootScreenOn, __stop_fm_ev_FM_BootScreenOn);
    assert(pacer && pacer->loading() && FM_FilmFiles_pending() && !registry_ready);
    for (int i = 0; i < 5; ++i) work->run();
    assert(FM_FilmFiles_pending() && due == 300);           /* waits for live view */
    live_view_idle = 1;
    (void)settle();
    assert(FM_FilmFiles_ready() && !pacer->loading());
    assert(film_users.count == 2 && shown == 2);
    assert(!strcmp(name_of(201), "One") && !strcmp(name_of(203), "Three"));
    assert(FM_filmFiles.duplicates == 2 && FM_filmFiles.rejected == 1);
    assert(FM_FilmFiles_newId() == 200);
    /* 201..204 are used by files, loaded or not; ten films fit. */
    assert(FM_FilmFiles_room() == 8);
}

static void reads_back_to_back(void)
{
    load(10);
    FM_FilmFiles_reload();
    assert(settle() < 1000);
    assert(due == -1);                                      /* an idle loader schedules nothing */
    assert(FM_FilmFiles_room() == 0 && FM_FilmFiles_newId() == -1);
}

static void saves_and_reads_back(void)
{
    struct film_user film;
    load(3);
    film = *film_user_find(201);
    strcpy(film.name, "Edited");
    film.recipe.matrix[0] = 900;
    film.recipe.matrix[1] = 124;
    publishes = 0;
    busy_formats = 2;
    assert(FM_FilmFiles_save(&film, film.file, format) == FM_FILM_FILES_WORKING);
    assert(FM_FilmFiles_pending() && !FM_FilmFiles_ready());
    assert(FM_FilmFiles_save(&film, film.file, format) == FM_FILM_FILES_BUSY);
    (void)settle();
    assert(FM_FilmFiles_result() == FM_FILM_FILES_DONE && FM_FilmFiles_ready());
    assert(strstr(given, "Film 201") && publishes == 1);
    assert(!strcmp(name_of(201), "Edited") && film_user_find(201)->recipe.matrix[0] == 900);
    assert(strstr(FM_CardioHost_get(FOLDER "201FILM.JSN"), "Edited"));
    assert(strlen(FM_CardioHost_get(FOLDER "201FILM.JSN")) == FILM_TEXT_SIZE - 2);
    assert(!strcmp(name_of(200), "Film 200") && film_users.count == 3);
    /* The next load reads the same film. */
    FM_FilmFiles_reload();
    (void)settle();
    assert(!strcmp(name_of(201), "Edited") && film_user_find(201)->recipe.matrix[1] == 124);
}

static void saves_a_new_film(void)
{
    struct film_user film;
    load(3);
    film = complete(200);
    strcpy(film.name, "Warm fade 2");
    film.id = (unsigned int)FM_FilmFiles_saveId(film.id, true, true);
    assert(film.id == 203);
    assert(FM_FilmDocument_fileName(&film, film.file) == 12 && !strcmp(film.file, "203WARMF.JSN"));
    assert(FM_FilmFiles_save(&film, "", format) == FM_FILM_FILES_WORKING);
    (void)settle();
    assert(FM_FilmFiles_result() == FM_FILM_FILES_DONE && !strcmp(given, "(none)"));
    assert(film_users.count == 4 && !strcmp(name_of(203), "Warm fade 2"));
    assert(FM_FilmFiles_newId() == 204);
    assert(FM_FilmFiles_saveId(film.id, false, true) == 203 && FM_FilmFiles_saveId(film.id, false, false) == 204);
}

/* POWER OFF right after SAVE: the close waits for the ticket, the save goes on at once and no scan starts. */
static void a_save_at_power_off(void)
{
    static struct FM_CardioJob other;
    static char buffer[64];
    struct film_user film;
    int i;
    load(3);
    film = complete(201);
    strcpy(film.name, "Last");
    assert(!tickets && FM_FilmFiles_save(&film, "201FILM.JSN", format) == FM_FILM_FILES_WORKING && tickets == 1);
    due = 100;
    closing = 1;
    FM_SdCardClosing_emit();
    assert(due == 0);
    assert(settle() < 200 && !tickets && FM_FilmFiles_result() == FM_FILM_FILES_DONE);
    assert(strstr(FM_CardioHost_get(FOLDER "201FILM.JSN"), "Last"));
    FM_FilmFiles_reload();
    for (i = 0; i < 5; ++i) work->run();
    assert(!FM_CardioHost_pending());
    refuses_tickets = 1;                                    /* the wait is over: too late for a save */
    FM_filmFiles.reload_request = 0;
    assert(FM_FilmFiles_save(&film, "", format) == FM_FILM_FILES_FAILED && FM_FilmFiles_ready());
    refuses_tickets = closing = 0;
    /* A save that waits for another's job waits as long as the close does. */
    assert(FM_Cardio_read(&other, "FUJIMOD\\FILMS", "200FILM.JSN", buffer, sizeof buffer) == 0);
    assert(FM_FilmFiles_save(&film, "", format) == FM_FILM_FILES_WORKING);
    closing = 1;
    for (i = 0; i < 100; ++i) { due = -1; work->run(); assert(due == 10 && tickets == 1); }
    FM_CardioHost_answerAll();
    (void)settle();
    assert(!tickets && FM_FilmFiles_result() == FM_FILM_FILES_DONE);
    closing = 0;
}

static void a_failed_save_says_so(void)
{
    struct film_user film;
    load(3);
    film = complete(202);
    strcpy(film.name, "Lost");
    assert(FM_FilmFiles_save(&film, "", format) == FM_FILM_FILES_WORKING);
    FM_cardioHost.fail = 5;
    (void)settle();
    assert(FM_FilmFiles_result() == FM_FILM_FILES_FAILED && FM_FilmFiles_ready());
    assert(!strcmp(name_of(202), "Film 202"));
    strcpy(film.file, "README.TXT");
    assert(FM_FilmFiles_save(&film, "", format) == FM_FILM_FILES_FAILED);
}

static void gives_up_a_queue_that_stays_busy(void)
{
    static struct FM_CardioJob other;
    static char buffer[64];
    struct film_user film;
    int i;
    load(1);
    film = complete(200);
    assert(FM_Cardio_read(&other, "FUJIMOD\\FILMS", "200FILM.JSN", buffer, sizeof buffer) == 0);
    assert(FM_FilmFiles_save(&film, "", format) == FM_FILM_FILES_WORKING);
    for (i = 0; i < 100 && due >= 0; ++i) { due = -1; work->run(); }
    assert(i < 100 && FM_FilmFiles_result() == FM_FILM_FILES_BUSY);
    FM_CardioHost_answerAll();
    (void)settle();
    assert(FM_FilmFiles_ready());
}

static void removes(void)
{
    load(3);
    assert(FM_FilmFiles_remove(209) == FM_FILM_FILES_FAILED);
    assert(FM_FilmFiles_remove(201) == FM_FILM_FILES_WORKING);
    (void)settle();
    assert(FM_FilmFiles_result() == FM_FILM_FILES_DONE);
    assert(!FM_CardioHost_get(FOLDER "201FILM.JSN") && film_users.count == 2 && !film_user_find(201));
    assert(FM_FilmFiles_newId() == 201);
}

static void another_sd_card(void)
{
    struct film_user film;
    load(2);
    film = complete(200);
    assert(FM_FilmFiles_save(&film, "", format) == FM_FILM_FILES_WORKING);
    FM_CardioHost_replace();
    (void)settle();
    /* Nothing is written to it, and its own films are loaded. */
    assert(FM_FilmFiles_result() == FM_FILM_FILES_FAILED && FM_FilmFiles_ready());
    assert(film_users.count == 2);
    assert(FM_FilmFiles_save(&film, "", format) == FM_FILM_FILES_WORKING);
    (void)settle();
    assert(FM_FilmFiles_result() == FM_FILM_FILES_DONE);    /* it can be written at once */
}

static void a_sleep(void)
{
    struct film_user film;
    load(2);
    /* A read that the sleep cut off is made again. */
    FM_FilmFiles_reload();
    due = -1;
    work->run();
    FM_CardioHost_answerAll();                              /* listed */
    due = -1;
    work->run();
    assert(FM_CardioHost_pending());                        /* the first read */
    (void)FM_CardioHost_answer();
    FM_CardioHost_sleep();
    (void)settle();
    assert(FM_FilmFiles_ready() && film_users.count == 2 && !FM_filmFiles.rejected);
    film = complete(200);
    FM_CardioHost_sleep();
    assert(FM_FilmFiles_ready());
    assert(FM_FilmFiles_save(&film, "200FILM.JSN", format) == FM_FILM_FILES_WORKING);
    due = -1;
    work->run();                                            /* the source is read */
    (void)FM_CardioHost_answer();
    FM_CardioHost_sleep();
    (void)settle();
    assert(FM_FilmFiles_result() == FM_FILM_FILES_DONE);
}

static void built_ins(void)
{
    static const char leica[] = "{\"name\":\"LEICA X\",\"matrix\":[1000,24,0,0,1024,0,0,0,1024]}";
    static const struct FM_FilmBuiltInText texts[] = {{"209LEICA.JSN", (const unsigned char *)leica, sizeof leica - 1}};
    struct film_user film;
    load(1);
    FM_FilmRecords_addBuiltIns(texts, 1);
    FM_FilmFiles_reload();
    (void)settle();
    assert(film_users.count == 2 && film_user_find(209)->builtin == 1);
    assert(FM_FilmFiles_room() == 9 && FM_FilmFiles_remove(209) == FM_FILM_FILES_FAILED);
    /* An edited one replaces it until its file goes. */
    film = complete(209);
    strcpy(film.name, "LEICA Y");
    assert(FM_FilmFiles_saveId(film.id, false, true) == 209);
    assert(FM_FilmFiles_save(&film, "", format) == FM_FILM_FILES_WORKING);
    (void)settle();
    assert(FM_FilmFiles_result() == FM_FILM_FILES_DONE);
    assert(!film_user_find(209)->builtin && !strcmp(name_of(209), "LEICA Y"));
    assert(FM_FilmFiles_remove(209) == FM_FILM_FILES_WORKING);
    (void)settle();
    assert(FM_FilmFiles_result() == FM_FILM_FILES_DONE);
    assert(film_user_find(209)->builtin == 1 && !strcmp(name_of(209), "LEICA X"));
    FM_FilmRecords_offer(false);
    assert(shown == 0);
    FM_FilmRecords_offer(true);
    assert(shown == 2);
}

int main(void)
{
    starts_at_power_on();
    reads_back_to_back();
    a_failed_listing_is_unknown_and_retried();
    no_folder_is_no_films();
    a_swap_while_reading_starts_over();
    saves_and_reads_back();
    saves_a_new_film();
    a_save_at_power_off();
    a_failed_save_says_so();
    assert(!tickets);
    gives_up_a_queue_that_stays_busy();
    removes();
    another_sd_card();
    a_sleep();
    assert(!tickets);
    built_ins();                        /* last: they stay registered */
    return 0;
}
