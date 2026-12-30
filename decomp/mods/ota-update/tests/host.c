/* Host test: the real OTA client and store over an in-memory card and an
 * HTTP stand-in.  Only the camera platform, network stack and HTTPS transport
 * are replaced. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fm_caches.h"
#include "fm_corehttp.h"
#include "fm_net_platform.h"
#include "fm_net_worker.h"
#include "nuttx_net.h"
#include "ota_update_platform.h"
#include "fm_cardio.h"
#include "x70_ota_client.h"
#include "x70_ota_store.h"
#include "x70_ota_running_store.h"
#include "x70_ota_update.h"
#include "x70_wifi_control.h"

int FM_Release_runningGeneration(void) { return 7; }

#define TEST_FIRMWARE "XT20-211"
#define TEST_SYSTEM_FOLDER "FUJIMOD\\SYSTEM\\" TEST_FIRMWARE
#define MAX_FILES 128
#define MAX_DIRS 32
#define MAX_REQUESTS 256
#define RELEASE_TEXT 8192

/* settings.c registers with the mod event phase and cannot link on the host,
 * so the fixture holds the defaults it publishes. */
char x70_ota_update_host[X70_OTA_UPDATE_HOST_SIZE] = X70_OTA_UPDATE_HOST_DEFAULT;
unsigned int x70_ota_update_port = X70_OTA_UPDATE_PORT_DEFAULT;
const char x70_ota_update_firmware[] = TEST_FIRMWARE;

struct memfile {
    char path[160];
    unsigned char *data;
    unsigned int size;
};

struct request {
    char name[32];
    unsigned int offset;
};

struct release_entry {
    const char *path;
    char hash[X70_OTA_HASH_SIZE];
    unsigned int size;
};

static struct memfile card_files[MAX_FILES];
static struct memfile server_files[MAX_FILES];
static char server_latest[RELEASE_TEXT];
static struct request requests[MAX_REQUESTS];
static unsigned int request_count;
static char break_name[32];
static unsigned int break_after;
static char cancel_name[32];
static int https_create_count, https_destroy_count;
static unsigned int root_seen;
static unsigned int root_hash;
static int read_at_calls;
static unsigned int guarded_bundle_size, stock_busy_until;
static unsigned int allocation_limit;
static char fail_copy_name[16];
static int stall_reads;
static unsigned int cardio_starts, cardio_abandons;
static char *stalled_buffer;
int FM_Cardio_stockBusy(void);
static int ntp_calls, dns_calls, wifi_start_calls, wifi_join_calls;
static int wifi_stop_calls, power_hold_calls, power_release_calls;
static int alloc_live;
static unsigned int now_ms;
static uint32_t dns_seen[2];
static unsigned char join_ssid[32];
static int join_ssid_length;
static int join_security;

#define CHECK(condition)                                                     \
    do {                                                                     \
        if (!(condition)) {                                                  \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__,          \
                    #condition);                                             \
            return 1;                                                        \
        }                                                                    \
    } while (0)

/* ---- SHA-256 used as the host store hash ---- */

struct sha256 {
    uint32_t state[8];
    uint64_t length;
    unsigned char block[64];
    unsigned int used;
};

static uint32_t rotate_right(uint32_t value, unsigned int count)
{
    return (value >> count) | (value << (32 - count));
}

static void sha256_block(struct sha256 *context, const unsigned char *block)
{
    static const uint32_t constants[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
        0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
        0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
        0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
        0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
        0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
        0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
        0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
        0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
    };
    uint32_t words[64];
    uint32_t a, b, c, d, e, f, g, h;
    unsigned int index;
    for (index = 0; index < 16; ++index)
        words[index] = (uint32_t) block[index * 4] << 24
            | (uint32_t) block[index * 4 + 1] << 16
            | (uint32_t) block[index * 4 + 2] << 8
            | (uint32_t) block[index * 4 + 3];
    for (index = 16; index < 64; ++index) {
        uint32_t s0 = rotate_right(words[index - 15], 7)
            ^ rotate_right(words[index - 15], 18) ^ (words[index - 15] >> 3);
        uint32_t s1 = rotate_right(words[index - 2], 17)
            ^ rotate_right(words[index - 2], 19) ^ (words[index - 2] >> 10);
        words[index] = words[index - 16] + s0 + words[index - 7] + s1;
    }
    a = context->state[0];
    b = context->state[1];
    c = context->state[2];
    d = context->state[3];
    e = context->state[4];
    f = context->state[5];
    g = context->state[6];
    h = context->state[7];
    for (index = 0; index < 64; ++index) {
        uint32_t s1 = rotate_right(e, 6) ^ rotate_right(e, 11)
            ^ rotate_right(e, 25);
        uint32_t choose = (e & f) ^ (~e & g);
        uint32_t first = h + s1 + choose + constants[index] + words[index];
        uint32_t s0 = rotate_right(a, 2) ^ rotate_right(a, 13)
            ^ rotate_right(a, 22);
        uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        uint32_t second = s0 + majority;
        h = g;
        g = f;
        f = e;
        e = d + first;
        d = c;
        c = b;
        b = a;
        a = first + second;
    }
    context->state[0] += a;
    context->state[1] += b;
    context->state[2] += c;
    context->state[3] += d;
    context->state[4] += e;
    context->state[5] += f;
    context->state[6] += g;
    context->state[7] += h;
}

static int sha256_init(void *context)
{
    struct sha256 *sha = context;
    static const uint32_t initial[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    memcpy(sha->state, initial, sizeof initial);
    sha->length = 0;
    sha->used = 0;
    return 0;
}

static int sha256_update(void *context, const void *data, unsigned int length)
{
    struct sha256 *sha = context;
    const unsigned char *bytes = data;
    sha->length += length;
    while (length) {
        unsigned int space = 64 - sha->used;
        unsigned int take = length < space ? length : space;
        memcpy(sha->block + sha->used, bytes, take);
        sha->used += take;
        bytes += take;
        length -= take;
        if (sha->used == 64) {
            sha256_block(sha, sha->block);
            sha->used = 0;
        }
    }
    return 0;
}

static int sha256_finish(void *context, unsigned char digest[32])
{
    struct sha256 *sha = context;
    uint64_t bits = sha->length * 8;
    unsigned int index;
    sha->block[sha->used++] = 0x80;
    if (sha->used > 56) {
        while (sha->used < 64) sha->block[sha->used++] = 0;
        sha256_block(sha, sha->block);
        sha->used = 0;
    }
    while (sha->used < 56) sha->block[sha->used++] = 0;
    for (index = 0; index < 8; ++index)
        sha->block[56 + index] = (unsigned char) (bits >> (56 - index * 8));
    sha256_block(sha, sha->block);
    for (index = 0; index < 32; ++index)
        digest[index] = (unsigned char) (sha->state[index / 4]
                                         >> (24 - (index % 4) * 8));
    return 0;
}

static struct sha256 sha_context;

const struct x70_ota_sha256 x70_ota_update_sha256 = {
    &sha_context, sha256_init, sha256_update, sha256_finish
};

static void sha_hex(const void *data, unsigned int size, char out[65])
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned char digest[32];
    unsigned int index;
    sha256_init(&sha_context);
    sha256_update(&sha_context, data, size);
    sha256_finish(&sha_context, digest);
    for (index = 0; index < 32; ++index) {
        out[index * 2] = digits[digest[index] >> 4];
        out[index * 2 + 1] = digits[digest[index] & 15];
    }
    out[64] = 0;
}

