#include "link.h"
#include "flight.h"
#include "fm_entropy.h"
#include "fm_message_auth.h"
#include "socket.h"
#include "wire.generated.h"
#include "x70_timer_clock.h"
#include <string.h>

static const unsigned char *key;
static unsigned char challenges[64];
static unsigned int previous_state;
static int cleanup_requested;
static unsigned cleanup_record;

/* Plaintext on the wire. Authenticate each direction with distinct record
 * numbers and bind the exchange to both peers' fresh challenges. */
static int tag(unsigned int id, const unsigned char *data, unsigned int bytes,
               unsigned char digest[32])
{
    static const unsigned char domain[] = "Fujimod REC";
    const unsigned char number[] = {id >> 24, id >> 16, id >> 8, id};
    const unsigned char *parts[] = {domain, challenges, number, data};
    const size_t sizes[] = {sizeof domain - 1, sizeof challenges, sizeof number, bytes};
    return FM_MessageAuth_sha256(key, 4, parts, sizes, digest);
}

static unsigned int varint(unsigned char *out, unsigned int n)
{
    unsigned int i = 0;
    while (n >= 128) {
        out[i++] = (unsigned char)(n | 128);
        n >>= 7;
    }
    out[i++] = (unsigned char)n;
    return i;
}

/* Only the control exchange carries a tag. The bounded offer fits a
 * single-byte delimiter. No JPEG or advisory data passes through tag(). */
static int send_control(unsigned record, unsigned char *data, unsigned int bytes)
{
    unsigned char digest[32];
    if (!tag(record, data, bytes, digest)) return 0;
    data[-1] = (unsigned char)bytes;
    memcpy(data + bytes, digest, 16);
    return FM_RecSocket_transfer(data - 1, bytes + 17, 1);
}

enum record_result { RECORD_FAILED, RECORD_INVALID_TAG, RECORD_OK };

static enum record_result verify(unsigned int id, const unsigned char *data, unsigned int bytes)
{
    unsigned char digest[32];
    unsigned int difference = 0;
    if (!tag(id, data, bytes, digest)) return RECORD_FAILED;
    for (unsigned int i = 0; i < 16; ++i) difference |= digest[i] ^ data[bytes + i];
    return difference ? RECORD_INVALID_TAG : RECORD_OK;
}

static enum record_result read_record(unsigned int id, unsigned char *data, unsigned int bytes)
{
    if (!FM_RecSocket_transfer(data, bytes + 17, 0) || *data != bytes) return RECORD_FAILED;
    return verify(id, data + 1, bytes);
}

static int reply(unsigned int id)
{
    unsigned char data[19];
    if (read_record(id, data, 2) != RECORD_OK || data[1] != FM_WIRE_FRAME_DECISION) return FM_REC_FAILED;
    if (data[2] == FM_WIRE_DECISION_BENCHMARK_DONE) return FM_REC_MEASURED;
    if (data[2] == FM_WIRE_DECISION_STORED) return FM_REC_STORED;
    if (id == 0xffffffffu && data[2] == FM_WIRE_DECISION_STORED_REVIEW) return FM_REC_STORED_REVIEW;
    return data[2] == FM_WIRE_DECISION_WANT ? FM_REC_WANT : FM_REC_FAILED;
}

/* Before receiving the phone nonce its 32 bytes are free. Both lengths,
 * the advisory key, depth, paused and four uint32 fields need at most
 * 3 + 4 + 4 * 6 = 31 bytes. Send only the populated prefix. */
static int hello(unsigned int queued, const struct FM_RecDiagnostics *d)
{
    unsigned char *update = challenges + 32;
    update[1] = FM_WIRE_FRAME_ADVISORY;
    update[3] = FM_WIRE_ADVISORY_DEPTH;
    update[4] = (unsigned char)queued;
    update[5] = FM_WIRE_ADVISORY_PAUSED;
    update[6] = 0;
    unsigned int n = 7;
    update[n++] = FM_WIRE_ADVISORY_RETRIES;
    n += varint(update + n, d->retries);
    update[n++] = FM_WIRE_ADVISORY_LAST_FAILURE;
    n += varint(update + n, d->last_failure);
    update[n++] = FM_WIRE_ADVISORY_WIFI_JOINS;
    n += varint(update + n, d->wifi_joins);
    update[n++] = FM_WIRE_ADVISORY_ATTEMPT;
    n += varint(update + n, d->attempt);
    update[0] = (unsigned char)(n - 1);
    update[2] = (unsigned char)(n - 3);
    return FM_RecSocket_transfer(challenges, 32 + n, 1);
}

