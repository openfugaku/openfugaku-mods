#define _DEFAULT_SOURCE 1
/* Host execution of lib/tls-roots over a table of files standing in for the
 * SD card store, and a bump allocator standing in for lib/lifetime. */
#include "fm_tls_roots.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%d: %s\n", __func__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

/* ---------------------------------------------------------------- files --- */

#define FILES 8

struct file {
    const char *path;
    const char *data;
    unsigned int length;
    unsigned int claimed;    /* what the backend reports; differs to fake a size */
};

static struct file files[FILES];
static int file_count;
static const char *unreadable;  /* the path whose reads fail; 0: none */
static int reads;

static struct file *file_find(const char *path)
{
    int index;
    for (index = 0; index < file_count; ++index)
        if (!strcmp(files[index].path, path)) return &files[index];
    return 0;
}

static void put(const char *path, const char *data, unsigned int length)
{
    struct file *entry;
    if (file_count == FILES) abort();
    entry = &files[file_count++];
    entry->path = path;
    entry->data = data;
    entry->length = length;
    entry->claimed = length;
}

struct cursor {
    struct file *file;
    unsigned int offset;
};

static int file_open(void *context, const char *path, int mode, void **file)
{
    static struct cursor cursor;
    (void) context;
    if (mode != X70_OTA_OPEN_READ) return X70_OTA_ERROR_IO;
    cursor.file = file_find(path);
    cursor.offset = 0;
    if (!cursor.file) return X70_OTA_ERROR_MISSING;
    *file = &cursor;
    return 0;
}

static int file_read(void *context, void *file, void *data, unsigned int length)
{
    struct cursor *cursor = file;
    unsigned int left;
    (void) context;
    if (!cursor || !cursor->file) return X70_OTA_ERROR_IO;
    ++reads;
    if (unreadable && !strcmp(cursor->file->path, unreadable)) return X70_OTA_ERROR_IO;
    left = cursor->file->length - cursor->offset;
    if (length > left) length = left;
    if (length) memcpy(data, cursor->file->data + cursor->offset, length);
    cursor->offset += length;
    return (int) length;
}

static int file_close(void *context, void *file)
{
    (void) context; (void) file;
    return 0;
}

static int file_other(void *context, const char *path)
{
    (void) context; (void) path;
    return X70_OTA_ERROR_IO;
}

static int file_list(void *context, const char *path, struct x70_ota_dirent *entries,
                     unsigned int capacity)
{
    (void) context; (void) path; (void) entries; (void) capacity;
    return 0;
}

static int file_size(void *context, const char *path, uint32_t *size)
{
    struct file *entry;
    (void) context;
    if (!path || !size) return X70_OTA_ERROR_IO;
    entry = file_find(path);
    if (!entry) return X70_OTA_ERROR_MISSING;
    *size = entry->claimed;
    return 0;
}

static const struct x70_ota_file_ops file_ops = {
    .context = 0,
    .open = file_open,
    .read = file_read,
    .write = 0,
    .sync = 0,
    .close = file_close,
    .rename = 0,
    .remove = file_other,
    .list = file_list,
    .size = file_size
};

/* ----------------------------------------------------------- allocation --- */

/* The host heap, counted: the address sanitizer reports a block that is
 * leaked, freed twice or used after its free. */
static int allocated;      /* blocks handed out */
static int freed;
static int most_live;      /* most blocks held at once */
static int fail_at;        /* the allocation, counted from 1, that fails; 0: none */

static int live(void) { return allocated - freed; }

void *x70_malloc(unsigned int bytes)
{
    void *block;
    if (fail_at && allocated + 1 == fail_at) {
        fail_at = -1;
        return 0;
    }
    if (fail_at < 0) return 0;
    block = malloc(bytes);
    if (!block) abort();
    ++allocated;
    if (live() > most_live) most_live = live();
    return block;
}

void x70_free(void *block)
{
    if (!block) return;
    ++freed;
    free(block);
}

/* ------------------------------------------------------------- fixtures --- */

#define FIRMWARE "X70-110"
#define MANIFEST_A "FUJIMOD/SYSTEM/" FIRMWARE "/A.JSN"
#define MANIFEST_B "FUJIMOD/SYSTEM/" FIRMWARE "/B.JSN"
#define BUNDLE_PATH "/etc/ssl/cert.pem"
#define HASH_OLD "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff"
#define HASH_NEW "ffeeddccbbaa99887766554433221100ffeeddccbbaa99887766554433221100"
#define HASH_OTHER "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define STORE_OLD "FUJIMOD/SYSTEM/STORE/00112233.445"
#define STORE_NEW "FUJIMOD/SYSTEM/STORE/FFEEDDCC.BBA"

static const char older_bundle[] = "older release bundle\n";
static const char newer_bundle[] =
    "-----BEGIN CERTIFICATE-----\nnewer release bundle\n-----END CERTIFICATE-----\n";

static char manifest_text[FILES][512];
static int manifest_used;

