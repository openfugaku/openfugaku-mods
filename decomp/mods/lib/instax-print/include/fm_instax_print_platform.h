#ifndef FM_INSTAX_PRINT_PLATFORM_H
#define FM_INSTAX_PRINT_PLATFORM_H
#include "fm_instax_print.h"
#include "fm_instax_share.h"

enum {
    FM_InstaxPrintBuffer_REPLY = 0x400,
    FM_InstaxPrintBuffer_BYTES = FM_InstaxShareSquare_YCC_BYTES + FM_InstaxShareMessage_MAXIMUM +
                                 FM_InstaxPrintBuffer_REPLY,
};

/* What stock's print does next. */
enum FM_InstaxPrintPath {
    FM_InstaxPrintPath_STOCK,
    FM_InstaxPrintPath_SQUARE,
    /* An SP-3 that takes another picture, or a printer that never answered
     * and so may be an SP-3: end as a communication error. */
    FM_InstaxPrintPath_FAIL,
};

/* Milliseconds to wait for a reply. A question asked as the camera joins is
 * asked of every printer while CONNECTING shows, so it waits less. */
enum { FM_InstaxPrintPatience_QUESTION = 3000, FM_InstaxPrintPatience_PRINT = 10000 };

/* What this build has done since it started, for a camera test to read. */
struct FM_InstaxPrintRecord {
    unsigned int identified; /* printers asked as the camera joined */
    unsigned int prints;     /* prints started, stock's own included */
    unsigned int commands;   /* lock, picture and print requests the square path sent */
    unsigned char model[8];  /* the last model answer's first bytes, zero when none came */
    unsigned int unanswered; /* model and capability questions with a lost or busy reply */
};
extern struct FM_InstaxPrintRecord FM_InstaxPrint_record;

/* Called by the platform once the camera has joined a printer: asks what it
 * is and sends nothing that prints. */
enum FM_InstaxPrintPath FM_InstaxPrint_identify(int password);
/* Called by the platform as a print starts: asks again, so a print never
 * rests on an earlier printer's answer. */
enum FM_InstaxPrintPath FM_InstaxPrint_begin(void);
/* The path chosen by the last begin. */
enum FM_InstaxPrintPath FM_InstaxPrint_path(void);
/* Sends the picture at the start of the buffer. Returns 1 once the printer
 * accepts it, with the milliseconds to wait before the first status poll;
 * otherwise 0 with the printer's status, or 0 for a lost connection. */
int FM_InstaxPrint_sendSquare(int turns, int *poll_delay, int *status);

/* Provided by the body's implementation. */

/* BUFFER_BYTES, word aligned, free from `begin` until the print ends; the
 * scaled picture is its first YCC_BYTES. */
unsigned char *FM_InstaxPrintPlatform_buffer(void);
/* Takes stock's printer lock and connects; -1 when that fails. */
int FM_InstaxPrintPlatform_open(void);
/* Closes, waits and connects again under the same lock; -1 when that fails. */
int FM_InstaxPrintPlatform_reopen(int socket, int milliseconds);
/* Closes a socket that is not -1 and releases the lock. */
void FM_InstaxPrintPlatform_close(int socket);
int FM_InstaxPrintPlatform_password(void);
unsigned int FM_InstaxPrintPlatform_session(void);
/* Each returns 1 when every byte moved. */
int FM_InstaxPrintPlatform_send(int socket, const unsigned char *data, int size);
int FM_InstaxPrintPlatform_receive(int socket, unsigned char *data, int size, int milliseconds);
/* Reserves or frees the printer through stock, which remembers which. */
int FM_InstaxPrintPlatform_reserve(int socket, int password, int reserved, int *status);
void FM_InstaxPrintPlatform_sleep(int milliseconds);

#endif
