/* Listings through the media library's find requests: persistent payloads of ours, one volume cursor. */
#include "include/fm_cardio_xpp_state.h"
#include "../include/fm_cardio_callbacks.h"

/* Target switch (x100f-212.h XPP_CARDIO_NO_LIST): no folder listing. Stock's find requests move the one directory
 * cursor its card task's image-index scan uses; nothing is sent. */
#ifndef XPP_CARDIO_NO_LIST

/* X-T20 2.11: find-first (0x1370) and find-next (0x1371) return files only; folders use
 * XPP_MEDIA_FIND_FOLDER_FIRST/NEXT (0x1372/0x1373), which report the path with a closing
 * backslash. On a body that names them, a listing of files and folders finds the folders first and then
 * the files; a listing of folders alone goes through XPP_MEDIA_FIND_FIRST_DIRECTORY. */
/* The media library sits in seg3, beyond a BL's range of the mod region: long calls. */
FAR int storage_send_request_packet(const void *message);   /* posts a copy of message */
FAR unsigned int dispatch_current_task(void);
extern volatile unsigned char storage_media_queue;      /* 0x9c1874: the media task's queue */

struct xpp_find_first {                 /* 60 bytes (builder 0x9634bc) */
    void (*callback)(int status);
    void *context;                      /* the 120-byte details buffer */
    char path[32];                      /* "A:\FOLDER\" */
    char pattern[16];
    unsigned char option, unused[3];    /* 1 files (0x96492c), 0 directories (0x9649f4) */
};
struct xpp_find_next { void (*callback)(int status); void *context; };
struct xpp_storage_message {
    unsigned short code;
    unsigned char category, queue;
    unsigned int size;
    const void *payload;
};
_Static_assert(sizeof(void *) != 4 || sizeof(struct xpp_find_first) == 60,
               "native find-first payload must be 60 bytes");
/* The request codes are the body's: the X-T20's below, or the target header's
 * XPP_MEDIA_FIND_FIRST/XPP_MEDIA_FIND_NEXT (the X-T2's media codes sit 7 higher). A code the
 * media task does not know is never answered, and the job stays busy. */
#ifndef XPP_MEDIA_FIND_FIRST
#define XPP_MEDIA_FIND_FIRST 0x1370
#define XPP_MEDIA_FIND_NEXT 0x1371
/* The same media library's directory find on X-T20 2.11: builders 0x9649f4 and 0x964a14 post
 * 0x1372 and 0x1373 (common builder 0x963560 with option 0; the file builder 0x9634bc keeps
 * 0x1370). Dispatch table 0x988220 selects the directory workers 0x959f1c and 0x95a000, which
 * report the found entry's 48-byte path in the details buffer. Only this body's codes are
 * known; a body that overrides the file codes says nothing about its directory codes. */
#define XPP_MEDIA_FIND_FIRST_DIRECTORY 0x1372
#define XPP_MEDIA_FIND_NEXT_DIRECTORY 0x1373
#endif
/* The callback status that ends a listing normally (no more entries, or no such folder), as
 * the X70's stock mapping of an exhausted cursor. Any other nonzero status is a failure. */
#ifndef XPP_MEDIA_FIND_END
#define XPP_MEDIA_FIND_END 6
#endif
/* Failed listings restart from find-first, skipping the entries already seen. */
#define LIST_RESTARTS 4
/* The firmware's find-first and find-next handlers fill 0x78 bytes of details (X-T3 1.10:
 * 0xd38468 and 0xd38764 via 0xd34f10 and 0xd350fc): path 0x30, attributes, sizes and two 20-byte
 * timestamps at 0x50 and 0x64. Bodies read 100 or 120; a buffer of 120 is safe for all. */
enum { FIND_FIRST = XPP_MEDIA_FIND_FIRST, FIND_NEXT = XPP_MEDIA_FIND_NEXT, DETAILS = 120 };
#ifdef XPP_MEDIA_FIND_FOLDER_FIRST
enum { LIST_FOLDER_NEXT = XPP_MEDIA_FIND_FOLDER_NEXT };
#else
enum { LIST_FOLDER_NEXT = XPP_MEDIA_FIND_NEXT };
#endif

/* Named, not static: the media task copies them with app_copy_bytes, and a mod listing a
 * folder declares those reads in its audit (card-films' mod.json). */
X70_SHARED struct xpp_find_first cardio_find_first;
X70_SHARED struct xpp_find_next cardio_find_next;
/* The native directory formatter also reads the attribute byte of this object. */
X70_SHARED unsigned char FM_cardio_find_details[DETAILS] __attribute__((aligned(4)));
#define find_first cardio_find_first
#define find_next cardio_find_next

