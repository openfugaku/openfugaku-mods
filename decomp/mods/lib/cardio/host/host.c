#include "../include/fm_cardio_provider.h"
#include "../include/fm_cardio_callbacks.h"
#include "include/fm_cardio_host.h"

/* A test with more or larger files says so. */
#ifndef FM_CARDIO_HOST_FILES
#define FM_CARDIO_HOST_FILES 8
#endif
#ifndef FM_CARDIO_HOST_BYTES
#define FM_CARDIO_HOST_BYTES 64
#endif
enum { FILES = FM_CARDIO_HOST_FILES, BYTES = FM_CARDIO_HOST_BYTES, REQUESTS = 8, FAILED = 5 };
enum request_kind { OPEN, READ, WRITE, SEEK, CLOSE, FOLDER, LIST, DELETE, READ_ONLY };

struct file { char path[64]; char data[BYTES + 1]; int size, folder, attributes; };
struct request {
    enum request_kind kind;
    int bank, handle, size, mode;
    unsigned int offset;
    FM_CardioStatusCallback status;
    FM_CardioValueCallback value;
    void *buffer;
    char path[64];
};

struct FM_CardioHost FM_cardioHost;
static struct file files[FILES];
static struct { struct file *file; int mode, position; } handles[FILES + 1];    /* handle 0 is none */
static struct request requests[REQUESTS];
static unsigned int asked, answered;

FM_CARDIO_QUEUE_DEFINE();
#define FM_CARDIO_DELIVER(bank, step, a, b) step(bank, a, b)
FM_CARDIO_FILE_CALLBACKS(FM_CardioStep_readWhole, FM_CardioStep_readRange, FM_CardioStep_wrote);
FM_CARDIO_STATUS_CALLBACKS(folder_made, FM_CardioStep_folderMade);
FM_CARDIO_STATUS_CALLBACKS(answered_all, FM_CardioStep_answered);

static struct file *find(const char *path)
{
    for (int i = 0; i < FILES; i++)
        if (files[i].path[0] && !strcmp(files[i].path, path)) return &files[i];
    return 0;
}

static struct file *create(const char *path, int folder)
{
    struct file *file = find(path);
    for (int i = 0; !file && i < FILES; i++)
        if (!files[i].path[0]) file = &files[i];
    if (!file) return 0;
    *file = (struct file){ .folder = folder, .attributes = folder ? 0x10 : 0x20 };
    strcpy(file->path, path);
    return file;
}

void FM_CardioHost_reset(void)
{
    memset(files, 0, sizeof files);
    memset(handles, 0, sizeof handles);
    asked = answered = 0;
    FM_cardioQueue = (struct FM_CardioQueue){ .present = -1 };
    FM_cardioActive = 0;
    FM_cardioHold = FM_cardioPublishing = 0;
    FM_cardioHost = (struct FM_CardioHost){ .present = 1, .capabilities = ~0u, .milliseconds = 1000 };
}

void FM_CardioHost_replace(void)
{
    memset(handles, 0, sizeof handles);
    FM_CardioQueue_removed();
    FM_CardChanged_emit();
}

void FM_CardioHost_sleep(void)
{
    memset(handles, 0, sizeof handles);
    FM_CardioQueue_storageClosed();
    FM_CardChanged_emit();
}

void FM_CardioHost_put(const char *path, const char *text)
{
    char folder[64];
    struct file *file;
    strcpy(folder, path);
    *strrchr(folder, '\\') = 0;
    if (folder[2] && !find(folder)) (void)create(folder, 1);
    file = create(path, 0);
    file->size = (int)strlen(text);
    strcpy(file->data, text);
}

const char *FM_CardioHost_get(const char *path)
{
    const struct file *file = find(path);
    return file ? file->data : 0;
}