static unsigned int fnv1a(const void *data, unsigned int size)
{
    const unsigned char *bytes = data;
    unsigned int value = 2166136261u, index;
    for (index = 0; index < size; ++index)
        value = (value ^ bytes[index]) * 16777619u;
    return value;
}

/* ---- in-memory card and server ---- */

static void copy_text(char *out, unsigned int capacity, const char *text)
{
    unsigned int index = 0;
    if (!capacity) return;
    while (text && text[index] && index + 1 < capacity) {
        out[index] = text[index];
        ++index;
    }
    out[index] = 0;
}

static struct memfile *find_in(struct memfile *files, const char *path)
{
    int index;
    for (index = 0; index < MAX_FILES; ++index)
        if (files[index].data && !strcmp(files[index].path, path))
            return &files[index];
    return 0;
}

static void delete_in(struct memfile *files, const char *path)
{
    struct memfile *file = find_in(files, path);
    if (!file) return;
    free(file->data);
    memset(file, 0, sizeof *file);
}

static int put_in(struct memfile *files, const char *path, const void *data,
                  unsigned int size)
{
    struct memfile *file = find_in(files, path);
    int index;
    if (!file) {
        for (index = 0; index < MAX_FILES; ++index)
            if (!files[index].data) { file = &files[index]; break; }
        if (!file) return -1;
        copy_text(file->path, sizeof file->path, path);
    } else {
        free(file->data);
    }
    file->data = malloc(size ? size : 1);
    if (!file->data) return -1;
    if (size) memcpy(file->data, data, size);
    file->size = size;
    return 0;
}

static void clear_in(struct memfile *files)
{
    int index;
    for (index = 0; index < MAX_FILES; ++index) {
        free(files[index].data);
        memset(&files[index], 0, sizeof files[index]);
    }
}

static void card_path(char *out, unsigned int capacity, const char *folder,
                      const char *name)
{
    if (folder && folder[0])
        snprintf(out, capacity, "%s\\%s", folder, name);
    else
        snprintf(out, capacity, "%s", name);
}

static int put_one(struct memfile *files, const char *folder, const char *name,
                   const void *data, unsigned int size)
{
    char path[160];
    card_path(path, sizeof path, folder, name);
    return put_in(files, path, data, size);
}

static struct memfile *find_one(struct memfile *files, const char *folder,
                                const char *name)
{
    char path[160];
    card_path(path, sizeof path, folder, name);
    return find_in(files, path);
}

static void delete_one(struct memfile *files, const char *folder,
                       const char *name)
{
    char path[160];
    card_path(path, sizeof path, folder, name);
    delete_in(files, path);
}

/* ---- cardio stand-in ---- */

static struct FM_CardioJob fake_job;
static struct FM_CardioJob *current_job;
struct FM_CardioJob *volatile FM_cardioActive;

static void finish_job(int status)
{
    struct FM_CardioJob *job = current_job ? current_job : &fake_job;
    job->status = status;
    job->state = status == 0 ? FM_CARDIO_DONE : FM_CARDIO_FAILED;
}

static int wildcard(const char *pattern, const char *name)
{
    if (!*pattern) return !*name;
    if (*pattern == '*') {
        while (*pattern == '*') ++pattern;
        for (;;) {
            if (wildcard(pattern, name)) return 1;
            if (!*name) return 0;
            ++name;
        }
    }
    if (!*name) return 0;
    if (*pattern == '?' || *pattern == *name)
        return wildcard(pattern + 1, name + 1);
    return 0;
}

/* A directory on this card. lib/cardio's X-T20 listing reports subdirectories as records with
 * attribute 0x10 and size 0, before the files, when the pattern has no extension or the extension
 * "*" (cardio/xpp/listing.c). Listing a folder only reads its children, so a
 * directory needs no parent record. */
static char card_dirs[MAX_DIRS][160];

static int put_dir(const char *folder, const char *name)
{
    char path[160];
    int index;
    card_path(path, sizeof path, folder, name);
    for (index = 0; index < MAX_DIRS; ++index)
        if (!strcmp(card_dirs[index], path)) return 0;
    for (index = 0; index < MAX_DIRS; ++index)
        if (!card_dirs[index][0]) {
            copy_text(card_dirs[index], sizeof card_dirs[index], path);
            return 0;
        }
    return -1;
}

static void clear_dirs(void)
{
    memset(card_dirs, 0, sizeof card_dirs);
}

/* The pattern's folder pass: "*", "*.*" and extension-less patterns ask for folders with the
 * pattern's name part; any other extension lists files only. */
static int folder_pass_pattern(const char *pattern, char *name_pattern,
                               unsigned int capacity)
{
    const char *dot = strchr(pattern, '.');
    if (!dot) {
        copy_text(name_pattern, capacity, pattern);
        return 1;
    }
    if (dot != pattern && dot[1] == '*' && !dot[2]) {
        unsigned int length = (unsigned int) (dot - pattern);
        if (length >= capacity) length = capacity - 1;
        memcpy(name_pattern, pattern, length);
        name_pattern[length] = 0;
        return 1;
    }
    return 0;
}

/* The children of `folder` whose path starts with it and holds no further separator. */
static const char *child_name(const char *path, const char *folder,
                              unsigned int length)
{
    if (length && !strncmp(path, folder, length) && path[length] == '\\')
        return path + length + 1;
    if (!length) return path;
    return 0;
}

/* One listing on this card. `folders` is FM_Cardio_listAll: it runs the folder pass first
 * when the pattern reaches a name without an extension, and both passes share the entries and
 * capacity and count in job->seen. Compiling with -DHOST_FOLDER_BLIND=1 drops the folder records,
 * reproducing the X-T20 listing before the folder pass: the report shows what the callers did. */
static int card_list(struct FM_CardioJob *job, const char *folder,
                     const char *pattern, struct FM_CardioEntry *entries,
                     int capacity, int folders)
{
    ++cardio_starts;
    unsigned int length = folder && folder[0] ? (unsigned int) strlen(folder) : 0;
    unsigned int stored = 0, seen = 0;
    char name_pattern[16];
    int index;
    current_job = job;
#ifndef HOST_FOLDER_BLIND
    if (folders && folder_pass_pattern(pattern, name_pattern, sizeof name_pattern)) {
        for (index = 0; index < MAX_DIRS; ++index) {
            const char *name;
            if (!card_dirs[index][0]) continue;
            name = child_name(card_dirs[index], folder, length);
            if (!name || strchr(name, '\\')) continue;
            if (strchr(name, '.')) continue;      /* a folder with an extension is not listed */
            if (!wildcard(name_pattern, name)) continue;
            ++seen;
            if ((int) stored < capacity) {
                memset(&entries[stored], 0, sizeof entries[stored]);
                copy_text(entries[stored].name, sizeof entries[stored].name, name);
                entries[stored].attributes = 0x10;
                entries[stored].bytes = 0;
                ++stored;
            }
        }
    }
#else
    (void) folders;
    (void) name_pattern;
#endif
    for (index = 0; index < MAX_FILES; ++index) {
        struct memfile *file = &card_files[index];
        const char *name;
        if (!file->data) continue;
        name = child_name(file->path, folder, length);
        if (!name || strchr(name, '\\') || !wildcard(pattern, name)) continue;
        ++seen;
        if (guarded_bundle_size && file->size == guarded_bundle_size)
            stock_busy_until = now_ms + 2000u;
        if ((int) stored < capacity) {
            memset(&entries[stored], 0, sizeof entries[stored]);
            copy_text(entries[stored].name, sizeof entries[stored].name, name);
            entries[stored].attributes = 0;
            entries[stored].bytes = file->size;
            ++stored;
        }
    }
    job->count = (int) stored;
    job->seen = (int) seen;
    finish_job(0);
    return 0;
}