int FM_CardioXpp_sendFind(unsigned int code, const void *payload, unsigned int size)
{
    struct xpp_storage_message message;
    int status;
#ifdef XPP_CARDIO_WORKER
    if (!FM_CardioWorker_owner()) return FM_CardioXpp_queueFind(code, payload, size);
#endif
    if (storage_media_ready(0) != 0) return -1;
    message.code = (unsigned short)code;
    message.category = (unsigned char)dispatch_current_task();
    message.queue = storage_media_queue;
    message.size = size;
    message.payload = payload;
    x70_callback_issued();
    status = storage_send_request_packet(&message);
    if (status != 0) x70_callback_returned();
    return status;
}

/* The entry's 8.3 name from the details path (48 bytes): the last component, as
 * "NAME.EXT" or the directory-entry form "NAME    EXT" (lib/directory's rule). */
static void entry_name(const unsigned char *raw, char *out)
{
    int end = 0, start = 0, dot = 0, i, n = 0;
    while (end < 48 && raw[end]) end++;
    for (i = 0; i < end; i++)
        if (raw[i] == '\\' || raw[i] == ':') start = i + 1;
    for (i = start; i < end; i++)
        if (raw[i] == '.') dot = 1;
    for (i = start; i < end && n < 12; i++) {
        if (!dot && i == start + 8) out[n++] = '.';
        if (raw[i] != ' ') out[n++] = (char)raw[i];
    }
    if (n && out[n - 1] == '.') n--;
    out[n] = 0;
}

/* The same for a directory find's result: its path's last component, or 0 for
 * the parent and current-directory entries (and for an empty result). */
static int directory_name(const unsigned char *raw, char *out)
{
    int end = 0, start = 0, dot = 0, i, n = 0;
    while (end < 48 && raw[end]) end++;
    /* The directory worker ends the path with the separator ("A:\FUJIMOD\LUTS\PRINT\"). */
    while (end > 0 && (raw[end - 1] == ' ' || raw[end - 1] == '\\')) end--;
    for (i = 0; i < end; i++)
        if (raw[i] == '\\' || raw[i] == ':') start = i + 1;
    for (i = start; i < end; i++)
        if (raw[i] == '.') dot = 1;
    for (i = start; i < end && n < 12; i++) {
        if (!dot && i == start + 8) out[n++] = '.';
        if (raw[i] != ' ') out[n++] = (char)raw[i];
    }
    if (n && out[n - 1] == '.') n--;
    out[n] = 0;
    return n && !(out[0] == '.' && (n == 1 || (n == 2 && out[1] == '.')));
}

/* Last failed listing status and restarts used (read from a debugger or a diagnostic). */
X70_SHARED volatile int FM_cardioListFailure;
X70_SHARED volatile int FM_cardioListRestarts;
static int list_skip;                   /* raw entries to pass over after a restart */
static int list_raw_seen;               /* raw entries seen in the current pass */
#ifdef XPP_MEDIA_FIND_FIRST_DIRECTORY
static int list_directories;
#define FIND_FIRST_CODE (list_directories ? XPP_MEDIA_FIND_FIRST_DIRECTORY : FIND_FIRST)
#define FIND_NEXT_CODE (list_directories ? XPP_MEDIA_FIND_NEXT_DIRECTORY : FIND_NEXT)
#else
#define list_directories 0
#define FIND_FIRST_CODE FIND_FIRST
#define FIND_NEXT_CODE FIND_NEXT
#endif
#ifdef XPP_MEDIA_FIND_FOLDER_FIRST
static unsigned char list_folders;      /* 1 while a list_all is in its folder pass */
#else
enum { list_folders = 0 };
#endif

/* Sends the current pass's first request. */
static int list_send_first(void)
{
#ifdef XPP_MEDIA_FIND_FOLDER_FIRST
    if (list_folders) return FM_CardioXpp_sendFind(XPP_MEDIA_FIND_FOLDER_FIRST, &find_first, sizeof find_first);
#endif
    return FM_CardioXpp_sendFind(FIND_FIRST_CODE, &find_first, sizeof find_first);
}

/* Stock keeps one scan cursor; other media work can reset it between our requests. Restart
 * the listing from find-first and skip what was already collected; when restarts run out the
 * job fails, so the caller can tell a truncated list from a complete one. */
static void list_failed(struct FM_CardioJob *job, int status)
{
    FM_cardioListFailure = status;
    while (FM_cardioListRestarts < LIST_RESTARTS) {
        FM_cardioListRestarts += 1;
        list_skip = list_raw_seen;
        if (storage_media_ready(0) == 0 && list_send_first() == 0)
            return;
    }
    FM_CardioQueue_finish(job, status != 0 ? status : -1);
}

static void found(int bank, int status);
FM_CARDIO_STATUS_CALLBACKS(FM_cardioXppListed, found);

