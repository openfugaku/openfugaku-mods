/* The real lib/cardio and its power-off hold over a queue like stock's storage task: requests run in the
 * order they were sent, and after the SD card's close every request is refused. A save must be whole on
 * the SD card before that close is sent, wherever in the save the camera is switched off. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fm_event.h"
#undef FM_NOTICE_EVENT_DEFINE
#define FM_NOTICE_EVENT_DEFINE(event) void event##_emit(void) { closing(); }
#define FM_ON(event, fn)
#define FM_HOOK_CALL(caller, callee, nth, fn)
static void closing(void);
static void delete_answered(int status);
#include "../../fm_cardio_hold.c"
#include "../../exr2/close-hold/close_hold.c"
#include "x70_directory.h"

enum kind { FOLDER_, OPEN_FILE_, READ_, WRITE_, CLOSE_FILE_, CLOSE_CARD_ };
static struct request { enum kind kind; int mode; void (*two)(int, int); void (*one)(int); void (*card)(void); } queue[64];
static unsigned int head, tail;
static int now, device[0x80], scheduled, card_open, file_open, written, completions, callbacks[2];
static int expire_while_sending;
static struct FM_SdCardTicket save, late;
static struct FM_CardioJob job;
static char text[16];
static void (*on_closing)(void);
static void send(struct request request);
static int delete_bank;
static void delete_answered(int status) { FM_CardioStep_answered(delete_bank, status); }
int *storage_context_slot;
const volatile unsigned int completion_token_slots[16];

static void closing(void) { if (on_closing) on_closing(); }
/* As lib/work: scheduling pending work again keeps its deadline, scheduleAfter replaces it. */
static int due;
int FM_Work_schedule(const FM_Work *work) { (void)work; if (!scheduled) due = now; scheduled = 1; return 1; }
int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms) { (void)work; due = now + (int)ms; scheduled = 1; return 1; }
int dispatch_elapsed_milliseconds(int start) { return now - start; }
void cardio_host_event(const void *payload) { ++completions; job_completed(payload); }
int FM_CardioProvider_present(void) { return storage_context_slot != 0; }
int FM_CardioProvider_reportsRemovals(void) { return 0; }
int FM_CardioProvider_inspects(const struct FM_CardioJob *checked) { (void)checked; return 0; }
void FM_CardioProvider_watchFolder(struct FM_CardioFolder *folder) { (void)folder; }
void FM_CardioProvider_delete(int bank, struct FM_CardioJob *deleted, const char *path)
{
    const unsigned int before = tail;
    (void)deleted; (void)path;
    delete_bank = bank;
    now += (int)SILENCE_LIMIT_MS;       /* the limit runs out on another task at this moment */
    evaluate();
    assert(phase == CLOSED && tail == before);
    send((struct request){.kind = FOLDER_, .one = delete_answered});
}
unsigned int storage_lookup_handle_mapping(unsigned int handle) { (void)handle; return 0; }
void storage_release_handle_mapping(unsigned int handle) { (void)handle; }
void storage_release_completion_token(unsigned int token) { (void)token; }
void x70_callback_issued(void) {}
void x70_callback_returned(void) {}
int fs_open_or_create_directory(const char *path, void *info, int flag) { (void)path; (void)info; (void)flag; return -1; }