int FM_Cardio_list(struct FM_CardioJob *job, const char *folder,
                    const char *pattern, struct FM_CardioEntry *entries,
                    int capacity)
{
    return card_list(job, folder, pattern, entries, capacity, 0);
}

int FM_Cardio_listAll(struct FM_CardioJob *job, const char *folder,
                        const char *pattern, struct FM_CardioEntry *entries,
                        int capacity)
{
    return card_list(job, folder, pattern, entries, capacity, 1);
}

int FM_Cardio_read(struct FM_CardioJob *job, const char *folder,
                    const char *name, char *buffer, int size)
{
    struct memfile *file;
    unsigned int take;
    ++cardio_starts;
    current_job = job;
    if (stall_reads) {
        /* Never completes: wait_job must abandon and park the buffer. */
        stalled_buffer = buffer;
        job->state = FM_CARDIO_BUSY;
        return 0;
    }
    file = find_one(card_files, folder, name);
    if (!file || size <= 0) { finish_job(6); return 0; }
    take = file->size;
    if (take > (unsigned int) size - 1) take = (unsigned int) size - 1;
    memcpy(buffer, file->data, take);
    buffer[take] = 0;
    job->length = (int) take;
    finish_job(0);
    return 0;
}

int FM_Cardio_readAt(struct FM_CardioJob *job, const char *folder,
                       const char *name, char *buffer, int length,
                       unsigned int offset)
{
    struct memfile *file;
    unsigned int take;
    ++cardio_starts;
    current_job = job;
    if (length <= 0 || FM_Cardio_stockBusy()) return -1;
    ++read_at_calls;
    file = find_one(card_files, folder, name);
    if (!file) { finish_job(6); return 0; }
    if (offset >= file->size) { job->length = 0; finish_job(0); return 0; }
    take = file->size - offset;
    if (take > (unsigned int) length) take = (unsigned int) length;
    memcpy(buffer, file->data + offset, take);
    job->length = (int) take;
    finish_job(0);
    return 0;
}

enum { SD_CARD = 1 };
FM_CardioMedium FM_CardioCurrentMedium(void) { return SD_CARD; }

int FM_Cardio_write(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder,
                     const char *name, char *buffer, int length)
{
    assert(medium == SD_CARD);
    ++cardio_starts;
    current_job = job;
    if (length <= 0) return -1;
    if (put_one(card_files, folder, name, buffer, (unsigned int) length)) {
        finish_job(7);
        return 0;
    }
    finish_job(0);
    return 0;
}

int FM_Cardio_writeAt(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder,
                        const char *name, char *buffer, int length,
                        unsigned int offset)
{
    struct memfile *file;
    unsigned char *data;
    assert(medium == SD_CARD);
    ++cardio_starts;
    current_job = job;
    if (length <= 0) return -1;
    if (!strcmp(name, fail_copy_name)) { finish_job(5); return 0; }
    file = find_one(card_files, folder, name);
    if (!file && offset) { finish_job(6); return 0; }
    if (!file) return FM_Cardio_write(job, medium, folder, name, buffer, length);
    data = malloc(offset + (unsigned int) length);
    if (!data) { finish_job(7); return 0; }
    if (file->size) memcpy(data, file->data, file->size);
    if (offset > file->size) memset(data + file->size, 0, offset - file->size);
    memcpy(data + offset, buffer, (unsigned int) length);
    free(file->data);
    file->data = data;
    file->size = offset + (unsigned int) length;
    finish_job(0);
    return 0;
}

int FM_Cardio_delete(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder,
                      const char *name)
{
    assert(medium == SD_CARD);
    ++cardio_starts;
    current_job = job;
    if (!find_one(card_files, folder, name)) { finish_job(6); return 0; }
    delete_one(card_files, folder, name);
    finish_job(0);
    return 0;
}

int FM_Cardio_busy(void) { return 0; }
int FM_Cardio_ready(void) { return 1; }
int FM_Cardio_stockBusy(void) { return now_ms < stock_busy_until; }
void FM_Cardio_abandon(struct FM_CardioJob *job)
{
    ++cardio_abandons;
    job->status = -1;
    job->state = FM_CARDIO_FAILED;
}
int x70_lifetime_stopping(void) { return 0; }

/* Live heap blocks, so the cache fake can tell a block's own lines from its
 * neighbors'. */
#define HOST_BLOCKS 64
static struct { unsigned char *start; unsigned int bytes; } host_blocks[HOST_BLOCKS];

void *x70_malloc(unsigned int bytes)
{
    unsigned int index;
    if (allocation_limit && bytes > allocation_limit) return 0;
    void *block = malloc(bytes);
    if (!block) return 0;
    ++alloc_live;
    for (index = 0; index < HOST_BLOCKS && host_blocks[index].start; ++index) {}
    if (index == HOST_BLOCKS) abort();
    host_blocks[index].start = block;
    host_blocks[index].bytes = bytes;
    return block;
}

void x70_free(void *block)
{
    unsigned int index;
    if (!block) return;
    --alloc_live;
    for (index = 0; index < HOST_BLOCKS && host_blocks[index].start != block; ++index) {}
    if (index == HOST_BLOCKS) abort();
    host_blocks[index].start = 0;
    free(block);
}

/* The body's data-cache line: 64 bytes on X-Processor Pro, 32 on EXR II. */
static struct FM_CachesCapabilities cache_capabilities = {64u, 0u, 0, 0, 0};
static int cache_refuse;   /* the next maintenance is refused, as lib/caches refuses */
static unsigned int cache_ranges;

const struct FM_CachesCapabilities *FM_Caches_capabilities(void) { return &cache_capabilities; }

/* SD read buffers must own whole cache lines of the body's line size, inside
 * one live heap block: maintenance of any other line would discard or write
 * back a neighbor's bytes on the camera. */
static void whole_lines(const void *storage, unsigned int bytes)
{
    const unsigned char *first = storage;
    unsigned int index;
    if (((unsigned long) storage | bytes) & (cache_capabilities.line_bytes - 1u)) {
        fprintf(stderr, "cache maintenance on partial %u-byte lines %p+%u\n",
                cache_capabilities.line_bytes, storage, bytes);
        abort();
    }
    for (index = 0; index < HOST_BLOCKS; ++index)
        if (host_blocks[index].start && first >= host_blocks[index].start &&
            first + bytes <= host_blocks[index].start + host_blocks[index].bytes)
            return;
    fprintf(stderr, "cache maintenance %p+%u outside one live heap block\n", storage, bytes);
    abort();
}