static void reset(void)
{
    file_count = 0;
    manifest_used = 0;
    allocated = 0;
    freed = 0;
    most_live = 0;
    fail_at = 0;
    unreadable = 0;
    reads = 0;
}

static struct x70_ota_store store(void)
{
    struct x70_ota_store value;
    memset(&value, 0, sizeof value);
    value.files = &file_ops;
    value.sha256 = 0;
    value.base = "";
    value.firmware = FIRMWARE;
    return value;
}

static void put_manifest(const char *path, int gen, const char *entry, const char *hash)
{
    char *text;
    if (manifest_used == FILES) abort();
    text = manifest_text[manifest_used++];
    snprintf(text, 512, "{\"gen\":%d,\"version\":\"0.1\",\"fs\":{\"%s\":\"%s\"}}",
             gen, entry, hash);
    put(path, text, (unsigned int) strlen(text));
}

/* -------------------------------------------------------------- checks --- */

/* The newer manifest names the bundle, and it reads back byte for byte. */
static void reads_the_active_release_bundle(void)
{
    char *pem = 0;
    unsigned int size = 0;
    struct x70_ota_store value;
    reset();
    put_manifest(MANIFEST_A, 1, BUNDLE_PATH, HASH_OLD);
    put_manifest(MANIFEST_B, 2, BUNDLE_PATH, HASH_NEW);
    put(STORE_OLD, older_bundle, sizeof older_bundle - 1);
    put(STORE_NEW, newer_bundle, sizeof newer_bundle - 1);
    value = store();
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, &size) == 0);
    CHECK(size == sizeof newer_bundle - 1);
    CHECK(pem && !memcmp(pem, newer_bundle, size));
    CHECK(pem && pem[size] == 0);
    /* The manifests were freed before the bundle was allocated. */
    CHECK(allocated == 2 && freed == 1 && most_live == 1);
    FM_TlsRoots__free(pem);
    CHECK(live() == 0);
}

/* Only the older manifest exists, so it is the active release. */
static void reads_the_only_manifest(void)
{
    char *pem = 0;
    unsigned int size = 0;
    struct x70_ota_store value;
    reset();
    put_manifest(MANIFEST_A, 7, BUNDLE_PATH, HASH_OLD);
    put(STORE_OLD, older_bundle, sizeof older_bundle - 1);
    value = store();
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, &size) == 0);
    CHECK(size == sizeof older_bundle - 1);
    CHECK(pem && !memcmp(pem, older_bundle, size));
    CHECK(live() == 1 && most_live == 1);
    FM_TlsRoots__free(pem);
    CHECK(live() == 0);
}

/* A torn newer manifest leaves the older release active. */
static void ignores_a_torn_manifest(void)
{
    static const char torn[] = "{\"gen\":";
    char *pem = 0;
    unsigned int size = 0;
    struct x70_ota_store value;
    reset();
    put_manifest(MANIFEST_A, 7, BUNDLE_PATH, HASH_OLD);
    put(MANIFEST_B, torn, sizeof torn - 1);
    put(STORE_OLD, older_bundle, sizeof older_bundle - 1);
    value = store();
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, &size) == 0);
    CHECK(pem && !memcmp(pem, older_bundle, size));
    CHECK(live() == 1 && most_live == 1);
    FM_TlsRoots__free(pem);
    CHECK(live() == 0);
}

/* The active release does not pin a bundle. */
static void refuses_a_path_the_active_release_lacks(void)
{
    char *pem = 0;
    unsigned int size = 0;
    struct x70_ota_store value;
    reset();
    put_manifest(MANIFEST_A, 1, BUNDLE_PATH, HASH_OLD);
    put_manifest(MANIFEST_B, 2, "/etc/ssl/other.pem", HASH_OTHER);
    put(STORE_OLD, older_bundle, sizeof older_bundle - 1);
    value = store();
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, &size) == X70_OTA_ERROR_MISSING);
    CHECK(pem == 0);
    CHECK(allocated == 1 && live() == 0);
}

/* No release has ever committed here. */
static void refuses_without_a_manifest(void)
{
    char *pem = 0;
    unsigned int size = 0;
    struct x70_ota_store value;
    reset();
    value = store();
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, &size) == X70_OTA_ERROR_STATE);
    CHECK(pem == 0);
    CHECK(allocated == 1 && live() == 0);
}

/* The manifest names a file the store no longer holds. */
static void refuses_a_swept_file(void)
{
    char *pem = 0;
    unsigned int size = 0;
    struct x70_ota_store value;
    reset();
    put_manifest(MANIFEST_A, 3, BUNDLE_PATH, HASH_OLD);
    value = store();
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, &size) == X70_OTA_ERROR_INCOMPLETE);
    CHECK(pem == 0);
    CHECK(allocated == 1 && live() == 0);
}