static enum FM_RecFailure authenticate(const unsigned char pairing[36], unsigned gateway,
                                       unsigned queued, const struct FM_RecDiagnostics *diagnostics)
{
    unsigned char proof[17];
    cleanup_requested = 0;
    cleanup_record = 0;
    if (queued > 64 || (!queued && diagnostics)) return FM_REC_OFFER;
    key = pairing;
    previous_state = queued;
    if (!FM_Entropy_fill(challenges, 32)) return FM_REC_ENTROPY;
    if (!FM_RecSocket_dial(pairing + 32, gateway)) return FM_REC_TCP;
    FM_RecFlight_stage(FM_STAGE_AUTH);
    /* Idle Sync has no JPEG queue or transfer diagnostics. */
    if (diagnostics ? !hello(queued, diagnostics) : !FM_RecSocket_transfer(challenges, 32, 1))
        return FM_REC_HELLO;
    if (!FM_RecSocket_transfer(challenges + 32, 32, 0)) return FM_REC_PHONE_NONCE;
    enum record_result result = read_record(0, proof, 0);
    if (result != RECORD_OK) return result == RECORD_INVALID_TAG ? FM_REC_INVALID_TAG : FM_REC_PROOF;

    return FM_REC_OK;
}

/* Only pass the fixed-width Camera Remote grammar to the stock parser.
 * Each token must fit its 16-byte scratch field, even with an authorized peer. */
static int valid_location(const unsigned char *p)
{
    static const char pattern[] =
        "####.######,N #####.######,E 00000.00,M 000.0,K ####:##:## ##:##:##.###";
    for (unsigned i = 0; i < 71; ++i) {
        if (pattern[i] == '#') {
            if (p[i] < '0' || p[i] > '9') return 0;
        } else if (p[i] != pattern[i] && !(pattern[i] == 'N' && p[i] == 'S') &&
                   !(pattern[i] == 'E' && p[i] == 'W')) return 0;
    }
    return p[2] < '6' && p[17] < '6' &&
        (p[0] < '9' || !memcmp(p, "9000.000000", 11)) &&
        (memcmp(p + 14, "180", 3) < 0 || !memcmp(p + 14, "18000.000000", 12));
}

/* Only the first probe may open a connection. A late reply or a replay
 * from another probe cannot count as survival of this socket. */
enum FM_RecFailure FM_RecLink_probe(const unsigned char pairing[36], unsigned gateway, unsigned record)
{
    if (record == 1) {
        enum FM_RecFailure error = authenticate(pairing, gateway, 0, 0);
        if (error) return error;
    }
    unsigned char frame[19] = {0, FM_WIRE_FRAME_IDLE_PROBE, 1};
    if (!send_control(record, frame + 1, 2)) return FM_REC_SEND;
    enum record_result reply = read_record(record + 1, frame, 2);
    if (reply == RECORD_INVALID_TAG) return FM_REC_INVALID_TAG;
    return reply == RECORD_OK && frame[1] == FM_WIRE_FRAME_IDLE_PROBE && frame[2] == 1 ?
           FM_REC_OK : FM_REC_DECISION;
}

static unsigned push_record;

int FM_RecLink_ready(const unsigned char pairing[36], unsigned gateway)
{
    unsigned char frame[3 + 16] = {0, FM_WIRE_FRAME_READY, 1};
    push_record = 0x80000000u;
    return !authenticate(pairing, gateway, 0, 0) && send_control(1, frame + 1, 2);
}