int (FM_Caches_transfer)(const void *storage, unsigned int bytes, enum FM_CachesKind kind,
                        enum FM_CachesFlags flags)
{
    (void)kind; (void)flags;
    if (cache_refuse) { cache_refuse = 0; return 0; }
    whole_lines(storage, bytes);
    ++cache_ranges;
    return 1;
}

/* ---- worker, platform, Wi-Fi and services ---- */

static fm_net_worker_job pending_job;
static void *pending_context;
static int worker_busy;

int fm_net_worker_start(void) { return 0; }

int fm_net_worker_submit(fm_net_worker_job job, void *context)
{
    if (worker_busy) return -2;
    pending_job = job;
    pending_context = context;
    worker_busy = 1;
    return 0;
}

int fm_net_worker_poll(void)
{
    fm_net_worker_job job = pending_job;
    if (!job) return 0;
    pending_job = 0;
    job(pending_context);
    worker_busy = 0;
    return 1;
}

int fm_net_worker_busy(void) { return worker_busy; }
int fm_net_worker_last_result(void) { return 0; }

uint32_t x70_ota_update_now_ms(void) { return now_ms; }
void x70_ota_update_delay(void) { now_ms += 10; }
int x70_ota_update_power_hold(void) { ++power_hold_calls; return 0; }
void x70_ota_update_power_release(void) { ++power_release_calls; }

int fm_net_platform_dns_from_lease(const struct fm_net_lease_dns *lease)
{
    ++dns_calls;
    dns_seen[0] = lease->dns[0];
    dns_seen[1] = lease->dns[1];
    return 0;
}

int nuttx_net_ntp_sync(const char *server)
{
    ++ntp_calls;
    (void) server;
    return 0;
}

static x70_wifi_callback wifi_callback;
static void *wifi_context;
static int wifi_link;
static int wifi_pending;
static struct x70_wifi_result wifi_result;

int x70_wifi_start(void *owner, x70_wifi_callback callback, void *context,
                   uint32_t timeout_ms, uint32_t now)
{
    (void) owner; (void) timeout_ms; (void) now;
    ++wifi_start_calls;
    wifi_callback = callback;
    wifi_context = context;
    wifi_link = X70_WIFI_LINK_READY;
    memset(&wifi_result, 0, sizeof wifi_result);
    wifi_result.event = X70_WIFI_EVENT_STARTED;
    wifi_pending = 1;
    return X70_WIFI_OK;
}

int x70_wifi_join(void *owner, const void *ssid, int ssid_length, int security,
                  const void *key, int key_length, x70_wifi_callback callback,
                  void *context, uint32_t timeout_ms, uint32_t now)
{
    (void) owner; (void) key; (void) key_length; (void) timeout_ms; (void) now;
    ++wifi_join_calls;
    join_security = security;
    join_ssid_length = ssid_length;
    if (ssid_length <= (int) sizeof join_ssid) {
        memcpy(join_ssid, ssid, (size_t) ssid_length);
        memset(join_ssid + ssid_length, 0, sizeof join_ssid - (size_t) ssid_length);
    }
    wifi_callback = callback;
    wifi_context = context;
    wifi_link = X70_WIFI_LINK_CONNECTED;
    memset(&wifi_result, 0, sizeof wifi_result);
    wifi_result.event = X70_WIFI_EVENT_JOINED;
    wifi_result.status = 0;
    wifi_result.lease.dns[0] = 0x08080808u;
    wifi_result.lease.dns[1] = 0x01010101u;
    wifi_pending = 1;
    return X70_WIFI_OK;
}

int x70_wifi_poll(uint32_t now)
{
    (void) now;
    if (!wifi_pending) return 0;
    wifi_pending = 0;
    if (wifi_callback) wifi_callback(wifi_context, &wifi_result);
    return 1;
}

int x70_wifi_stop(void *owner, x70_wifi_callback callback, void *context,
                  uint32_t timeout_ms, uint32_t now)
{
    (void) owner; (void) timeout_ms; (void) now;
    ++wifi_stop_calls;
    wifi_callback = callback;
    wifi_context = context;
    wifi_link = X70_WIFI_LINK_IDLE;
    memset(&wifi_result, 0, sizeof wifi_result);
    wifi_result.event = X70_WIFI_EVENT_STOPPED;
    wifi_pending = 1;
    return X70_WIFI_OK;
}

int x70_wifi_release(void *owner)
{
    (void) owner;
    wifi_link = X70_WIFI_LINK_IDLE;
    return 0;
}

int x70_wifi_link_state(void) { return wifi_link; }
void *x70_wifi_owner(void) { return 0; }

/* ---- HTTPS stand-in ---- */

struct FmHttpsClient {
    int marker;
};

static struct FmHttpsClient https_client;

FmHttpsClient *fm_https_client_create(const FmHttpsConfig *config,
                                     FmHttpsStatus *status)
{
    ++https_create_count;
    root_seen = (unsigned int) config->root_ca_pem_size;
    root_hash = fnv1a(config->root_ca_pem, (unsigned int) config->root_ca_pem_size);
    if (!config->root_ca_pem_size) {
        if (status) *status = FM_HTTPS_TLS_SETUP_FAILED;
        return 0;
    }
    if (status) *status = FM_HTTPS_OK;
    return &https_client;
}

void fm_https_client_destroy(FmHttpsClient *client)
{
    (void) client;
    ++https_destroy_count;
}

void fm_https_client_disconnect(FmHttpsClient *client) { (void) client; }

FmHttpsStatus fm_https_get(FmHttpsClient *client, const char *url,
                           size_t start_offset, FmHttpsSink sink,
                           void *sink_context, FmHttpsResponse *response)
{
    const char *path = strstr(url, "://");
    struct memfile *file;
    const char *slash;
    char name[32];
    (void) client;
    if (!path) return FM_HTTPS_INVALID_URL;
    slash = strchr(path + 3, '/');
    if (!slash) return FM_HTTPS_INVALID_URL;
    path = slash;
    memset(response, 0, sizeof *response);
    if (!strncmp(path, "/ota/store/", 11)) {
        const char *file_name = path + 11;
        unsigned int length = (unsigned int) strlen(file_name);
        if (length >= sizeof name) return FM_HTTPS_HTTP_FAILED;
        memcpy(name, file_name, length + 1);
        if (request_count < MAX_REQUESTS) {
            copy_text(requests[request_count].name, sizeof requests[0].name,
                      name);
            requests[request_count].offset = (unsigned int) start_offset;
            ++request_count;
        }
        file = find_in(server_files, name);
        if (!file) { response->status_code = 404; return FM_HTTPS_OK; }
        response->status_code = start_offset ? 206 : 200;
        response->content_length = file->size;
        if (!strcmp(name, cancel_name) && start_offset == 0) {
            unsigned int first = file->size < 500 ? file->size : 500;
            if (first && sink(sink_context, file->data, first))
                return FM_HTTPS_SINK_FAILED;
            (void) x70_ota_update_cancel();
            if (file->size > first && sink(sink_context, file->data + first,
                                           file->size - first))
                return FM_HTTPS_SINK_FAILED;
            return FM_HTTPS_OK;
        }
        if (start_offset < file->size) {
            const unsigned char *data = file->data + start_offset;
            unsigned int length = file->size - (unsigned int) start_offset;
            if (!strcmp(name, break_name) && break_after && !start_offset) {
                unsigned int send = length < break_after ? length : break_after;
                if (send && sink(sink_context, data, send))
                    return FM_HTTPS_SINK_FAILED;
                response->body_length = send;
                return FM_HTTPS_SINK_FAILED;
            }
            if (sink(sink_context, data, length)) return FM_HTTPS_SINK_FAILED;
            response->body_length = length;
        }
        return FM_HTTPS_OK;
    }
    if (!strcmp(path, "/ota/" TEST_FIRMWARE "/latest.json")) {
        size_t length = strlen(server_latest);
        response->status_code = 200;
        response->content_length = length;
        if (sink(sink_context, (const uint8_t *) server_latest, length))
            return FM_HTTPS_SINK_FAILED;
        response->body_length = length;
        return FM_HTTPS_OK;
    }
    response->status_code = 404;
    return FM_HTTPS_OK;
}