/* A file shorter than its manifest entry is not a trust bundle. */
static void refuses_a_short_file(void)
{
    char *pem = 0;
    unsigned int size = 0;
    struct x70_ota_store value;
    reset();
    put_manifest(MANIFEST_A, 3, BUNDLE_PATH, HASH_OLD);
    put(STORE_OLD, older_bundle, 4);
    file_find(STORE_OLD)->claimed = sizeof older_bundle - 1;
    value = store();
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, &size) == X70_OTA_ERROR_SIZE);
    CHECK(pem == 0);
    CHECK(allocated == 2 && live() == 0 && most_live == 1);
}

/* A size the reader's int capacity cannot hold is refused before allocating. */
static void refuses_an_oversized_file(void)
{
    char *pem = 0;
    unsigned int size = 0;
    struct x70_ota_store value;
    reset();
    put_manifest(MANIFEST_A, 3, BUNDLE_PATH, HASH_OLD);
    put(STORE_OLD, older_bundle, sizeof older_bundle - 1);
    file_find(STORE_OLD)->claimed = 0x80000000u;
    value = store();
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, &size) == X70_OTA_ERROR_SIZE);
    CHECK(pem == 0);
    CHECK(allocated == 1 && live() == 0);
}

/* No room for the manifests: nothing is read and nothing is held. */
static void refuses_without_heap_for_the_manifests(void)
{
    char *pem = 0;
    unsigned int size = 0;
    struct x70_ota_store value;
    reset();
    put_manifest(MANIFEST_A, 3, BUNDLE_PATH, HASH_OLD);
    put(STORE_OLD, older_bundle, sizeof older_bundle - 1);
    value = store();
    fail_at = 1;
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, &size) == X70_OTA_ERROR_SPACE);
    CHECK(pem == 0);
    CHECK(allocated == 0 && reads == 0);
}

/* No room for the bundle: the manifests are already gone. */
static void refuses_without_heap_for_the_bundle(void)
{
    char *pem = 0;
    unsigned int size = 0;
    struct x70_ota_store value;
    reset();
    put_manifest(MANIFEST_A, 3, BUNDLE_PATH, HASH_OLD);
    put(STORE_OLD, older_bundle, sizeof older_bundle - 1);
    value = store();
    fail_at = 2;
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, &size) == X70_OTA_ERROR_SPACE);
    CHECK(pem == 0);
    CHECK(allocated == 1 && live() == 0);
}

/* A manifest that cannot be read ends the call with nothing held, whichever slot it is. */
static void refuses_an_unreadable_manifest(void)
{
    static const char *const manifests[] = { MANIFEST_A, MANIFEST_B };
    int slot;
    for (slot = 0; slot < 2; ++slot) {
        char *pem = 0;
        unsigned int size = 0;
        struct x70_ota_store value;
        reset();
        put_manifest(MANIFEST_A, 3, BUNDLE_PATH, HASH_OLD);
        put_manifest(MANIFEST_B, 4, BUNDLE_PATH, HASH_NEW);
        put(STORE_NEW, newer_bundle, sizeof newer_bundle - 1);
        value = store();
        unreadable = manifests[slot];
        CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, &size) == X70_OTA_ERROR_IO);
        CHECK(pem == 0);
        CHECK(allocated == 1 && live() == 0);
    }
}

/* The bundle's own read failing frees the bundle. */
static void refuses_an_unreadable_bundle(void)
{
    char *pem = 0;
    unsigned int size = 0;
    struct x70_ota_store value;
    reset();
    put_manifest(MANIFEST_A, 3, BUNDLE_PATH, HASH_OLD);
    put(STORE_OLD, older_bundle, sizeof older_bundle - 1);
    value = store();
    unreadable = STORE_OLD;
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, &size) == X70_OTA_ERROR_IO);
    CHECK(pem == 0);
    CHECK(allocated == 2 && live() == 0 && most_live == 1);
}

/* A caller with no store or no output pointers learns nothing. */
static void refuses_a_bad_call(void)
{
    char *pem = 0;
    unsigned int size = 0;
    struct x70_ota_store value;
    reset();
    value = store();
    CHECK(FM_TlsRoots__read(0, BUNDLE_PATH, &pem, &size) == X70_OTA_ERROR_IO);
    CHECK(FM_TlsRoots__read(&value, 0, &pem, &size) == X70_OTA_ERROR_IO);
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, 0, &size) == X70_OTA_ERROR_IO);
    CHECK(FM_TlsRoots__read(&value, BUNDLE_PATH, &pem, 0) == X70_OTA_ERROR_IO);
    CHECK(allocated == 0);
}

int main(void)
{
    reads_the_active_release_bundle();
    reads_the_only_manifest();
    ignores_a_torn_manifest();
    refuses_a_path_the_active_release_lacks();
    refuses_without_a_manifest();
    refuses_a_swept_file();
    refuses_a_short_file();
    refuses_an_oversized_file();
    refuses_without_heap_for_the_manifests();
    refuses_without_heap_for_the_bundle();
    refuses_an_unreadable_manifest();
    refuses_an_unreadable_bundle();
    refuses_a_bad_call();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("PASS tls-roots\n");
    return 0;
}
