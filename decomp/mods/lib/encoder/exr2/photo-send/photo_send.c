#include "fm_hook.h"
#include "fm_photo_send.h"

/* Stock reads a whole photo into its send buffer and then lets the phone fetch it, so it
 * refuses one larger than the buffer. Here the first piece is read the same way, the phone is
 * told the size of the file, and a request outside the loaded piece waits while playback reads
 * the piece it needs. Playback owns the buffer from the first read until the send ends, and
 * the network task copies out what it is given before it asks again, so a piece is only
 * replaced while the network task waits for the new one. Stock also builds the header of each
 * answer in the buffer, over the bytes before it; they are put back for a phone that goes back. */

struct photo_output { /* struct playback_media_output */
    unsigned char unknown_00[0x18];
    int resized;
    unsigned char unknown_1c[0x708 - 0x1c];
    unsigned char record[0x7c]; /* the photo's record: its path, then what follows */
    unsigned char kind;
    unsigned char unknown_785[3];
    unsigned int size;
    unsigned char unknown_78c[0x88c - 0x78c];
    unsigned int selection;
};
struct playback_events { /* struct playback_common */
    unsigned short message;
    unsigned char unknown_02[6];
    const unsigned int *payload;
};
struct file_read { /* struct playback_file_request */
    const void *photo;
    unsigned int size, destination, unknown_0c;
    long long position;
};
struct send_request { /* the first fields of X70InterfaceConfiguration, as a send uses them */
    char *name;
    unsigned int address, size;
    void *information;
    unsigned int offset, loaded;
};
struct network_message { /* struct X70NetworkQueueMessage */
    unsigned short kind;
    unsigned char source, destination;
    unsigned int length;
    void *payload;
};
_Static_assert(__builtin_offsetof(struct photo_output, size) == 0x788, "stock send state");

typedef void window_ready(unsigned int address, unsigned int length, int status);

extern struct photo_output playback_media_output;
extern struct playback_events playback_selected_mode;
extern unsigned short playback_machine_states[]; /* the state of each playback machine */
extern struct network_message x70_network_incoming_message;

int playback_machine90_action2_resolve_media_columns_remain(void);
void playback_media_copy_attributes(void);
void playback_media_submit_segment_processing(void);
void playback_media_notify_6607(int status);
int playback_dispatch_media_effect_message(void);
int playback_dispatch_machine6_events(void);
int playback_initialize_file_io_request(const struct file_read *request);
int playback_get_io_selected_value(void);
int playback_post_event_140f(void);
void x70_network_request_interface_configuration(const void *configuration, void (*completion)(int));
void x70_network_dispatch_message(void);
void report_network_receive_window(window_ready *complete, int argument, unsigned int index, int offset,
                                   int reserved, unsigned int limit, unsigned int tail);
void set_network_transfer_range(int start, int length);
int dispatch_current_task(void);
int dispatch_send_message(int task, const void *message);

#define STOCK_LARGEST 0xbb8000u
/* Stock reads pieces of this size into the same buffer when it sends a movie. The symbols this
 * file imports are bound only on a body where that is so (exr2_photo_send_symbols.py). */
#define PIECE_BYTES 0xc00000u

#define SEND_MACHINE 90
enum { LOOKING_UP = 1, SENDING = 4 };              /* its states: finding a selected photo; the phone fetching one */
enum { SELECTED_PHOTOS = 4 };                      /* the send goes through a selection of photos */
enum { FILE_EVENT = 0x1410, WAKE_EVENT = 0x140f, CANCEL_EVENT = 0x808, NETWORK_EVENTS = 0xe600, NETWORK_EVENTS_END = 0xe628,
       SENT_EVENT = 0xe607 };
enum { LOOKED_UP = 3 };                            /* FILE_EVENT: the photo's record was read */
enum { STAY = 0, DONE = 4 };                       /* what a playback machine returns */
enum { JPEG = 1, NETWORK_TASK = 0x56, PIECE_MESSAGE = 0x66f0, RECEIVED_MESSAGE = 0x6613,
       RECEIVED_BYTES = 0xc8, READ_ERROR = (int)0x80000000 };

/* Playback runs on one task and the network on another; both read this. A request passes from
 * the network task to playback in ``wanted`` and back in PIECE_MESSAGE. */
X70_SHARED static struct {
    struct FM_PhotoSendPiece piece;
    unsigned int buffer;
    volatile unsigned int active; /* the photo on offer is larger than the buffer */
    volatile unsigned int wanted; /* the network task waits for a piece */
    volatile unsigned int ready;  /* the piece was read */
    unsigned int offset, limit;   /* the request that waits */
    window_ready *complete;       /* and its answer; 0 when none waits */
} sending;