static void send(struct request request)
{
    assert(tail < sizeof queue / sizeof *queue);
    for (unsigned int i = head; i < tail; ++i)      /* nothing of ours follows stock's close */
        assert(queue[i].kind != CLOSE_CARD_ || request.kind == CLOSE_CARD_);
    queue[tail++] = request;
}
static void pump(void) { if (scheduled && now - due >= 0) { scheduled = 0; evaluate(); } }
static void pass(int ms)       /* time goes by, the timer runs when it is due */
{
    for (; ms > 0; --ms) { ++now; pump(); }
}
int storage_open_file_async(void (*callback)(int, int), const char *path, int mode)
{ (void)path; send((struct request){.kind = OPEN_FILE_, .mode = mode, .two = callback}); return 0; }
int storage_read_async_wrapper(void (*callback)(int, int), int handle, int size, void *buffer)
{ (void)handle; (void)size; (void)buffer; send((struct request){.kind = READ_, .two = callback}); return 0; }
int storage_write_file_async(void (*callback)(int, int), int handle, int size, const void *buffer)
{
    (void)handle; (void)size; (void)buffer;
    if (expire_while_sending) {     /* the limit runs out on another task at this moment */
        const unsigned int before = tail;
        evaluate();                 /* sees the open that has just finished */
        now += (int)SILENCE_LIMIT_MS;
        evaluate();
        assert(phase == CLOSED && tail == before);
    }
    send((struct request){.kind = WRITE_, .two = callback});
    return 0;
}
int storage_entry_async(void (*callback)(int), int handle, int size, int time)
{ (void)handle; (void)size; (void)time; send((struct request){.kind = CLOSE_FILE_, .one = callback}); return 0; }
int storage_submit_handle(void (*callback)(int), int handle) { return storage_entry_async(callback, handle, 0, 0); }
void storage_seek_async(void (*callback)(int), void *handle, unsigned int low, int high, int origin)
{ (void)callback; (void)handle; (void)low; (void)high; (void)origin; assert(0); }
int storage_current_drive_wrapper(void) { return 'A'; }
void storage_request_device_reset(void (*callback)(void)) { send((struct request){.kind = CLOSE_CARD_, .card = callback}); }
int x70_directory_first(struct x70_directory_scan *scan, const char *folder, const char *pattern,
                        unsigned int filter, void (*callback)(int))
{ (void)scan; (void)folder; (void)pattern; (void)filter; (void)callback; return -1; }
int x70_directory_next(struct x70_directory_scan *scan, void (*callback)(int)) { (void)scan; (void)callback; return -1; }
void x70_directory_stop(struct x70_directory_scan *scan) { (void)scan; }
void x70_directory_entry_name(const unsigned char *details, char *out) { (void)details; (void)out; }
int x70_directory_create(struct x70_directory_create *request, const char *path, void (*callback)(int))
{ (void)request; (void)path; send((struct request){.kind = FOLDER_, .one = callback}); return 0; }

/* Stock's storage task runs one request. */
static int step(void)
{
    if (head == tail) return 0;
    const struct request r = queue[head++];
    const int status = card_open ? 0 : 5;
    now += 10;
    switch (r.kind) {
    case FOLDER_: r.one(status); break;
    case OPEN_FILE_:
        if (!status) file_open = 1 + r.mode;
        r.two(status, status ? 0 : 9);
        break;
    case READ_: r.two(status, status ? 0 : 4); break;
    case WRITE_: r.two(status, status ? 0 : 8); break;
    case CLOSE_FILE_:
        if (!status) { written += file_open == 2; file_open = 0; }
        r.one(status);
        break;
    case CLOSE_CARD_:
        card_open = 0;
        r.card();
        break;
    }
    return 1;
}
static void closed_first(void) { ++callbacks[0]; }
static void closed_second(void) { ++callbacks[1]; }

static void awake(void)
{
    card_open = 1;
    storage_context_slot = device;
    device[0x114 / 4] = 1;
    (void)FM_Cardio_ready();
}
static void begin(void)
{
    head = tail = 0;
    now = 1000;
    scheduled = file_open = written = completions = expire_while_sending = 0;
    callbacks[0] = callbacks[1] = 0;
    on_closing = 0;
    memset(&job, 0, sizeof job);
    awake();
    assert(phase == OPEN && !tickets && !senders && !FM_Cardio_busy());
}
static int close_sent(void)
{
    for (unsigned int i = 0; i < tail; ++i) if (queue[i].kind == CLOSE_CARD_) return 1;
    return 0;
}

/* A saver: read the old file, then write the new one, with a ticket from the request to the result. */
static int stage;
static const char *folder;
static void saver(void)
{
    if (job.state == FM_CARDIO_BUSY || FM_Cardio_busy()) return;
    if (stage == 0) { assert(!FM_Cardio_read(&job, "", "OLD.TXT", text, sizeof text)); stage = 1; }
    else if (stage == 1) { assert(!FM_Cardio_write(&job, FM_CardioCurrentMedium(), folder, "NEW.TXT", text, 8)); stage = 2; }
    else if (stage == 2) { FM_SdCardTicket_close(&save); stage = 3; }
}

