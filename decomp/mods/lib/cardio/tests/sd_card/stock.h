/* A stock storage service: one request at a time, files with a directory
 * entry that changes only at the close, and storage that closes between or
 * inside requests. */
#ifndef SD_CARD_STOCK_H
#define SD_CARD_STOCK_H
#include <stdbool.h>

enum { FILE_BYTES = 8192, SD_CARD_FILES = 6 };
struct stock_file {
    bool exists;
    char folder[24], name[13];
    unsigned int bytes, written;        /* the directory entry */
    char data[FILE_BYTES];
};
struct stock_sd_card {
    unsigned char identity[16];
    struct stock_file files[SD_CARD_FILES];
};

extern struct stock_sd_card *stock_slot;        /* the SD card in the slot, or none */
extern unsigned int stock_requests, stock_listings;
extern int stock_mode, stock_rec_idle;          /* enum FM_CameraStateMode; idle in REC */

struct stock_file *stock_file(struct stock_sd_card *sd_card, const char *folder, const char *name);
/* As a computer does it. */
void stock_put(struct stock_sd_card *sd_card, const char *folder, const char *name, const char *text,
               unsigned int written);

/* Stock clears its workspace, stores the device and only then initializes the
 * SD card and its file system. Other tasks run meanwhile: this is called
 * after each of those steps, with nothing mounted yet. */
extern void (*stock_opening)(void);
void stock_mount(void);
void stock_reopen(void);                /* opens the workspace again without closing it */
void stock_close(void);
void stock_insert(struct stock_sd_card *sd_card);       /* awake: contact and mount */
void stock_eject(void);
void stock_contact(int closed);          /* the contact alone */
void stock_bounce(void);                /* the contact opens and closes, storage stays open */
/* The camera sleeps, optionally with another SD card in the slot afterwards. */
void stock_sleep(void);
void stock_wake(struct stock_sd_card *sd_card);

/* The camera sleeps before the request with this number runs (0: the next),
 * or inside it after so many bytes of its write. -1: never. */
extern int stock_sleep_before;
extern int stock_sleep_inside_bytes;
extern bool stock_asleep;

/* Run requests, callbacks, timers and work until nothing is left or the camera sleeps. */
void stock_run(void);
unsigned int stock_waiting(void);       /* requests in the queue */
unsigned int stock_open_files(void);    /* tokens in use: queued opens and open files */
bool stock_step(void);                  /* one request; false when none waits */
#endif