const char *fm_https_status_string(FmHttpsStatus status)
{
    (void) status;
    return "";
}

/* ---- test helpers ---- */

static void reset_all(void)
{
    clear_in(card_files);
    clear_in(server_files);
    clear_dirs();
    server_latest[0] = 0;
    request_count = 0;
    break_name[0] = 0;
    break_after = 0;
    cancel_name[0] = 0;
    https_create_count = https_destroy_count = 0;
    root_seen = 0;
    root_hash = 0;
    read_at_calls = 0;
    guarded_bundle_size = stock_busy_until = 0;
    allocation_limit = 0;
    fail_copy_name[0] = 0;
    stall_reads = 0;
    cardio_starts = cardio_abandons = 0;
    stalled_buffer = 0;
    ntp_calls = dns_calls = wifi_start_calls = wifi_join_calls = 0;
    wifi_stop_calls = power_hold_calls = power_release_calls = 0;
    now_ms = 0;
    dns_seen[0] = dns_seen[1] = 0;
    join_ssid_length = join_security = 0;
    wifi_link = X70_WIFI_LINK_IDLE;
    wifi_pending = 0;
    memset(&wifi_result, 0, sizeof wifi_result);
    worker_busy = 0;
    pending_job = 0;
}

static int put_store_file(const void *data, unsigned int size, char hash[65])
{
    char name[X70_OTA_NAME_SIZE];
    unsigned char digest[32];
    sha_hex(data, size, hash);
    x70_ota_hash_digest(hash, digest);
    x70_ota_store_name(digest, name);
    return put_one(card_files, "FUJIMOD\\SYSTEM\\STORE", name, data, size);
}

static int server_put_file(const void *data, unsigned int size,
                           char hash[65], char name[X70_OTA_NAME_SIZE])
{
    unsigned char digest[32];
    sha_hex(data, size, hash);
    x70_ota_hash_digest(hash, digest);
    x70_ota_store_name(digest, name);
    return put_in(server_files, name, data, size);
}

static void set_networks(void)
{
    static const char text[] =
        "{\"version\":1,\"networks\":[{\"ssid\":\"Camera OTA\","
        "\"security\":\"wpa2\",\"passphrase\":\"password123\"}]}";
    put_one(card_files, "FUJIMOD", "NETWORKS.JSN", text,
            (unsigned int) strlen(text));
}

static void set_manifest(const char *slot, int gen, const char *version,
                         const char *path, const char *hash)
{
    char text[1024];
    snprintf(text, sizeof text,
             "{\"gen\":%d,\"version\":\"%s\",\"fs\":{\"%s\":\"%s\"}}",
             gen, version, path, hash);
    put_one(card_files, TEST_SYSTEM_FOLDER, slot, text,
            (unsigned int) strlen(text));
}

static void set_manifest_pair(const char *slot, int gen, const char *version,
                              const char *first_path, const char *first_hash,
                              const char *second_path, const char *second_hash)
{
    char text[1024];
    snprintf(text, sizeof text,
             "{\"gen\":%d,\"version\":\"%s\",\"fs\":{\"%s\":\"%s\",\"%s\":\"%s\"}}",
             gen, version, first_path, first_hash, second_path, second_hash);
    put_one(card_files, TEST_SYSTEM_FOLDER, slot, text,
            (unsigned int) strlen(text));
}

static void set_release(const char *version, const struct release_entry *entries,
                        int count)
{
    char *cursor = server_latest;
    int index;
    cursor += snprintf(cursor, RELEASE_TEXT - (size_t) (cursor - server_latest),
                       "{\"firmware\":\"" TEST_FIRMWARE "\",\"version\":\"%s\",\"fs\":{",
                       version);
    for (index = 0; index < count; ++index) {
        cursor += snprintf(cursor,
                           RELEASE_TEXT - (size_t) (cursor - server_latest),
                           "%s\"%s\":{\"sha256\":\"%s\",\"size\":%u}",
                           index ? "," : "", entries[index].path,
                           entries[index].hash, entries[index].size);
    }
    snprintf(cursor, RELEASE_TEXT - (size_t) (cursor - server_latest), "}}");
}

static int start_and_run(void)
{
    if (x70_ota_update_start() != 0) return -1;
    if (!fm_net_worker_poll()) return -1;
    return 0;
}

static int has_card_file(const char *folder, const char *name)
{
    return find_one(card_files, folder, name) != 0;
}

static int request_offset(const char *name, unsigned int *offset)
{
    unsigned int index;
    for (index = request_count; index--;)
        if (!strcmp(requests[index].name, name)) {
            if (offset) *offset = requests[index].offset;
            return 1;
        }
    return 0;
}

/* ---- scenarios ---- */

static const char certificate[] =
    "-----BEGIN CERTIFICATE-----\nTEST-ROOT\n-----END CERTIFICATE-----\n";

static int test_first_install(void)
{
    static const unsigned char stage3[] = "STAGE3-PAYLOAD-0123456789";
    struct release_entry entries[2];
    char cert_hash[65], stage_hash[65], name[X70_OTA_NAME_SIZE];
    reset_all();
    set_networks();
    CHECK(put_store_file(certificate, sizeof certificate - 1, cert_hash) == 0);
    set_manifest("A.JSN", 1, "0.1.0", "/etc/ssl/cert.pem", cert_hash);
    CHECK(server_put_file(stage3, sizeof stage3 - 1, stage_hash, name) == 0);
    entries[0].path = "/etc/ssl/cert.pem";
    copy_text(entries[0].hash, sizeof entries[0].hash, cert_hash);
    entries[0].size = sizeof certificate - 1;
    entries[1].path = "/boot/fujimod.bin";
    copy_text(entries[1].hash, sizeof entries[1].hash, stage_hash);
    entries[1].size = sizeof stage3 - 1;
    set_release("0.2.0", entries, 2);

    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_UPDATED);
    CHECK(x70_ota_update_progress.status == X70_OTA_CLIENT_UPDATED);
    CHECK(!strcmp(x70_ota_update_progress.version, "0.2.0"));
    CHECK(!strcmp(x70_ota_update_progress.previous_version, "0.1.0"));
    CHECK(x70_ota_update_progress.root_bytes == sizeof certificate - 1);
    CHECK(https_create_count == 1 && https_destroy_count == 1);
    CHECK(root_seen == sizeof certificate - 1);
    CHECK(alloc_live == 0);
    CHECK(has_card_file(TEST_SYSTEM_FOLDER, "B.JSN"));
    CHECK(has_card_file("FUJIMOD\\SYSTEM\\STORE", name));
    CHECK(wifi_start_calls == 1 && wifi_join_calls == 1 && wifi_stop_calls == 1);
    CHECK(power_hold_calls == 1 && power_release_calls == 1);
    CHECK(ntp_calls == 1 && dns_calls == 1);
    CHECK(dns_seen[0] == 0x08080808u && dns_seen[1] == 0x01010101u);
    CHECK(join_ssid_length == 10 && !memcmp(join_ssid, "Camera OTA", 10));
    CHECK(join_security == X70_WIFI_WPA2);
    CHECK(!strcmp(x70_ota_update_host, "fujimod.com"));
    CHECK(x70_ota_update_port == 443);
    return 0;
}