static void nothing_to_wait_for(void)
{
    begin();
    hold_close(closed_first);
    assert(tail == 1 && queue[0].kind == CLOSE_CARD_);      /* at once, in stock's own call */
    assert(!FM_SdCardTicket_open(&late) && FM_Cardio_read(&job, "", "A.TXT", text, sizeof text) < 0);
    assert(step() && callbacks[0] == 1 && phase == OPEN);
}

static void off_at_every_request(const char *in, unsigned int least)
{
    unsigned int off, points = 0;
    folder = in;
    for (off = 0; off < 32; ++off) {
        unsigned int turn, sent_at = 0;
        begin();
        stage = 0;
        assert(FM_SdCardTicket_open(&save));
        for (turn = 0; turn < 200 && !callbacks[0]; ++turn) {
            if (turn == off) hold_close(closed_first);
            if (turn & 1) saver();
            else if (!(turn % 4)) (void)step();
            pump();
            if (!sent_at && close_sent()) {
                /* Accepted only now: the last write and its file's close have completed. */
                sent_at = turn;
                assert(stage == 3 && written == 1 && !file_open && job.state == FM_CARDIO_DONE);
                points += off < turn;
            }
        }
        assert(callbacks[0] == 1 && written == 1 && head == tail && !file_open);
    }
    assert(points >= least);
}

/* Without a ticket the running job is held, and the next one does not start. */
static void job_without_ticket(void)
{
    begin();
    assert(!FM_Cardio_write(&job, FM_CardioCurrentMedium(), "", "NEW.TXT", text, 8));
    hold_close(closed_first);
    assert(!close_sent() && !FM_SdCardTicket_open(&late));
    while (!callbacks[0]) { assert(step()); pump(); }
    assert(written == 1);
}

static struct FM_SdCardTicket last;
static void last_write(void) { assert(FM_SdCardTicket_open(&last)); }
static void ticket_opened_by_the_event(void)
{
    begin();
    on_closing = last_write;
    hold_close(closed_first);
    pump();
    assert(!close_sent());
    assert(!FM_Cardio_write(&job, FM_CardioCurrentMedium(), "", "LAST.TXT", text, 8));
    while (step()) pump();
    assert(!close_sent() && written == 1);
    FM_SdCardTicket_close(&last);
    pump();
    assert(close_sent() && step() && callbacks[0] == 1);
}

static void silent_card(void)
{
    begin();
    assert(!FM_Cardio_write(&job, FM_CardioCurrentMedium(), "", "NEW.TXT", text, 8));
    hold_close(closed_first);
    pass((int)SILENCE_LIMIT_MS - 1);
    assert(!close_sent());
    assert(step());                         /* one finished request starts the limit again */
    pass((int)SILENCE_LIMIT_MS - 1);
    assert(!close_sent());
    pass(2 * (int)RECHECK_MS);              /* seen by one check, ended by another */
    assert(close_sent() && tail == head + 2);
    assert(step());                         /* the late write: nothing of ours follows the close */
    assert(tail == head + 1 && queue[head].kind == CLOSE_CARD_ && job.state == FM_CARDIO_FAILED);
    assert(step() && callbacks[0] == 1);
}

/* The limit ends between two folder levels: the next level is refused, the save fails. */
static void silent_folder(void)
{
    begin();
    assert(!FM_Cardio_write(&job, FM_CardioCurrentMedium(), "FUJIMOD\\FILMS", "NEW.TXT", text, 8));
    assert(tail == 1 && queue[0].kind == FOLDER_);
    hold_close(closed_first);
    now += (int)SILENCE_LIMIT_MS;
    pump();
    assert(close_sent());
    assert(step() && job.state == FM_CARDIO_FAILED && tail == head + 1);
    assert(step() && callbacks[0] == 1 && !written);
}