/* The network task's own: what stock's header is about to replace (serialize_network_ptp_result). */
#define HEADER_BYTES 12u
static struct { unsigned int count; unsigned char *at, bytes[HEADER_BYTES]; } covered;

/* What the phone sent while a request waits for its piece. Stock puts a new request off while it
 * sends an answer, but not while it has none to send yet, and it keeps the state of only one. The
 * socket is read again only once this has been handled, so there is never a second. */
static struct { struct network_message message; unsigned int payload[RECEIVED_BYTES / 4]; } next;

/* Playback's own. */
static unsigned int large;    /* bytes in the photo about to be offered; 0 when stock can send it */
static unsigned int reading;  /* bytes being read */
static unsigned int failed;
static struct { unsigned int message, value; } held; /* an event that ends the send, kept until the read ends */

/* ---- playback: offer the photo ---- */

/* Stock reads no more than the size it finds here. */
static void note_size(void)
{
    struct photo_output *photo = &playback_media_output;

    large = 0;
    if ((photo->kind & 0x1f) == JPEG && photo->size > STOCK_LARGEST) {
        large = photo->size;
        photo->size = STOCK_LARGEST;
    }
}

static void FM_PhotoSendExr2_copy(void)
{
    playback_media_copy_attributes();
    note_size();
}
FM_HOOK_CALL(playback_machine90_action2_resolve_media_columns_remain, playback_media_copy_attributes, 1,
             FM_PhotoSendExr2_copy);

/* On the network task, when the send has ended for any reason. */
static void ended(int status)
{
    sending.complete = 0;
    sending.active = 0;
    playback_media_notify_6607(status);
}

static void FM_PhotoSendExr2_offer(const void *configuration, void (*completion)(int))
{
    struct send_request *request = (struct send_request *)configuration;

    failed = reading = held.message = 0;
    sending.active = sending.wanted = 0;
    next.message.kind = 0;
    sending.complete = 0;
    if (large && !playback_media_output.resized) {
        sending.buffer = request->address;
        sending.piece.size = request->size = playback_media_output.size = large;
        sending.piece.capacity = PIECE_BYTES;
        sending.piece.start = 0;
        /* A selected photo was decoded first, which leaves another part of it in the buffer. */
        sending.piece.end = playback_media_output.selection == SELECTED_PHOTOS ? 0 : request->loaded;
        covered.count = 0;
        sending.active = 1;
        completion = ended;
    }
    large = 0;
    x70_network_request_interface_configuration(configuration, completion);
}
FM_HOOK_CALL(playback_media_submit_segment_processing, x70_network_request_interface_configuration, 1,
             FM_PhotoSendExr2_offer);

/* ---- network task: answer the phone ---- */

static void uncover(void)
{
    while (covered.count) {
        --covered.count;
        covered.at[covered.count] = covered.bytes[covered.count];
    }
}

/* The header may also begin before the buffer, as in stock; only the photo's bytes are kept. */
static void cover(unsigned int offset)
{
    unsigned int count = offset < HEADER_BYTES ? offset : HEADER_BYTES;

    covered.at = (unsigned char *)(sending.buffer + offset - count);
    for (unsigned int i = 0; i < count; ++i)
        covered.bytes[i] = covered.at[i];
    covered.count = count;
}

static int answer(window_ready *complete, unsigned int offset, unsigned int limit)
{
    struct FM_PhotoSendPiece piece = sending.piece;
    struct FM_PhotoSendSpan span;

    if (!FM_PhotoSendServe(&piece, offset, limit, &span))
        return 0;
    uncover();
    cover(span.offset);
    complete(sending.buffer + span.offset, span.length, 0);
    return 1;
}

static void FM_PhotoSendExr2_window(window_ready *complete, int argument, unsigned int index, int offset,
                                    int reserved, unsigned int limit, unsigned int tail)
{
    if (!sending.active || offset == -1) {
        FM_STOCK(report_network_receive_window)(complete, argument, index, offset, reserved, limit, tail);
        return;
    }
    if (answer(complete, (unsigned int)offset, limit))
        return;
    if ((unsigned int)offset >= sending.piece.size) {
        complete(0, 0, READ_ERROR);
        return;
    }
    sending.offset = (unsigned int)offset;
    sending.limit = limit;
    sending.complete = complete;
    sending.wanted = 1;
    (void)playback_post_event_140f();
}
FM_HOOK_ENTRY(report_network_receive_window, FM_PhotoSendExr2_window);

