/* The whole print exchange against a fake SP-3, and the printers left to stock. */
#include "fm_instax_print_platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum { PASSWORD = 1234, SESSION = 0x01020304, CHUNK = 60000 };

static unsigned int buffer[FM_InstaxPrintBuffer_BYTES / 4];
static unsigned char expected[FM_InstaxShareSquare_RGB_BYTES + CHUNK], received[sizeof expected];
static unsigned char answer[64];
static int answer_size, answer_read;

static struct {
    const char *model;
    int side, chunk, job_chunk, want_square;
    int busy, refuse, drop, offline; /* PRINT replies that are busy; commands to refuse or drop */
    int lose, lost; /* a command, and how many of its replies are still to be lost */
    int stall, stalled; /* the same for replies that say the printer is busy */
    int leaves; /* goes away after this many chunks */
    int gone; /* switched off or out of reach: nothing is answered */
    int holds; /* the printer's own lock; `reserved` is what stock believes */
    int open, locked, reserved, chunks, printed, opened, slept, patience;
} printer;

static void want_square(const struct FM_InstaxPrintToSp3 *print) { *print->square = printer.want_square; }
FM_ON(FM_InstaxPrintToSp3, want_square);

unsigned char *FM_InstaxPrintPlatform_buffer(void) { return (unsigned char *)buffer; }
int FM_InstaxPrintPlatform_password(void) { return PASSWORD; }
unsigned int FM_InstaxPrintPlatform_session(void) { return SESSION; }
void FM_InstaxPrintPlatform_sleep(int milliseconds) { printer.slept += milliseconds; }

int FM_InstaxPrintPlatform_open(void)
{
    CHECK(!printer.locked && !printer.open);
    printer.locked = 1;
    ++printer.opened;
    printer.open = !printer.offline;
    return printer.offline ? -1 : 3;
}

int FM_InstaxPrintPlatform_reopen(int socket, int milliseconds)
{
    CHECK(socket == 3 && printer.locked && printer.open);
    printer.slept += milliseconds;
    ++printer.opened;
    printer.open = !printer.offline;
    return printer.offline ? -1 : 3;
}

void FM_InstaxPrintPlatform_close(int socket)
{
    CHECK(printer.locked && (socket == 3) == printer.open);
    printer.locked = printer.open = 0;
}

int FM_InstaxPrintPlatform_reserve(int socket, int password, int reserved, int *status)
{
    CHECK(socket == 3 && printer.open && password == PASSWORD);
    *status = 0;
    if (printer.reserved == reserved) return 1; /* stock sends nothing */
    if (printer.gone) return 0;
    printer.reserved = printer.holds = reserved;
    return 1;
}

int FM_InstaxPrintPlatform_send(int socket, const unsigned char *data, int size)
{
    const int command = data[1], payload = size - 16;
    unsigned int sum = 0;
    CHECK(socket == 3 && printer.open && data[0] == '$' && (data[2] << 8 | data[3]) == (size & 0xffff));
    CHECK(data[4] == 1 && data[7] == 4 && (data[8] << 8 | data[9]) == PASSWORD);
    for (int index = 0; index < size - 4; ++index) sum += data[index];
    CHECK((unsigned int)(data[size - 4] << 8 | data[size - 3]) == (~sum & 0xffff));
    if (command == printer.drop) return 0;
    if (printer.gone) return 0;
    memset(answer, 0, sizeof answer);
    answer_read = 0;
    answer_size = 20;
    switch (command) {
    case FM_InstaxShareCommand_MODEL:
        memcpy(answer + 16, printer.model, strlen(printer.model));
        answer_size = 30;
        break;
    case FM_InstaxShareCommand_CAPABILITY:
        answer[0x10] = answer[0x12] = (unsigned char)(printer.side >> 8);
        answer[0x11] = answer[0x13] = (unsigned char)printer.side;
        answer[0x1c] = (unsigned char)(printer.chunk >> 8);
        answer[0x1d] = (unsigned char)printer.chunk;
        answer[0x1e] = 0x12;
        answer_size = 36;
        break;
    case FM_InstaxShareCommand_BEGIN:
        CHECK(printer.holds && payload == 0);
        break;
    case FM_InstaxShareCommand_FORMAT:
        CHECK(payload == 12 && data[12] == 0x10);
        answer[0x12] = (unsigned char)(printer.job_chunk >> 8);
        answer[0x13] = (unsigned char)printer.job_chunk;
        answer_size = 24;
        break;
    case FM_InstaxShareCommand_DATA:
        CHECK(payload == printer.job_chunk + 4 && (data[14] << 8 | data[15]) == printer.chunks);
        memcpy(received + printer.chunks++ * printer.job_chunk, data + 16, (size_t)printer.job_chunk);
        printer.gone = printer.chunks == printer.leaves;
        break;
    case FM_InstaxShareCommand_END:
        CHECK(payload == 0 && printer.chunks * printer.job_chunk >= FM_InstaxShareSquare_RGB_BYTES);
        break;
    case FM_InstaxShareCommand_PRINT:
        if (printer.busy) {
            --printer.busy;
            answer[12] = 0xa3;
        } else {
            ++printer.printed;
            answer[0x13] = 5;
            answer_size = 24;
        }
        break;
    default:
        CHECK(!"known command");
    }
    if (command == printer.refuse) answer[12] = 0xa0;
    if (command == printer.stall && printer.stalled) {
        --printer.stalled;
        answer[12] = 0x7f;
    }
    if (command == printer.lose && printer.lost) {
        --printer.lost;
        answer_size = 0;
        return 1;
    }
    answer[3] = (unsigned char)answer_size;
    return 1;
}