/* A maintenance lib/caches refuses fails the read it was for: the update
 * stops before installing anything, and every block is freed. */
static int test_refused_maintenance_fails_read(void)
{
    static const unsigned char stage3[] = "STAGE3-PAYLOAD-0123456789";
    struct release_entry entries[2];
    char cert_hash[65], stage_hash[65], name[X70_OTA_NAME_SIZE];
    reset_all();
    set_networks();
    CHECK(put_store_file(certificate, sizeof certificate - 1, cert_hash) == 0);
    set_manifest("A.JSN", 1, "0.1.0", "/etc/ssl/cert.pem", cert_hash);
    CHECK(server_put_file(stage3, sizeof stage3 - 1, stage_hash, name) == 0);
    entries[0].path = "/etc/ssl/cert.pem";
    copy_text(entries[0].hash, sizeof entries[0].hash, cert_hash);
    entries[0].size = sizeof certificate - 1;
    entries[1].path = "/boot/fujimod.bin";
    copy_text(entries[1].hash, sizeof entries[1].hash, stage_hash);
    entries[1].size = sizeof stage3 - 1;
    set_release("0.2.0", entries, 2);
    cache_refuse = 1;
    start_and_run();
    CHECK(!cache_refuse);
    CHECK(x70_ota_update_progress.state != X70_OTA_UPDATE_UPDATED);
    CHECK(!has_card_file("FUJIMOD\\SYSTEM\\STORE", name));
    CHECK(alloc_live == 0);
    return 0;
}

static int test_large_bundle_streams(void);

/* A heap block beside an SD read buffer keeps its bytes: the buffer's
 * maintained lines lie inside its own block (whole_lines), and the bytes
 * read are the card's (root_hash). */
static int test_neighbor_block_survives_reads(void)
{
    /* A heap block of its own, outside the scenario's alloc_live count. */
    unsigned char *neighbor = x70_malloc(48);
    unsigned int index, ranges = cache_ranges;
    CHECK(neighbor != 0);
    --alloc_live;
    for (index = 0; index < 48; ++index) neighbor[index] = (unsigned char) (0xa5u ^ index);
    CHECK(test_large_bundle_streams() == 0);
    CHECK(cache_ranges > ranges);
    for (index = 0; index < 48; ++index) CHECK(neighbor[index] == (unsigned char) (0xa5u ^ index));
    ++alloc_live;
    x70_free(neighbor);
    return 0;
}

static int test_up_to_date(void)
{
    static const unsigned char stage3[] = "STAGE3-PAYLOAD-0123456789";
    struct release_entry entries[2];
    char cert_hash[65], stage_hash[65], name[X70_OTA_NAME_SIZE];
    reset_all();
    set_networks();
    CHECK(put_store_file(certificate, sizeof certificate - 1, cert_hash) == 0);
    set_manifest("A.JSN", 1, "0.2.0", "/etc/ssl/cert.pem", cert_hash);
    CHECK(server_put_file(stage3, sizeof stage3 - 1, stage_hash, name) == 0);
    entries[0].path = "/etc/ssl/cert.pem";
    copy_text(entries[0].hash, sizeof entries[0].hash, cert_hash);
    entries[0].size = sizeof certificate - 1;
    entries[1].path = "/boot/fujimod.bin";
    copy_text(entries[1].hash, sizeof entries[1].hash, stage_hash);
    entries[1].size = sizeof stage3 - 1;
    set_release("0.2.0", entries, 2);
    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_UP_TO_DATE);
    CHECK(x70_ota_update_progress.status == X70_OTA_CLIENT_UP_TO_DATE);
    CHECK(!has_card_file(TEST_SYSTEM_FOLDER, "B.JSN"));
    return 0;
}

/* The card's folders: lib/cardio's X-T20 listing puts FUJIMOD/SYSTEM's version folders before
 * the files, and the OTA sweep finds the installed manifests only through them (ota_store.c
 * x70_ota_sweep; without the folders every store file it does not know is removed). The store
 * reports folders to the library with the directory flag, which the sweep skips where it looks
 * for files. */
static int test_folder_listing(void)
{
    static const unsigned char old_payload[] = "OLD-STAGE3-PAYLOAD";
    struct release_entry entries[1];
    struct x70_ota_dirent listing[4];
    struct x70_ota_store *store = x70_ota_update_store();
    char cert_hash[65], old_hash[65], name[X70_OTA_NAME_SIZE], old_name[X70_OTA_NAME_SIZE];
    unsigned char digest[32];
    int count;

    reset_all();
    set_networks();
    /* An earlier update stored two files and named both in the installed manifest. */
    CHECK(put_store_file(certificate, sizeof certificate - 1, cert_hash) == 0);
    CHECK(put_store_file(old_payload, sizeof old_payload - 1, old_hash) == 0);
    x70_ota_hash_digest(cert_hash, digest);
    x70_ota_store_name(digest, name);
    x70_ota_hash_digest(old_hash, digest);
    x70_ota_store_name(digest, old_name);
    set_manifest_pair("A.JSN", 1, "0.1.0", "/etc/ssl/cert.pem", cert_hash,
                      "/boot/fujimod.bin", old_hash);
    CHECK(put_dir("FUJIMOD\\SYSTEM", TEST_FIRMWARE) == 0);
    CHECK(put_dir("FUJIMOD\\SYSTEM\\STORE", "NOTES") == 0);

    /* A newer release that keeps only the certificate: the sweep reads the installed manifest
     * through the version folder and therefore keeps the old payload too. Without the folder
     * records (the listing before the folder pass) the sweep knows no installed roots and
     * removes that file; -DHOST_FOLDER_BLIND=1 shows exactly that. */
    entries[0].path = "/etc/ssl/cert.pem";
    copy_text(entries[0].hash, sizeof entries[0].hash, cert_hash);
    entries[0].size = sizeof certificate - 1;
    set_release("0.2.0", entries, 1);
    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_UPDATED);
    CHECK(has_card_file("FUJIMOD\\SYSTEM\\STORE", name));
    CHECK(has_card_file("FUJIMOD\\SYSTEM\\STORE", old_name));
    CHECK(has_card_file(TEST_SYSTEM_FOLDER, "B.JSN"));

    /* The store lists the folder with the directory flag, before the files: that flag is what
     * makes the sweep recurse into the version folder instead of treating it as a file. */
    count = store->files->list(store->files->context, "FUJIMOD/SYSTEM", listing, 4);
    CHECK(count == 1);
    CHECK(listing[0].directory == 1 && !strcmp(listing[0].name, TEST_FIRMWARE));
    count = store->files->list(store->files->context, "FUJIMOD/SYSTEM/STORE", listing, 4);
    CHECK(count == 3);
    CHECK(listing[0].directory == 1 && !strcmp(listing[0].name, "NOTES"));
    CHECK(listing[1].directory == 0 && !strcmp(listing[1].name, name));
    CHECK(listing[2].directory == 0 && !strcmp(listing[2].name, old_name));
    return 0;
}

