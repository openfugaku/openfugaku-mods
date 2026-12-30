#include "fm_instax_print_platform.h"

FM_EVENT_DEFINE(FM_InstaxPrintToSp3);

enum { PRINT_ATTEMPTS = 60, STATUS_ACCEPTED = 1, STATUS_BUSY = 0xa3, STATUS_BUSY_LAST = 0xa4 };
enum { QUESTION_ATTEMPTS = 3, STATUS_BUSY_PRINTING = 0x7f };

struct FM_InstaxPrintRecord FM_InstaxPrint_record;

static enum FM_InstaxPrintPath path;
static int largest_chunk;
static int patience = FM_InstaxPrintPatience_PRINT;

static unsigned char *message(void)
{
    return FM_InstaxPrintPlatform_buffer() + FM_InstaxShareSquare_YCC_BYTES;
}

static unsigned char *reply(void)
{
    return message() + FM_InstaxShareMessage_MAXIMUM;
}

/* Sends the message around its payload. Returns the reply's length, or 0. */
static int exchange(int socket, int password, int command, int payload_size)
{
    unsigned char *answer = reply();
    const int head = FM_InstaxShareMessage_OVERHEAD;
    const int size = FM_InstaxShare_finishRequest(message(), command, FM_InstaxPrintPlatform_session(),
                                                  password, payload_size);
    if (!FM_InstaxPrintPlatform_send(socket, message(), size) ||
        !FM_InstaxPrintPlatform_receive(socket, answer, head, patience)) return 0;
    const int length = answer[2] << 8 | answer[3];
    if (length < head || length > FM_InstaxPrintBuffer_REPLY) return 0;
    return length == head || FM_InstaxPrintPlatform_receive(socket, answer + head, length - head, patience) ? length : 0;
}

static int accepted(int socket, int password, int command, int payload_size, int *status)
{
    *status = 0;
    ++FM_InstaxPrint_record.commands;
    if (!exchange(socket, password, command, payload_size)) return 0;
    *status = reply()[12];
    return *status <= STATUS_ACCEPTED;
}

static int busy(int status)
{
    return status == STATUS_BUSY_PRINTING || status == STATUS_BUSY || status == STATUS_BUSY_LAST;
}

/* One question, each time on its own connection as every stock question has.
 * A lost or busy reply says nothing about the printer, so it is asked again.
 * Returns the length of an answer, a refusal included, or 0 for none. */
static int ask(int command, int password)
{
    for (int attempt = 1;; ++attempt) {
        const int socket = FM_InstaxPrintPlatform_open();
        const int length = socket == -1 ? 0 : exchange(socket, password, command, 0);
        FM_InstaxPrintPlatform_close(socket);
        if (length && !busy(reply()[12])) return length;
        ++FM_InstaxPrint_record.unanswered;
        if (attempt == QUESTION_ATTEMPTS) return 0;
        FM_InstaxPrintPlatform_sleep(1000);
    }
}

/* Only a printer that answers the model question as another model, or refuses
 * it, is stock's. One that gives no answer may be an SP-3, which must not get
 * stock's small picture: the print ends as the X-T4 ends it, with a
 * communication error. */
static enum FM_InstaxPrintPath identify(int password)
{
    path = FM_InstaxPrintPath_FAIL;
    const int model = ask(FM_InstaxShareCommand_MODEL, password);
    const int named = model && !reply()[12];
    for (int index = 0; index < (int)sizeof FM_InstaxPrint_record.model; ++index)
        FM_InstaxPrint_record.model[index] = named && 16 + index < model - 4 ? reply()[16 + index] : 0;
    if (!model) return path;
    path = FM_InstaxPrintPath_STOCK;
    if (!named || !FM_InstaxShare_isSp3(reply(), model)) return path;
    int square = 0;
    FM_InstaxPrintToSp3_emit(&(struct FM_InstaxPrintToSp3){&square});
    if (!square) return path;
    const int capability = ask(FM_InstaxShareCommand_CAPABILITY, password);
    largest_chunk = capability && !reply()[12] ? FM_InstaxShare_squareChunk(reply(), capability) : 0;
    path = largest_chunk ? FM_InstaxPrintPath_SQUARE : FM_InstaxPrintPath_FAIL;
    return path;
}