int FM_InstaxPrintPlatform_receive(int socket, unsigned char *data, int size, int milliseconds)
{
    CHECK(socket == 3 && printer.open);
    printer.patience = milliseconds;
    if (answer_read + size > answer_size) return 0;
    memcpy(data, answer + answer_read, (size_t)size);
    answer_read += size;
    return 1;
}

static void reset(void)
{
    memset(&printer, 0, sizeof printer);
    printer.model = "SP-3";
    printer.side = 800;
    printer.chunk = printer.job_chunk = CHUNK;
    printer.want_square = 1;
}

static int print(int turns, int *delay, int *status)
{
    const int sent = FM_InstaxPrint_sendSquare(turns, delay, status);
    CHECK(!printer.locked && !printer.open);
    return sent;
}

int main(void)
{
    int delay = -1, status = -1;
    for (int index = 0; index < FM_InstaxShareSquare_YCC_BYTES / 4; ++index)
        buffer[index] = (unsigned int)index * 2654435761u;

    /* Printers and pictures that stay stock's. */
    static const char *const others[] = {"SP-1", "SP-2", "instax2013"};
    for (int index = 0; index < 3; ++index) {
        reset();
        printer.model = others[index];
        CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_STOCK && printer.opened == 1 && !printer.locked);
    }
    reset();
    printer.want_square = 0;
    CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_STOCK && printer.opened == 1);
    /* A refusal is an answer: the next question is never asked. */
    reset();
    printer.refuse = FM_InstaxShareCommand_MODEL;
    CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_STOCK && printer.opened == 1);

    /* A lost or busy reply is not: an SP-3 is asked again and gets its square
     * picture, or the print fails. It never gets stock's. */
    static const int questions[] = {FM_InstaxShareCommand_MODEL, FM_InstaxShareCommand_CAPABILITY};
    for (int index = 0; index < 2; ++index) {
        for (int lost = 1; lost <= 3; ++lost) {
            const enum FM_InstaxPrintPath expected_path = lost < 3 ? FM_InstaxPrintPath_SQUARE : FM_InstaxPrintPath_FAIL;
            reset();
            FM_InstaxPrint_record.unanswered = 0;
            printer.lose = questions[index];
            printer.lost = lost;
            CHECK(FM_InstaxPrint_begin() == expected_path && !printer.locked && !printer.open);
            CHECK(FM_InstaxPrint_record.unanswered == (unsigned int)lost);
            reset();
            printer.stall = questions[index];
            printer.stalled = lost;
            CHECK(FM_InstaxPrint_begin() == expected_path && FM_InstaxPrint_path() == expected_path);
        }
        reset();
        printer.drop = questions[index];
        CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_FAIL && !printer.locked);
    }
    reset();
    printer.offline = 1;
    CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_FAIL && !printer.locked);
    /* No answer as the camera joins does not decide the print. */
    reset();
    printer.lose = FM_InstaxShareCommand_MODEL;
    printer.lost = 4;
    CHECK(FM_InstaxPrint_identify(PASSWORD) == FM_InstaxPrintPath_FAIL);
    CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_SQUARE);
    reset();
    printer.refuse = FM_InstaxShareCommand_CAPABILITY;
    CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_FAIL);

    /* Joining asks the same questions with less patience, and sends nothing
     * that prints. */
    FM_InstaxPrint_record = (struct FM_InstaxPrintRecord){0};
    for (int index = 0; index < 3; ++index) {
        reset();
        printer.model = others[index];
        CHECK(FM_InstaxPrint_identify(PASSWORD) == FM_InstaxPrintPath_STOCK && printer.opened == 1);
        CHECK(printer.patience == FM_InstaxPrintPatience_QUESTION);
    }
    reset();
    printer.drop = FM_InstaxShareCommand_MODEL;
    CHECK(FM_InstaxPrint_identify(PASSWORD) == FM_InstaxPrintPath_FAIL && printer.opened == 3 && !printer.locked);
    CHECK(!FM_InstaxPrint_record.model[0]);
    reset();
    CHECK(FM_InstaxPrint_identify(PASSWORD) == FM_InstaxPrintPath_SQUARE && printer.opened == 2);
    CHECK(printer.patience == FM_InstaxPrintPatience_QUESTION && !printer.locked && !printer.reserved);
    CHECK(FM_InstaxPrint_path() == FM_InstaxPrintPath_SQUARE);
    CHECK(!memcmp(FM_InstaxPrint_record.model, "SP-3\0\0\0", 8));
    CHECK(FM_InstaxPrint_record.identified == 5 && !FM_InstaxPrint_record.prints && !FM_InstaxPrint_record.commands);
    CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_SQUARE && printer.patience == FM_InstaxPrintPatience_PRINT);
    CHECK(print(0, &delay, &status) && FM_InstaxPrint_record.prints == 1);
    CHECK(FM_InstaxPrint_record.commands == 1 + 2 + (unsigned int)printer.chunks + 2);

    /* An SP-3 that takes another picture. */
    reset();
    printer.side = 640;
    CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_FAIL);

    /* Every turn arrives whole, whatever the chunk. */
    static const int chunks[] = {CHUNK, 1024, 7000, 60000};
    for (int turns = 0; turns < 4; ++turns) {
        reset();
        printer.job_chunk = chunks[turns];
        printer.busy = turns;
        memset(received, 0xee, sizeof received);
        CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_SQUARE && FM_InstaxPrint_path() == FM_InstaxPrintPath_SQUARE);
        CHECK(print(turns, &delay, &status) && delay == 500 && printer.printed == 1 && printer.reserved);
        CHECK(printer.slept == 1000 * (1 + turns));
        FM_InstaxShare_squareRgb(expected, buffer, turns, 0, sizeof expected);
        CHECK(!memcmp(received, expected, (size_t)(printer.chunks * printer.job_chunk)));
    }

    /* Failures free the printer and report its status. */
    static const int steps[] = {FM_InstaxShareCommand_BEGIN, FM_InstaxShareCommand_FORMAT,
                                FM_InstaxShareCommand_DATA, FM_InstaxShareCommand_END,
                                FM_InstaxShareCommand_PRINT};
    for (int index = 0; index < 5; ++index) {
        reset();
        printer.refuse = steps[index];
        CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_SQUARE);
        CHECK(!print(0, &delay, &status) && status == 0xa0 && !printer.reserved);
        reset();
        printer.drop = steps[index];
        CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_SQUARE);
        CHECK(!print(0, &delay, &status) && status == 0 && !printer.reserved);
    }
    reset();
    CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_SQUARE);
    printer.job_chunk = CHUNK + 1;
    CHECK(!print(0, &delay, &status) && !printer.chunks && !printer.reserved);
    reset();
    CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_SQUARE);
    printer.busy = 1000;
    CHECK(!print(0, &delay, &status) && status == 0xa3 && printer.busy == 940 && !printer.reserved);
    printer.offline = 1;
    CHECK(!print(0, &delay, &status) && status == 0);

    /* A printer lost in the middle of the picture comes back without its lock:
     * the next print locks it again. */
    reset();
    printer.leaves = 12;
    CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_SQUARE);
    CHECK(!print(0, &delay, &status) && status == 0 && printer.chunks == 12 && printer.reserved);
    printer.leaves = printer.gone = printer.holds = printer.chunks = 0;
    CHECK(FM_InstaxPrint_begin() == FM_InstaxPrintPath_SQUARE);
    CHECK(print(0, &delay, &status) && printer.printed == 1 && printer.holds);
    return 0;
}