/* The answers, as stock gives them. */
static int open(const struct request *r)
{
    struct file *file = find(r->path);
    if (!file && r->mode == 1) file = create(r->path, 0);
    if (!file) return 0;
    if (r->mode == 1) { memset(file->data, 0, sizeof file->data); file->size = 0; }
    for (int h = 1; h <= FILES; h++)
        if (!handles[h].file) {
            handles[h].file = file;
            handles[h].mode = r->mode;
            handles[h].position = 0;
            return h;
        }
    return 0;
}

static int transfer(const struct request *r)
{
    struct file *file = handles[r->handle].file;
    const int at = handles[r->handle].position;
    const int limit = r->kind == READ ? file->size : BYTES;
    const int size = at >= limit ? 0 : r->size < limit - at ? r->size : limit - at;
    memcpy(r->kind == READ ? r->buffer : file->data + at, r->kind == READ ? file->data + at : r->buffer,
           (unsigned int)size);
    handles[r->handle].position = at + size;
    if (r->kind == WRITE && file->size < at + size) file->size = at + size;
    return size;
}

static int list(const struct request *r)
{
    struct FM_CardioJob *job = r->buffer;
    const char *type = strrchr(job->pattern, '.');
    const unsigned int length = (unsigned int)strlen(r->path);
    if (!find(r->path)) return FM_CARDIO_MISSING;
    for (int i = 0; i < FILES; i++) {
        const char *name = files[i].path + length + 1;
        if (strncmp(files[i].path, r->path, length) || files[i].path[length] != '\\' || strchr(name, '\\') ||
            (files[i].folder ? r->mode == FM_CARDIO_FILES : r->mode == FM_CARDIO_FOLDERS) ||
            (type && strcmp(type, ".*") && (!strrchr(name, '.') || strcmp(strrchr(name, '.'), type))))
            continue;
        FM_CardioQueue_listed(job, name, (unsigned int)files[i].attributes, (unsigned int)files[i].size, 0);
    }
    return 0;
}

int FM_CardioHost_pending(void)
{
    return asked != answered;
}

int FM_CardioHost_answer(void)
{
    struct request r;
    struct file *file;
    int status = FM_cardioHost.fail, value = 0;
    if (asked == answered) return 0;
    r = requests[answered++ % REQUESTS];
    FM_cardioHost.fail = 0;
    /* Stock's answer for a handle of a closed storage session. */
    if (r.kind != OPEN && r.handle && !handles[r.handle].file) status = FAILED;
    if (!status) switch (r.kind) {
    case OPEN: value = open(&r); status = value ? 0 : FM_CARDIO_MISSING; break;
    case WRITE:
        if (FM_cardioHost.refuse_writes) {
            FM_cardioHost.refuse_writes--;
            FM_cardioHost.refused++;
            value = r.size;
            break;
        }
        /* fall through */
    case READ: value = transfer(&r); break;
    case SEEK:
        if (r.offset > (unsigned int)handles[r.handle].file->size) status = FAILED;
        else handles[r.handle].position = (int)r.offset;
        break;
    case CLOSE:
        if (r.size > 0) handles[r.handle].file->data[handles[r.handle].file->size = r.size] = 0;
        if (FM_cardioHost.refuse_closes) {
            FM_cardioHost.refuse_closes--;
            FM_cardioHost.refused++;
        }
        handles[r.handle].file = 0;
        break;
    case FOLDER: if (!find(r.path) && !create(r.path, 1)) status = FAILED; break;
    case LIST: status = list(&r); break;
    case DELETE:
        if ((file = find(r.path)) != 0) file->path[0] = 0;
        else status = FM_CARDIO_MISSING;
        break;
    case READ_ONLY:
        if ((file = find(r.path)) != 0) file->attributes = (file->attributes & ~1) | r.mode;
        else status = FM_CARDIO_MISSING;
        break;
    }
    if (r.value) r.value(status, value);
    else r.status(status);
    return 1;
}