enum FM_InstaxPrintPath FM_InstaxPrint_identify(int password)
{
    patience = FM_InstaxPrintPatience_QUESTION;
    const enum FM_InstaxPrintPath found = identify(password);
    patience = FM_InstaxPrintPatience_PRINT;
    ++FM_InstaxPrint_record.identified;
    return found;
}

enum FM_InstaxPrintPath FM_InstaxPrint_begin(void)
{
    ++FM_InstaxPrint_record.prints;
    return identify(FM_InstaxPrintPlatform_password());
}

enum FM_InstaxPrintPath FM_InstaxPrint_path(void)
{
    return path;
}

static int send_picture(int socket, int password, int turns, int *status)
{
    unsigned char *payload = message() + FM_InstaxShareMessage_PAYLOAD;
    if (!accepted(socket, password, FM_InstaxShareCommand_BEGIN, 0, status)) return 0;
    FM_InstaxShare_formatPayload(payload, FM_InstaxShareFormat_RGB, FM_InstaxShareSquare_RGB_BYTES);
    if (!accepted(socket, password, FM_InstaxShareCommand_FORMAT, 12, status)) return 0;
    /* The chunk for this picture; it can be smaller than the printer's limit. */
    const int chunk = reply()[0x12] << 8 | reply()[0x13];
    if (chunk == 0 || chunk > largest_chunk) return 0;
    for (int index = 0, offset = 0; offset < FM_InstaxShareSquare_RGB_BYTES; ++index, offset += chunk) {
        payload[0] = (unsigned char)(index >> 24);
        payload[1] = (unsigned char)(index >> 16);
        payload[2] = (unsigned char)(index >> 8);
        payload[3] = (unsigned char)index;
        FM_InstaxShare_squareRgb(payload + 4, (const unsigned int *)FM_InstaxPrintPlatform_buffer(), turns,
                                 offset, chunk);
        if (!accepted(socket, password, FM_InstaxShareCommand_DATA, chunk + 4, status)) return 0;
    }
    return accepted(socket, password, FM_InstaxShareCommand_END, 0, status);
}

/* A printer that is still busy with the picture is asked again, each time on
 * a new connection, as stock does. */
static int start_print(int *socket, int password, int *poll_delay, int *status)
{
    FM_InstaxPrintPlatform_sleep(1000);
    for (int attempt = 1;; ++attempt) {
        if (accepted(*socket, password, FM_InstaxShareCommand_PRINT, 0, status)) {
            const unsigned char *answer = reply();
            *poll_delay = (answer[0x10] << 24 | answer[0x11] << 16 | answer[0x12] << 8 | answer[0x13]) * 100;
            return 1;
        }
        if ((*status != STATUS_BUSY && *status != STATUS_BUSY_LAST) || attempt == PRINT_ATTEMPTS) return 0;
        *socket = FM_InstaxPrintPlatform_reopen(*socket, 1000);
        if (*socket == -1) return 0;
    }
}

int FM_InstaxPrint_sendSquare(int turns, int *poll_delay, int *status)
{
    const int password = FM_InstaxPrintPlatform_password();
    int socket = FM_InstaxPrintPlatform_open(), sent = 0;
    *status = 0;
    if (socket != -1) {
        ++FM_InstaxPrint_record.commands;
        /* A printer lost during a print never answered the unlock, so stock
         * still takes it for locked and would not lock it again. An unlock
         * makes stock forget that; it sends nothing when stock holds no lock. */
        int ignored;
        FM_InstaxPrintPlatform_reserve(socket, password, 0, &ignored);
        sent = FM_InstaxPrintPlatform_reserve(socket, password, 1, status) &&
               send_picture(socket, password, turns, status) &&
               start_print(&socket, password, poll_delay, status);
        if (!sent && socket != -1) FM_InstaxPrintPlatform_reserve(socket, password, 0, &ignored);
    }
    FM_InstaxPrintPlatform_close(socket);
    return sent;
}