static int test_resume(void)
{
    unsigned char large[10000];
    struct release_entry entries[2];
    char cert_hash[65], large_hash[65], name[X70_OTA_NAME_SIZE];
    char partial[16];
    unsigned int offset = 0;
    unsigned int index;
    reset_all();
    for (index = 0; index < sizeof large; ++index)
        large[index] = (unsigned char) index;
    set_networks();
    CHECK(put_store_file(certificate, sizeof certificate - 1, cert_hash) == 0);
    set_manifest("A.JSN", 1, "0.1.0", "/etc/ssl/cert.pem", cert_hash);
    CHECK(server_put_file(large, sizeof large, large_hash, name) == 0);
    entries[0].path = "/etc/ssl/cert.pem";
    copy_text(entries[0].hash, sizeof entries[0].hash, cert_hash);
    entries[0].size = sizeof certificate - 1;
    entries[1].path = "/boot/fujimod.bin";
    copy_text(entries[1].hash, sizeof entries[1].hash, large_hash);
    entries[1].size = sizeof large;
    set_release("0.3.0", entries, 2);
    copy_text(break_name, sizeof break_name, name);
    break_after = 3000;
    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_FAILED);
    CHECK(!has_card_file(TEST_SYSTEM_FOLDER, "B.JSN"));
    snprintf(partial, sizeof partial, "%.11s~", name);
    CHECK(has_card_file("FUJIMOD\\SYSTEM\\STORE", partial));
    CHECK(find_one(card_files, "FUJIMOD\\SYSTEM\\STORE", partial)->size == 3000);
    break_name[0] = 0;
    break_after = 0;
    request_count = 0;
    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_UPDATED);
    CHECK(request_offset(name, &offset) && offset == 3000);
    CHECK(has_card_file("FUJIMOD\\SYSTEM\\STORE", name));
    CHECK(!has_card_file("FUJIMOD\\SYSTEM\\STORE", partial));
    {
        struct memfile *file = find_one(card_files, "FUJIMOD\\SYSTEM\\STORE", name);
        CHECK(file && file->size == sizeof large);
        CHECK(!memcmp(file->data, large, sizeof large));
    }
    return 0;
}

/* A trust bundle above CARD_STREAM_LIMIT is read back through bounded card
 * reads (FM_Cardio_readAt) instead of one heap block. */
static int test_large_bundle_streams(void)
{
    static const unsigned char stage3[] = "STAGE3-PAYLOAD-0123456789";
    unsigned int size = 40000, index;
    unsigned char *bundle;
    struct release_entry entries[2];
    char cert_hash[65], stage_hash[65], name[X70_OTA_NAME_SIZE];
    reset_all();
    set_networks();
    bundle = malloc(size);
    CHECK(bundle != 0);
    for (index = 0; index < size; ++index)
        bundle[index] = (unsigned char) (index * 31u + 7u);
    CHECK(put_store_file(bundle, size, cert_hash) == 0);
    guarded_bundle_size = size;
    set_manifest("A.JSN", 1, "0.1.0", "/etc/ssl/cert.pem", cert_hash);
    CHECK(server_put_file(stage3, sizeof stage3 - 1, stage_hash, name) == 0);
    entries[0].path = "/etc/ssl/cert.pem";
    copy_text(entries[0].hash, sizeof entries[0].hash, cert_hash);
    entries[0].size = size;
    entries[1].path = "/boot/fujimod.bin";
    copy_text(entries[1].hash, sizeof entries[1].hash, stage_hash);
    entries[1].size = sizeof stage3 - 1;
    set_release("0.2.0", entries, 2);

    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_UPDATED);
    CHECK(x70_ota_update_progress.root_bytes == size);
    CHECK(root_seen == size);
    CHECK(root_hash == fnv1a(bundle, size));
    CHECK(read_at_calls > 0);
    CHECK(alloc_live == 0);
    free(bundle);
    return 0;
}

static int test_large_blob_resumes_publication(void)
{
    static unsigned char large[651656];
    const char *folder = "FUJIMOD\\SYSTEM\\STORE";
    struct release_entry entries[2];
    char cert_hash[65], name[X70_OTA_NAME_SIZE], partial[16];
    struct memfile *file;
    unsigned int index, requested_offset;
    reset_all();
    allocation_limit = 65536;
    set_networks();
    CHECK(put_store_file(certificate, sizeof certificate - 1, cert_hash) == 0);
    set_manifest("A.JSN", 1, "0.1.0", "/etc/ssl/cert.pem", cert_hash);
    for (index = 0; index < sizeof large; ++index)
        large[index] = (unsigned char)(index * 31u + index / 4096);
    entries[0].path = "/etc/ssl/cert.pem";
    copy_text(entries[0].hash, sizeof entries[0].hash, cert_hash);
    entries[0].size = sizeof certificate - 1;
    entries[1].path = "/firmware.patch";
    entries[1].size = sizeof large;
    CHECK(server_put_file(large, sizeof large, entries[1].hash, name) == 0);
    set_release("0.1.1", entries, 2);
    snprintf(partial, sizeof partial, "%.11s~", name);
    copy_text(fail_copy_name, sizeof fail_copy_name, name);
    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_FAILED);
    CHECK(!has_card_file(TEST_SYSTEM_FOLDER, "B.JSN"));
    file = find_one(card_files, folder, partial);
    CHECK(file && file->size == sizeof large);
    file = find_one(card_files, folder, name);
    CHECK(file && file->size && file->size <= allocation_limit);
    CHECK(!memcmp(file->data, large, file->size));

    /* A different blob sharing this short name must never be overwritten. */
    fail_copy_name[0] = 0;
    file->data[0] ^= 1u;
    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.status == X70_OTA_CLIENT_ERROR_HASH);
    CHECK(!has_card_file(TEST_SYSTEM_FOLDER, "B.JSN"));
    CHECK(has_card_file(folder, partial));
    file = find_one(card_files, folder, name);
    CHECK(file && file->data[0] == (large[0] ^ 1u));

    file->data[0] ^= 1u;
    request_count = 0;
    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_UPDATED);
    CHECK(!request_offset(name, &requested_offset));
    CHECK(has_card_file(TEST_SYSTEM_FOLDER, "B.JSN"));
    CHECK(!has_card_file(folder, partial));
    file = find_one(card_files, folder, name);
    CHECK(file && file->size == sizeof large && !memcmp(file->data, large, sizeof large));
    CHECK(alloc_live == 0);
    return 0;
}

