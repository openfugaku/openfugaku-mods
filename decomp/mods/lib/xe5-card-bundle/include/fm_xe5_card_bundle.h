#ifndef FM_XE5_CARD_BUNDLE_H
#define FM_XE5_CARD_BUNDLE_H

#include <stdbool.h>
#include <stdint.h>

enum {
    FM_XE5_PAGE_SIZE = 4096,
    FM_XE5_HEADER_SIZE = 512,
    /* Seven sectors: the most whole sectors that fit, with the loader's
     * status, times and guard (84 bytes), in the one 4 KiB page a loader in
     * the card image has for its state (the target's card_bss). */
    FM_XE5_WORKSPACE_SIZE = 7 * FM_XE5_HEADER_SIZE,
    FM_XE5_TABLE_OFFSET = 128,
    FM_XE5_WORD_SIZE = 16,
    /* 216 records, immediate and deferred together. */
    FM_XE5_MAX_WORDS = (FM_XE5_WORKSPACE_SIZE - FM_XE5_TABLE_OFFSET) / FM_XE5_WORD_SIZE,
    /* The bound of the loaders with a workspace of three sectors. They
     * refuse a bundle with more records at FM_XE5_HEADER (the staged look
     * at FM_XE5_FILE_HEADER), before a destination page is looked at; a
     * bundle up to this bound is the same file for both. */
    FM_XE5_FIRST_MAX_WORDS = 88,
};

typedef enum {
    FM_XE5_WAITING,
    FM_XE5_OPEN,
    FM_XE5_HEADER_READ,
    FM_XE5_HEADER,
    FM_XE5_DESTINATION,
    FM_XE5_IMAGE_READ,
    FM_XE5_WORDS_READ,
    FM_XE5_FILE_END,
    FM_XE5_CLOSE,
    FM_XE5_IMAGE_CRC,
    FM_XE5_WORDS_CRC,
    FM_XE5_WORD_FORMAT,
    FM_XE5_STOCK_WORD,
    FM_XE5_APPLY,
    FM_XE5_INSTALLED,
    FM_XE5_INIT_FORMAT,
    /* Refused before the destination is looked at: stock's page-table
     * allocator (FM_Xe5Window) has handed out so many pages that the
     * image's first page is within the window's margin. Detail: the count. */
    FM_XE5_PAGES,
    /* Installed, then taken back by FM_Xe5Bundle_watch: every hook word
     * holds stock's instruction again. Detail: the count at that moment. */
    FM_XE5_RETREATED,
} FM_Xe5Step;

typedef struct {
    uint32_t attempted;
    FM_Xe5Step step;
    uint32_t detail;
} FM_Xe5Status;

typedef struct {
    uintptr_t site;
    uintptr_t target;
    uint32_t old_word;
    uint32_t new_word;
    bool link;
} FM_Xe5Word;

/* Where an image may lie: from `first` (a page) up to `end`, exclusive. The
 * caller's placement of the body (the target's mod_load_window_first and
 * mod_load_window_end); this library knows no address.
 *
 * Stock's translation-table allocator hands out the pages of a pool in
 * ascending order: page n at `pool + n * pool_page_bytes` (n below
 * `pool_pages`) goes out when its count of handed-out pages is n, and the
 * count never falls. An image in the pool is safe while the count stays
 * below the image's first page. `margin` pages below that first page the
 * loader refuses to install and FM_Xe5Bundle_watch takes an installed
 * image back; at half the margin it puts the hook words back without
 * waiting for the image. `pool_pages` 0: no pool, no page check. */
typedef struct {
    uintptr_t first;
    uintptr_t end;
    uintptr_t pool;
    uint32_t pool_page_bytes;
    uint32_t pool_pages;
    uint32_t margin;
} FM_Xe5Window;

/* The pool page `address` lies in, or UINT32_MAX outside the pool. */
uint32_t FM_Xe5Bundle_poolPage(const FM_Xe5Window *window, uintptr_t address);

/* True when a count of `count` handed-out pages is within `margin` pages of
 * `first_page`: count + margin >= first_page, without overflow. */
bool FM_Xe5Bundle_near(uint32_t count, uint32_t first_page, uint32_t margin);

typedef struct {
    uint8_t bytes[FM_XE5_WORKSPACE_SIZE];
} FM_Xe5Workspace;

typedef struct {
    int (*open)(void *context, int *fd);
    int (*read)(void *context, int fd, unsigned size, void *buffer, unsigned *done);
    int (*close)(void *context, int fd);
    void *(*zero_destination)(void *context, uintptr_t address, unsigned page_bytes);
    void (*sync_code)(void *context, uintptr_t address, unsigned size);
    bool (*matches)(void *context, const FM_Xe5Word *word);
    bool (*apply)(void *context, const FM_Xe5Word *word);
    /* Undo an applied word if it still holds the replacement, including a
     * write whose readback failed. The caller owns the sites while loading. */
    void (*restore)(void *context, const FM_Xe5Word *word);
    unsigned (*run_init)(void *context, uintptr_t entry);
    /* Stock's count of handed-out pool pages: one 32-bit load. */
    uint32_t (*pages)(void *context);
    /* Call the image's ready function at `entry` (the runtime contract's
     * x70mod_rollback_ready): nonzero when the image has stopped what it
     * started and its hook words may go back. */
    int (*drain)(void *context, uintptr_t entry);
} FM_Xe5Ops;