enum FM_RecLocation FM_RecLink_receiveLocation(char coordinates[72])
{
    unsigned char frame[73 + 16], n;
    int ready = FM_RecSocket_waitForInput(250);
    if (!ready) return FM_REC_WAITING;
    if (ready < 0 || push_record == ~0u ||
        !FM_RecSocket_transfer(&n, 1, 0) || (n != 0 && n != 73) ||
        !FM_RecSocket_transfer(frame, n + 16, 0) || verify(push_record++, frame, n) != RECORD_OK)
        return FM_REC_UNAVAILABLE;
    if (!n) return FM_REC_DISABLED;
    if (frame[0] != FM_WIRE_FRAME_LOCATION || frame[1] != 71 || !valid_location(frame + 2))
        return FM_REC_UNAVAILABLE;
    memcpy(coordinates, frame + 2, 71);
    coordinates[71] = 0;
    return FM_REC_FIX;
}

enum FM_RecFailure FM_RecLink_measure(const unsigned char pairing[36], unsigned gateway,
                                     const struct FM_RecDiagnostics *diagnostics, unsigned bytes)
{
    unsigned char request[1 + 1 + 5 + 16];
    if (!bytes || bytes > 67108864u) return FM_REC_OFFER;
    enum FM_RecFailure failure = authenticate(pairing, gateway, 1, diagnostics);
    if (failure) return failure;
    FM_RecFlight_stage(FM_STAGE_OFFER);
    request[1] = FM_WIRE_FRAME_BENCHMARK_BYTES;
    if (!send_control(1, request + 1, 1 + varint(request + 2, bytes))) return FM_REC_OFFER;
    return reply(2) == FM_REC_WANT ? FM_REC_OK : FM_REC_DECISION;
}

enum FM_RecFailure FM_RecLink_sample(unsigned char *data, unsigned bytes, int last)
{
    if (!bytes || !FM_RecSocket_transfer(data, bytes, 1)) return FM_REC_SEND;
    if (last) FM_RecFlight_stage(FM_STAGE_RECEIPT);
    return last && reply(0xffffffffu) != FM_REC_MEASURED ? FM_REC_FINAL : FM_REC_OK;
}

enum FM_RecFailure FM_RecLink_offer(const unsigned char pairing[36], unsigned int gateway,
                                   unsigned char metadata[48], unsigned int queued,
                                   const struct FM_RecDiagnostics *diagnostics, int *decision)
{
    /* Delimiter, fixed fields, uint32 varint, depth, token field and tag. */
    unsigned char storage[1 + 34 + 5 + 2 + 18 + 16];
    unsigned char *frame = storage + 1;
    unsigned int size = 0;
    enum FM_RecFailure failure = authenticate(pairing, gateway, queued, diagnostics);
    if (failure) return failure;
    FM_RecFlight_stage(FM_STAGE_OFFER);
    for (unsigned int i = 27; i < 31; ++i) size = (size << 8) | metadata[i];
    frame[0] = FM_WIRE_FRAME_OFFER;
    frame[2] = FM_WIRE_OFFER_FILENAME;
    frame[3] = 12;
    memcpy(frame + 4, metadata, 12);
    frame[16] = FM_WIRE_OFFER_CAPTURE_DATE;
    frame[17] = 15;
    memcpy(frame + 18, metadata + 12, 15);
    frame[33] = FM_WIRE_OFFER_SIZE;
    unsigned int length = 34 + varint(frame + 34, size);
    frame[length++] = FM_WIRE_OFFER_DEPTH;
    frame[length++] = (unsigned char)queued;
    frame[length++] = FM_WIRE_OFFER_ERASE_TOKEN;
    frame[length++] = 16;
    memcpy(frame + length, challenges, 16);
    length += 16;
    frame[1] = (unsigned char)(length - 2);
    if (!send_control(1, frame, length)) return FM_REC_OFFER;
    *decision = reply(2);
    return *decision == FM_REC_WANT || *decision == FM_REC_STORED ? FM_REC_OK : FM_REC_DECISION;
}

/* Emit optional fields even when explicitly clearing the pause. */
enum FM_RecFailure FM_RecLink_status(unsigned int queued, int paused)
{
    unsigned int state = queued | ((unsigned int)paused << 8);
    unsigned char update[7] = {6, FM_WIRE_FRAME_ADVISORY, 4,
        FM_WIRE_ADVISORY_DEPTH, (unsigned char)queued, FM_WIRE_ADVISORY_PAUSED, (unsigned char)paused};
    if (!key || previous_state == state) return FM_REC_OK;
    previous_state = state;
    return FM_RecSocket_transfer(update, sizeof update, 1) ? FM_REC_OK : FM_REC_STATUS;
}