static int test_corrupt_rejected(void)
{
    unsigned char expected[600], wrong[600];
    struct release_entry entries[2];
    char cert_hash[65], expected_hash[65], name[X70_OTA_NAME_SIZE];
    unsigned int index;
    reset_all();
    for (index = 0; index < sizeof expected; ++index) {
        expected[index] = (unsigned char) (index * 3);
        wrong[index] = (unsigned char) (index + 1);
    }
    set_networks();
    CHECK(put_store_file(certificate, sizeof certificate - 1, cert_hash) == 0);
    set_manifest("A.JSN", 1, "0.1.0", "/etc/ssl/cert.pem", cert_hash);
    sha_hex(expected, sizeof expected, expected_hash);
    {
        unsigned char digest[32];
        x70_ota_hash_digest(expected_hash, digest);
        x70_ota_store_name(digest, name);
    }
    CHECK(put_in(server_files, name, wrong, sizeof wrong) == 0);
    entries[0].path = "/etc/ssl/cert.pem";
    copy_text(entries[0].hash, sizeof entries[0].hash, cert_hash);
    entries[0].size = sizeof certificate - 1;
    entries[1].path = "/boot/fujimod.bin";
    copy_text(entries[1].hash, sizeof entries[1].hash, expected_hash);
    entries[1].size = sizeof expected;
    set_release("0.3.0", entries, 2);
    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_FAILED);
    CHECK(x70_ota_update_progress.status == X70_OTA_CLIENT_ERROR_HASH);
    CHECK(!has_card_file(TEST_SYSTEM_FOLDER, "B.JSN"));
    CHECK(!has_card_file("FUJIMOD\\SYSTEM\\STORE", name));
    return 0;
}

static int test_cancel_and_restart(void)
{
    unsigned char large[8000];
    struct release_entry entries[2];
    char cert_hash[65], large_hash[65], name[X70_OTA_NAME_SIZE];
    unsigned int index;
    reset_all();
    for (index = 0; index < sizeof large; ++index)
        large[index] = (unsigned char) (255 - index);
    set_networks();
    CHECK(put_store_file(certificate, sizeof certificate - 1, cert_hash) == 0);
    set_manifest("A.JSN", 1, "0.1.0", "/etc/ssl/cert.pem", cert_hash);
    CHECK(server_put_file(large, sizeof large, large_hash, name) == 0);
    entries[0].path = "/etc/ssl/cert.pem";
    copy_text(entries[0].hash, sizeof entries[0].hash, cert_hash);
    entries[0].size = sizeof certificate - 1;
    entries[1].path = "/boot/fujimod.bin";
    copy_text(entries[1].hash, sizeof entries[1].hash, large_hash);
    entries[1].size = sizeof large;
    set_release("0.3.0", entries, 2);
    copy_text(cancel_name, sizeof cancel_name, name);
    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_CANCELED);
    CHECK(x70_ota_update_progress.status == X70_OTA_CLIENT_CANCELED);
    CHECK(!has_card_file(TEST_SYSTEM_FOLDER, "B.JSN"));
    cancel_name[0] = 0;
    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_UPDATED);
    CHECK(has_card_file("FUJIMOD\\SYSTEM\\STORE", name));
    return 0;
}

static int test_missing_bundle(void)
{
    char cert_hash[65];
    unsigned char digest[32];
    char name[X70_OTA_NAME_SIZE];
    reset_all();
    set_networks();
    CHECK(put_store_file(certificate, sizeof certificate - 1, cert_hash) == 0);
    set_manifest("A.JSN", 1, "0.1.0", "/etc/ssl/cert.pem", cert_hash);
    x70_ota_hash_digest(cert_hash, digest);
    x70_ota_store_name(digest, name);
    delete_one(card_files, "FUJIMOD\\SYSTEM\\STORE", name);
    set_release("0.2.0", 0, 0);
    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_FAILED);
    CHECK(x70_ota_update_progress.status == X70_OTA_UPDATE_ERROR_STORAGE);
    CHECK(https_create_count == 0);
    return 0;
}

static int test_missing_networks(void)
{
    reset_all();
    set_release("0.2.0", 0, 0);
    CHECK(start_and_run() == 0);
    CHECK(x70_ota_update_progress.state == X70_OTA_UPDATE_FAILED);
    CHECK(x70_ota_update_progress.status == X70_OTA_UPDATE_ERROR_NETWORKS);
    CHECK(wifi_start_calls == 0);
    CHECK(power_hold_calls == 1 && power_release_calls == 1);
    return 0;
}

/* Last scenario: the sticky abandon failure lasts for the rest of the
 * process, as it would for the rest of a boot.  A read that never completes
 * is abandoned; its DMA block must not be freed, the open must fail, and
 * later operations must be refused without starting a job or reusing the
 * caller buffer they were handed. */
static int test_abandoned_read_parks_buffers(void)
{
    static const unsigned char payload[] = "ABANDONED-JOB-PAYLOAD";
    struct x70_ota_store *store = x70_ota_update_store();
    void *file = 0;
    char caller[64];
    unsigned int starts, live_before;
    reset_all();
    CHECK(put_one(card_files, "FUJIMOD", "ABANDON.TXT", payload,
                  sizeof payload - 1) == 0);
    live_before = (unsigned int) alloc_live;
    stall_reads = 1;
    CHECK(store->files->open(store->files->context, "FUJIMOD\\ABANDON.TXT",
                             X70_OTA_OPEN_READ, &file) == X70_OTA_ERROR_IO);
    CHECK(cardio_abandons == 1);
    CHECK(stalled_buffer != 0);
    /* The abandoned job's block is leaked, not freed. */
    CHECK(alloc_live == (int) live_before + 1);
    stall_reads = 0;
    starts = cardio_starts;
    CHECK(store->files->open(store->files->context, "FUJIMOD\\ABANDON.TXT",
                             X70_OTA_OPEN_READ, &file) == X70_OTA_ERROR_IO);
    CHECK(cardio_starts == starts);
    strcpy(caller, "PARKED");
    CHECK(x70_ota_update_read_file(0, "FUJIMOD\\ABANDON.TXT", caller,
                                   (int) sizeof caller) == -1);
    CHECK(cardio_starts == starts);
    CHECK(!strcmp(caller, "PARKED"));
    CHECK(alloc_live == (int) live_before + 1);
    return 0;
}

int main(void)
{
    static int (*const tests[])(void) = {
        test_first_install,
        test_up_to_date,
        test_folder_listing,
        test_resume,
        test_large_bundle_streams,
        test_large_blob_resumes_publication,
        test_corrupt_rejected,
        test_cancel_and_restart,
        test_missing_bundle,
        test_missing_networks,
        test_refused_maintenance_fails_read,
        test_neighbor_block_survives_reads
    };
    static const unsigned int lines[] = {64u, 32u};   /* X-Processor Pro, EXR II */
    unsigned int index, line;
    for (line = 0; line < sizeof lines / sizeof lines[0]; ++line) {
        cache_capabilities.line_bytes = lines[line];
        for (index = 0; index < sizeof tests / sizeof tests[0]; ++index) {
            int result = tests[index]();
            if (result) {
                fprintf(stderr, "scenario %u failed with %u-byte lines\n", index, lines[line]);
                return 1;
            }
        }
    }
    /* It refuses every later SD card operation, so nothing can run after it. */
    if (test_abandoned_read_parks_buffers()) {
        fprintf(stderr, "abandoned read scenario failed\n");
        return 1;
    }
    puts("ok");
    return 0;
}