/* Header bytes 72..75: the offset of the image's ready function in the
 * image, 0 when the image has none. Checked by the word table's CRC. */
enum { FM_XE5_READY_OFFSET = 72 };

/* What FM_Xe5Bundle_watch saw and did since the install. The caller keeps
 * one zero-initialized record per boot next to its status. */
typedef enum {
    FM_XE5_GUARD_OFF,       /* nothing installed, or the image is outside the pool */
    FM_XE5_GUARD_WATCHING,  /* installed; the count is read at every call */
    FM_XE5_GUARD_DRAINING,  /* within the margin: the image is asked to stop */
    FM_XE5_GUARD_RETREATED, /* the hook words hold stock's instructions again */
} FM_Xe5GuardState;

typedef struct {
    uint32_t state;      /* FM_Xe5GuardState */
    uint32_t first_page; /* the image's first pool page */
    uint32_t soft;       /* the count at which the image is asked to stop */
    uint32_t hard;       /* the count at which the words go back regardless */
    uint32_t polls;      /* calls that read the count */
    uint32_t peak;       /* the highest count read */
    uint32_t last;       /* the count at the latest call */
    uint32_t max_step;   /* the largest rise between two calls */
    uint32_t start_count, start_tick; /* when the retreat started */
    uint32_t done_count, done_tick;   /* when the words went back */
    uint32_t drains;     /* calls of the image's ready function */
    uint32_t forced;     /* 1 when the words went back before the image was ready */
} FM_Xe5Guard;

/* When the first attempt runs: the three gate inputs of FM_Xe5Bundle_try,
 * then `delay` ticks counted from the first call that saw them hold (the
 * card mounted). The caller keeps one zero-initialized record per boot and
 * writes the two ticks around its own open and reads. */
typedef struct {
    uint32_t held;      /* 1 once a call saw the inputs hold */
    uint32_t held_tick; /* the tick of that call */
    uint32_t open_tick; /* the tick before the open */
    uint32_t read_tick; /* the tick after the latest read */
} FM_Xe5Times;

/* True when the inputs hold now and `delay` ticks have passed since the first
 * call that saw them hold; wrap-safe in 32-bit ticks. */
bool FM_Xe5Bundle_due(FM_Xe5Times *times, uint32_t uilib_ready, uint32_t mount_kind,
                      uint32_t media_state, uint32_t now, uint32_t delay);

/* A whole bundle file held in memory, before anything is installed from it:
 * the header's fields, the length they imply and both CRC-32, as
 * FM_Xe5Bundle_try checks them while it reads. Only reads `file`. A caller
 * with a copy of the file it cannot trust (memory another program may have
 * written) asks this first: FM_Xe5Bundle_try makes one attempt and writes
 * the image's destination before it knows the image's CRC. */
typedef enum {
    FM_XE5_FILE_OK,
    FM_XE5_FILE_HEADER,
    FM_XE5_FILE_LENGTH,
    FM_XE5_FILE_IMAGE_CRC,
    FM_XE5_FILE_WORDS_CRC,
} FM_Xe5FileResult;

FM_Xe5FileResult FM_Xe5Bundle_fileCheck(const uint8_t *file, uint32_t length);

/* Detail is the stock status for I/O, or the zero-based record index for a
 * word failure. The caller supplies zero-initialized status once per boot.
 * An image that does not lie in `window` is refused at FM_XE5_HEADER,
 * before its destination is looked at. */
void FM_Xe5Bundle_try(FM_Xe5Status *status, FM_Xe5Workspace *workspace, const FM_Xe5Window *window,
                     uint32_t uilib_ready, uint32_t mount_kind, uint32_t media_state,
                     const FM_Xe5Ops *ops, void *context);

/* After the attempt, at every call: while the image is installed, read the
 * count once; within the window's margin of the image's first page ask the
 * image to stop (its ready function, from the header), and once it is
 * ready, or the count is within half the margin, put every hook word back
 * to stock's instruction (ops->restore, then ops->sync_code per word) and
 * set FM_XE5_RETREATED. Runs no image code after that. */
void FM_Xe5Bundle_watch(FM_Xe5Status *status, FM_Xe5Guard *guard, const FM_Xe5Workspace *workspace,
                        const FM_Xe5Window *window, const FM_Xe5Ops *ops, void *context,
                        uint32_t now);

#endif