static int put_off(void)
{
    const unsigned int *payload = x70_network_incoming_message.payload;

    if (!sending.complete || next.message.kind || x70_network_incoming_message.kind != RECEIVED_MESSAGE ||
        x70_network_incoming_message.length != RECEIVED_BYTES)
        return 0;
    next.message = x70_network_incoming_message;
    next.message.payload = next.payload;
    for (unsigned int i = 0; i < RECEIVED_BYTES / 4; ++i)
        next.payload[i] = payload[i];
    return 1;
}

static void piece_ready(void)
{
    window_ready *complete = sending.complete;

    if (!complete) /* the send ended while the piece was read */
        return;
    sending.complete = 0;
    covered.count = 0; /* the piece they belonged to is gone */
    if (sending.ready) {
        set_network_transfer_range((int)sending.piece.start, (int)(sending.piece.end - sending.piece.start));
        if (answer(complete, sending.offset, sending.limit))
            return;
    }
    complete(0, 0, READ_ERROR);
}

static void FM_PhotoSendExr2_message(void)
{
    if (x70_network_incoming_message.kind != PIECE_MESSAGE) {
        if (!put_off())
            FM_STOCK(x70_network_dispatch_message)();
        return;
    }
    piece_ready();
    if (next.message.kind) { /* behind the messages of the answer */
        (void)dispatch_send_message(NETWORK_TASK, &next.message);
        next.message.kind = 0;
    }
}
FM_HOOK_ENTRY(x70_network_dispatch_message, FM_PhotoSendExr2_message);

/* ---- playback: read the piece the phone waits for ---- */

static void tell_network(unsigned int ready)
{
    unsigned int nothing = 0;
    struct network_message message = {PIECE_MESSAGE, (unsigned char)dispatch_current_task(), NETWORK_TASK,
                                      sizeof(nothing), &nothing};

    failed |= !ready;
    sending.ready = ready;
    (void)dispatch_send_message(NETWORK_TASK, &message);
}

static void read_piece(void)
{
    struct FM_PhotoSendPiece piece = sending.piece;
    struct file_read request = {playback_media_output.record, 0, sending.buffer, 0, 0};

    sending.wanted = 0;
    if (!FM_PhotoSendPlan(&piece, sending.offset)) {
        tell_network(0);
        return;
    }
    request.size = reading = piece.end - piece.start;
    request.position = piece.start;
    sending.piece = piece;
    (void)playback_initialize_file_io_request(&request);
    if (playback_dispatch_machine6_events() != STAY) {
        reading = 0;
        tell_network(0);
    }
}

static int ends_send(unsigned int message)
{
    return message == CANCEL_EVENT || (message >= NETWORK_EVENTS && message < NETWORK_EVENTS_END);
}

static void present(unsigned int message, unsigned int value)
{
    static unsigned int payload[4]; /* stock copies it while it handles the event */

    payload[0] = value;
    playback_selected_mode.message = (unsigned short)message;
    playback_selected_mode.payload = payload;
}

static int FM_PhotoSendExr2_event(void)
{
    unsigned int message = playback_selected_mode.message;
    unsigned int state = playback_machine_states[SEND_MACHINE];

    if (reading) {
        /* The buffer is being written: the send may not end before the read does. */
        if (ends_send(message)) {
            if (held.message < message) { /* the network ending outranks CANCEL */
                held.message = message;
                held.value = playback_selected_mode.payload[0];
            }
            return STAY;
        }
        if (message != FILE_EVENT)
            return STAY;
        int result = playback_dispatch_machine6_events();
        if (result == STAY)
            return STAY;
        tell_network(result == DONE && (unsigned int)playback_get_io_selected_value() == reading);
        reading = 0;
        if (failed && !held.message)
            held.message = CANCEL_EVENT;
        if (!held.message)
            return STAY;
        present(held.message, held.value);
        message = held.message;
        held.message = 0;
    } else if (sending.wanted) {
        if (state == SENDING && message == WAKE_EVENT) {
            read_piece();
            return STAY;
        }
        if (state != SENDING) {
            sending.wanted = 0;
            tell_network(0);
        }
    } else if (state == LOOKING_UP && message == FILE_EVENT && playback_selected_mode.payload[0] == LOOKED_UP) {
        note_size(); /* the next of several photos has been looked up */
    }
    if (failed && message == SENT_EVENT)
        present(message, 1); /* report the failed read as a failed transfer */
    return FM_STOCK(playback_dispatch_media_effect_message)();
}
FM_HOOK_ENTRY(playback_dispatch_media_effect_message, FM_PhotoSendExr2_event);