static void limit_while_sending(void)
{
    begin();
    assert(!FM_Cardio_write(&job, FM_CardioCurrentMedium(), "", "NEW.TXT", text, 8));
    hold_close(closed_first);
    expire_while_sending = 1;
    assert(step());
    assert(tail == head + 2 && queue[head].kind == WRITE_ && queue[head + 1].kind == CLOSE_CARD_);
    while (step());
    assert(callbacks[0] == 1 && head == tail);
}

static void limit_while_deleting(void)
{
    begin();
    assert(FM_SdCardTicket_open(&save));
    hold_close(closed_first);
    assert(!FM_Cardio_delete(&job, FM_CardioCurrentMedium(), "FUJIMOD", "OLD.TXT"));
    assert(tail == head + 2 && queue[head].kind == FOLDER_ && queue[head + 1].kind == CLOSE_CARD_);
    while (step());
    assert(callbacks[0] == 1 && job.state == FM_CARDIO_DONE);
    FM_SdCardTicket_close(&save);
}

/* Half-press or POWER while the close is held on the way to sleep. Stock does not take the close back: it
 * waits for its callback, opens the SD card and goes on. The save ends, and every later save and power-off
 * works as before. `silent`: the limit ends the wait instead. */
static void wake_during_the_hold(int silent)
{
    begin();
    stage = 0;
    folder = "";
    assert(FM_SdCardTicket_open(&save));
    saver();
    hold_close(closed_first);
    pump();
    assert(phase == WAITING && !close_sent());
    if (silent) {
        now += (int)SILENCE_LIMIT_MS;
        pump();
        assert(close_sent());
        while (step()) pump();
        assert(!written && job.state != FM_CARDIO_BUSY);
        FM_SdCardTicket_close(&save);
    } else {
        for (int turn = 0; turn < 100 && !callbacks[0]; ++turn) { saver(); (void)step(); pump(); }
        assert(written == 1 && stage == 3);
    }
    assert(callbacks[0] == 1 && phase == OPEN && !FM_SdCardHold_active() && !tickets && !senders);
    pump();                                 /* a recheck still due finds nothing to do */
    assert(head == tail);
    head = tail = 0;
    awake();
    assert(FM_SdCardTicket_open(&save) && !FM_Cardio_write(&job, FM_CardioCurrentMedium(), "", "NEXT.TXT", text, 8));
    hold_close(closed_second);              /* the next power-off waits again */
    assert(!close_sent());
    while (step()) pump();
    assert(job.state == FM_CARDIO_DONE && !close_sent());
    FM_SdCardTicket_close(&save);
    pump();
    assert(step() && callbacks[1] == 1);
}

static void no_sd_card(void)
{
    begin();
    assert(FM_SdCardTicket_open(&save));
    storage_context_slot = 0;
    hold_close(closed_first);
    assert(close_sent() && step());
    FM_SdCardTicket_close(&save);
}

static void sleep_then_off(void)
{
    begin();
    assert(FM_SdCardTicket_open(&save));
    hold_close(closed_first);
    hold_close(closed_second);              /* POWER OFF while the camera goes to sleep */
    assert(!close_sent());
    FM_SdCardTicket_close(&save);
    pump();
    assert(step() && step() && callbacks[0] == 1 && callbacks[1] == 1);
    head = tail = 0;
    awake();
    assert(FM_SdCardTicket_open(&save) && !FM_Cardio_write(&job, FM_CardioCurrentMedium(), "", "NEW.TXT", text, 8));
    while (step()) pump();
    FM_SdCardTicket_close(&save);
    assert(job.state == FM_CARDIO_DONE);
}

int main(void)
{
    nothing_to_wait_for();
    off_at_every_request("", 12);
    off_at_every_request("FUJIMOD\\FILMS", 16);
    job_without_ticket();
    ticket_opened_by_the_event();
    silent_card();
    silent_folder();
    limit_while_sending();
    limit_while_deleting();
    sleep_then_off();
    wake_during_the_hold(0);
    wake_during_the_hold(1);
    no_sd_card();       /* a removal refuses writes until the next start */
    puts("ok");
    return 0;
}