void FM_CardioHost_answerAll(void)
{
    while (FM_CardioHost_answer()) {}
}

static struct request *ask(enum request_kind kind, int bank, const char *path)
{
    struct request *r = &requests[asked++ % REQUESTS];
    *r = (struct request){ .kind = kind, .bank = bank };
    if (path) strcpy(r->path, path);
    return r;
}

unsigned int FM_CardioProvider_capabilities(void) { return FM_cardioHost.capabilities; }
unsigned int FM_CardioProvider_milliseconds(void) { return FM_cardioHost.milliseconds; }
char FM_CardioProvider_drive(void) { return 'A'; }
unsigned int FM_CardioProvider_refusedWrites(void) { return FM_cardioHost.refused; }
int FM_CardioProvider_present(void) { return FM_cardioHost.present; }
int FM_CardioProvider_reportsRemovals(void) { return 0; }
FM_CardState FM_cardState(void) { return FM_CardioQueue_sampledState(); }

void FM_CardioProvider_open(int bank, FM_CardioValueCallback callback, const char *path, int mode)
{
    struct request *r = ask(OPEN, bank, path);
    r->value = callback;
    r->mode = mode;
    FM_cardioHost.opens++;
}

void FM_CardioProvider_read(int bank, FM_CardioValueCallback callback, int handle, int size, void *buffer)
{
    struct request *r = ask(READ, bank, 0);
    r->value = callback;
    r->handle = handle;
    r->size = size;
    r->buffer = buffer;
    FM_cardioHost.reads++;
}

void FM_CardioProvider_write(int bank, FM_CardioValueCallback callback, int handle, int size, const void *buffer)
{
    struct request *r = ask(WRITE, bank, 0);
    r->value = callback;
    r->handle = handle;
    r->size = size;
    r->buffer = (void *)(uintptr_t)buffer;
    FM_cardioHost.writes++;
}

void FM_CardioProvider_seek(int bank, FM_CardioStatusCallback callback, int handle, unsigned int offset)
{
    struct request *r = ask(SEEK, bank, 0);
    r->status = callback;
    r->handle = handle;
    r->offset = offset;
}

void FM_CardioProvider_close(int bank, FM_CardioStatusCallback callback, int handle, int size)
{
    struct request *r = ask(CLOSE, bank, 0);
    r->status = callback;
    r->handle = handle;
    r->size = size;
    FM_cardioHost.closes++;
}

int FM_CardioProvider_makeFolder(int bank, const char *path)
{
    ask(FOLDER, bank, path)->status = folder_made[bank];
    return 0;
}

int FM_CardioProvider_makeFolderNow(const char *path)
{
    return find(path) || create(path, 1) ? 0 : FAILED;
}

void FM_CardioProvider_list(int bank, struct FM_CardioJob *job, enum FM_CardioListing listing)
{
    char path[64];
    struct request *r;
    FM_CardioQueue_path(job, path, 0, 0);
    r = ask(LIST, bank, path);
    r->status = answered_all[bank];
    r->mode = listing;
    r->buffer = job;
}

void FM_CardioProvider_delete(int bank, struct FM_CardioJob *job, const char *path)
{
    (void)job;
    ask(DELETE, bank, path)->status = answered_all[bank];
    FM_cardioHost.deletes++;
}

void FM_CardioProvider_setReadOnly(int bank, struct FM_CardioJob *job, const char *path, int option)
{
    struct request *r = ask(READ_ONLY, bank, path);
    (void)job;
    r->status = answered_all[bank];
    r->mode = option;
}

void FM_CardioProvider_logStarted(const struct FM_CardioJob *job) { (void)job; }
void FM_CardioProvider_logEnded(const struct FM_CardioJob *job, int status, unsigned int bytes)
{ (void)job; (void)status; (void)bytes; }
void FM_CardioProvider_logTurn(enum FM_CardioTurn turn, unsigned int value) { (void)turn; (void)value; }