static void found(int bank, int status)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(bank);
    const unsigned char *d = FM_cardio_find_details;
    if (!job) {
        /* The abandoned scan still owns the one volume cursor and payload.
         * Drain it without touching the former job or any caller's entries. */
        if (status == 0 && Q.state[bank] == FM_CARDIO_BANK_ORPHAN &&
            storage_media_ready(0) == 0) {
            find_next.callback = FM_cardioXppListed[bank];
            find_next.context = FM_cardio_find_details;
            if (FM_CardioXpp_sendFind(FIND_NEXT, &find_next, sizeof find_next) == 0) {
                FM_cardioStale++;
                return;
            }
        }
        FM_CardioQueue_drop(bank);
        return;
    }
    if (status == XPP_MEDIA_FIND_END) {         /* no folder, or no (more) entries: complete */
#ifdef XPP_MEDIA_FIND_FOLDER_FIRST
        if (list_folders) {                     /* the folders are listed: now the files */
            list_folders = 0;
            list_raw_seen = 0;
            list_skip = 0;
            strcpy(find_first.pattern, job->pattern);
            if (storage_media_ready(0) != 0 || list_send_first() != 0) list_failed(job, -1);
            FM_CardioQueue_unclaim(bank);
            return;
        }
#endif
        FM_CardioQueue_finish(job, 0);
        return;
    }
    if (status != 0) {
        list_failed(job, status);
        FM_CardioQueue_unclaim(bank);
        return;
    }
    if (list_skip > 0) {
        list_skip -= 1;
    } else {
        list_raw_seen += 1;
        if (list_directories) {
            char name[13];
            /* Folder-find records carry only the 48-byte path (no attribute byte at d[48]). */
            if (directory_name(d, name)) FM_CardioQueue_listed(job, name, 0x10, 0, 0);
        } else if (list_folders) {
            char name[13];
            /* A folder record is its path with a closing backslash and nothing else. */
            unsigned char path[48];
            int end = 0;
            memcpy(path, d, sizeof path);
            while (end < 48 && path[end]) end++;
            if (end && path[end - 1] == '\\') path[end - 1] = 0;
            entry_name(path, name);
            FM_CardioQueue_listed(job, name, 0x10, 0, 0);
        } else {
            char name[13];
            entry_name(d, name);
            FM_CardioQueue_listed(job, name, d[48], (unsigned int)d[52] | (unsigned int)d[53] << 8 |
                                  (unsigned int)d[54] << 16 | (unsigned int)d[55] << 24,
#ifdef XPP_MEDIA_FIND_WRITTEN_AT
                                  job->size ? FM_CardioListTime(d + XPP_MEDIA_FIND_WRITTEN_AT) : 0
#else
                                  0             /* this body reports no write time */
#endif
                                  );
        }
    }
    find_next.context = FM_cardio_find_details;
    if (storage_media_ready(0) != 0)
        list_failed(job, -1);
    else if (FM_CardioXpp_sendFind(list_folders ? LIST_FOLDER_NEXT : FIND_NEXT_CODE, &find_next,
                       sizeof find_next) != 0)
        list_failed(job, -1);
    FM_CardioQueue_unclaim(bank);
}

void FM_CardioProvider_list(int bank, struct FM_CardioJob *job, enum FM_CardioListing listing)
{
    char p[64];
    unsigned int n;
    const int directories = listing == FM_CARDIO_FOLDERS;
#ifdef XPP_MEDIA_FIND_FIRST_DIRECTORY
    list_directories = directories;
#endif
    FM_CardioQueue_path(job, p, 0, 0);
    n = strlen(p);
    if (n && p[n - 1] != '\\') p[n++] = '\\';
    p[n] = 0;
    if (n >= sizeof find_first.path) {
        FM_CardioQueue_finish(job, FM_CARDIO_REFUSED);
        return;
    }
    memset(&find_first, 0, sizeof find_first);
    find_first.callback = FM_cardioXppListed[bank];
    find_first.context = FM_cardio_find_details;
    strcpy(find_first.path, p);
    strcpy(find_first.pattern, job->pattern);
    find_first.option = directories ? 0 : 1;     /* the builder's file/directory option (0x963560) */
    find_next.callback = find_first.callback;
    list_skip = 0;
    list_raw_seen = 0;
    FM_cardioListFailure = 0;
    FM_cardioListRestarts = 0;
#ifdef XPP_MEDIA_FIND_FOLDER_FIRST
    list_folders = 0;
    if (listing == FM_CARDIO_FILES_AND_FOLDERS) {
        const char *dot = strchr(job->pattern, '.');
        if (!dot || (dot != job->pattern && dot[1] == '*' && !dot[2])) {
            list_folders = 1;
            if (dot) find_first.pattern[dot - job->pattern] = 0;
        }
    }
#endif
    if (list_send_first() != 0)
        FM_CardioQueue_finish(job, FM_CARDIO_REFUSED);
}
#else
const FM_CardioStatusCallback FM_cardioXppListed[FM_CARDIO_BANKS];
void FM_CardioProvider_list(int bank, struct FM_CardioJob *job, enum FM_CardioListing listing)
{ (void)bank; (void)listing; FM_CardioQueue_finish(job, FM_CARDIO_UNSUPPORTED); }
#endif