static unsigned int width(unsigned int bytes)
{
    return bytes < 128 ? 1 : bytes < 16384 ? 2 : 3;
}

enum FM_RecFailure FM_RecLink_send(unsigned char *data, unsigned int length, int last, unsigned int queued)
{
    if (!length || length > FM_REC_CHUNK) return FM_REC_SEND;
    if (FM_RecLink_status(queued, 0)) return FM_REC_STATUS;
    /* One Frame per DMA range. Prefix both lengths directly into the
     * alignment gap. Nothing reads or rewrites the image before send. */
    unsigned int header = 1 + width(length);
    unsigned int size = header + length;
    unsigned int prefix = width(size);
    unsigned char *frame = data - header;
    varint(frame - prefix, size);
    frame[0] = FM_WIRE_FRAME_JPEG;
    varint(frame + 1, length);
    if (!FM_RecSocket_transfer(frame - prefix, prefix + size, 1)) return FM_REC_SEND;
    if (!last) return FM_REC_OK;
    FM_RecFlight_stage(FM_STAGE_RECEIPT);
    int receipt = reply(0xffffffffu);
    cleanup_requested = receipt == FM_REC_STORED_REVIEW;
    return cleanup_requested || receipt == FM_REC_STORED ? FM_REC_OK : FM_REC_FINAL;
}

int FM_RecLink_ticket(unsigned char token[16])
{
    memcpy(token, challenges, 16);
    return cleanup_requested;
}

/* A failed exchange cannot restart the sequence under the same challenges. */
static int cleanup_send(unsigned char field, int value)
{
    unsigned char frame[1 + 2 + 16] = {0, field, value != 0};
    if (!send_control(cleanup_record, frame + 1, 2)) {
        cleanup_record = 0;
        cleanup_requested = 0;
        return 0;
    }
    ++cleanup_record;
    return 1;
}

int FM_RecLink_cleanupReady(void)
{
    if (!key || !cleanup_requested || cleanup_record) return 0;
    cleanup_record = 0x40000000u;
    return cleanup_send(FM_WIRE_FRAME_CLEANUP_READY, 1);
}

int FM_RecLink_cleanupNext(unsigned char token[16], unsigned char digest[32])
{
    unsigned char frame[2 + 48 + 16], n;
    if (!key || !(cleanup_record & 1)) return -1;
    int ready = FM_RecSocket_waitForInput(200);
    if (!ready) return 0;
    /* An answer arriving at the end of the idle poll still gets the full
     * frame deadline. Only a partial command consumes this budget. */
    unsigned start = FM_TimerClock_milliseconds();
    if (ready < 0 || !FM_RecSocket_transfer(&n, 1, 0) || (n != 0 && n != 50)) goto stop;
    /* transfer waits for its full request. Read only a ready byte at a time
     * so a partial command cannot hold the worker for the JPEG timeout. */
    for (unsigned i = 0; i < n + 16u; ++i) {
        int elapsed = (int)(FM_TimerClock_milliseconds() - start);
        if (elapsed < 0) elapsed = 0;
        if (elapsed >= 200 || FM_RecSocket_waitForInput(200 - elapsed) <= 0 ||
            !FM_RecSocket_transfer(frame + i, 1, 0)) goto stop;
    }
    if (verify(cleanup_record, frame, n) != RECORD_OK || !n ||
        frame[0] != FM_WIRE_FRAME_ERASE_ORIGINAL || frame[1] != 48) goto stop;
    memcpy(token, frame + 2, 16);
    memcpy(digest, frame + 18, 32);
    ++cleanup_record;
    return 1;
stop:
    cleanup_record = 0;
    cleanup_requested = 0;
    return -1;
}

int FM_RecLink_erased(int success)
{
    if (!key || !cleanup_record || (cleanup_record & 1)) return 0;
    return cleanup_send(FM_WIRE_FRAME_ERASED, success);
}

void FM_RecLink_close(void)
{
    key = 0;
    FM_RecSocket_close();
}
