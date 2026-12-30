#define _DEFAULT_SOURCE 1
/* Host execution of lib/ota-store over the host file system and SHA-256. */
#include "x70_ota_store.h"
#include "x70_ota_running_store.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%d: %s\n", __func__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

struct host {
    char root[PATH_MAX];
    int fail_sync;
};

static struct host host;

static void path_of(const char *path, char *out, size_t size)
{
    size_t root_length = strlen(host.root);
    size_t path_length = strlen(path);
    if (path[0] == '/') {
        if (path_length + 1 > size) abort();
        memcpy(out, path, path_length + 1);
        return;
    }
    if (root_length + path_length + 1 > size) abort();
    memcpy(out, host.root, root_length);
    memcpy(out + root_length, path, path_length + 1);
}

static void ensure_parents(const char *full)
{
    char copy[PATH_MAX];
    size_t index;
    if (strlen(full) + 1 > sizeof copy) abort();
    strcpy(copy, full);
    for (index = 1; copy[index]; ++index) {
        if (copy[index] != '/') continue;
        copy[index] = 0;
        (void)mkdir(copy, 0777);
        copy[index] = '/';
    }
}

static void make_dir(const char *path)
{
    char full[PATH_MAX];
    path_of(path, full, sizeof full);
    ensure_parents(full);
    (void)mkdir(full, 0777);
}

static void put_file(const char *path, const void *data, size_t length)
{
    char full[PATH_MAX];
    const char *cursor = data;
    int fd;
    path_of(path, full, sizeof full);
    ensure_parents(full);
    fd = open(full, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        perror(full);
        exit(2);
    }
    while (length) {
        ssize_t count = write(fd, cursor, length);
        if (count <= 0) {
            perror(full);
            exit(2);
        }
        cursor += count;
        length -= (size_t)count;
    }
    close(fd);
}

static void put_text(const char *path, const char *text)
{
    put_file(path, text, strlen(text));
}

static int exists(const char *path)
{
    char full[PATH_MAX];
    struct stat status;
    path_of(path, full, sizeof full);
    return stat(full, &status) == 0;
}

static int read_text(const char *path, char *out, size_t capacity)
{
    char full[PATH_MAX];
    int fd;
    ssize_t count;
    path_of(path, full, sizeof full);
    fd = open(full, O_RDONLY);
    if (fd < 0) return -1;
    count = read(fd, out, capacity - 1);
    close(fd);
    if (count < 0) return -1;
    out[count] = 0;
    return (int)count;
}

struct host_file {
    int fd;
};

static int host_open(void *context, const char *path, int mode, void **file)
{
    struct host *host_context = context;
    struct host_file *handle;
    char full[PATH_MAX];
    int flags, fd;
    (void)host_context;
    path_of(path, full, sizeof full);
    if (mode == X70_OTA_OPEN_READ)
        flags = O_RDONLY;
    else if (mode == X70_OTA_OPEN_WRITE)
        flags = O_WRONLY | O_CREAT | O_TRUNC;
    else if (mode == X70_OTA_OPEN_APPEND)
        flags = O_WRONLY | O_CREAT | O_APPEND;
    else
        return X70_OTA_ERROR_IO;
    if (mode != X70_OTA_OPEN_READ) ensure_parents(full);
    fd = open(full, flags, 0666);
    if (fd < 0) return errno == ENOENT ? X70_OTA_ERROR_MISSING : X70_OTA_ERROR_IO;
    handle = malloc(sizeof *handle);
    if (!handle) {
        close(fd);
        return X70_OTA_ERROR_IO;
    }
    handle->fd = fd;
    *file = handle;
    return 0;
}

static int host_read(void *context, void *file, void *data, unsigned int length)
{
    struct host_file *handle = file;
    ssize_t count;
    (void)context;
    count = read(handle->fd, data, length);
    return count < 0 ? X70_OTA_ERROR_IO : (int)count;
}

static int host_write(void *context, void *file, const void *data, unsigned int length)
{
    struct host_file *handle = file;
    const char *cursor = data;
    (void)context;
    while (length) {
        ssize_t count = write(handle->fd, cursor, length);
        if (count <= 0) return X70_OTA_ERROR_IO;
        cursor += count;
        length -= (unsigned int)count;
    }
    return 0;
}

static int host_sync(void *context, void *file)
{
    struct host *host_context = context;
    struct host_file *handle = file;
    if (host_context->fail_sync) return X70_OTA_ERROR_IO;
    return fsync(handle->fd) == 0 ? 0 : X70_OTA_ERROR_IO;
}

static int host_close(void *context, void *file)
{
    struct host_file *handle = file;
    int result;
    (void)context;
    result = close(handle->fd);
    free(handle);
    return result == 0 ? 0 : X70_OTA_ERROR_IO;
}

static int host_rename(void *context, const char *from, const char *to)
{
    char from_path[PATH_MAX], to_path[PATH_MAX];
    (void)context;
    path_of(from, from_path, sizeof from_path);
    path_of(to, to_path, sizeof to_path);
    if (rename(from_path, to_path) == 0) return 0;
    return errno == ENOENT ? X70_OTA_ERROR_MISSING : X70_OTA_ERROR_IO;
}

static int host_remove(void *context, const char *path)
{
    char full[PATH_MAX];
    (void)context;
    path_of(path, full, sizeof full);
    if (unlink(full) == 0) return 0;
    return errno == ENOENT ? X70_OTA_ERROR_MISSING : X70_OTA_ERROR_IO;
}

static int host_size(void *context, const char *path, uint32_t *size)
{
    char full[PATH_MAX];
    struct stat status;
    (void)context;
    path_of(path, full, sizeof full);
    if (stat(full, &status) != 0) return errno == ENOENT ? X70_OTA_ERROR_MISSING : X70_OTA_ERROR_IO;
    if (!S_ISREG(status.st_mode) || status.st_size < 0
            || (uint64_t)status.st_size > UINT32_MAX)
        return X70_OTA_ERROR_IO;
    *size = (uint32_t)status.st_size;
    return 0;
}

static int host_list(void *context, const char *path, struct x70_ota_dirent *entries,
                     unsigned int capacity)
{
    struct host *host_context = context;
    char full[PATH_MAX];
    DIR *directory;
    struct dirent *entry;
    int total = 0;
    path_of(path, full, sizeof full);
    directory = opendir(full);
    if (!directory) return errno == ENOENT ? X70_OTA_ERROR_MISSING : X70_OTA_ERROR_IO;
    while ((entry = readdir(directory))) {
        int is_directory;
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        if (strlen(entry->d_name) >= X70_OTA_DIRENT_NAME) continue;
        is_directory = entry->d_type == DT_DIR;
        if (entry->d_type == DT_UNKNOWN) {
            char child[PATH_MAX];
            struct stat status;
            path_of(path, child, sizeof child);
            strcat(child, "/");
            strcat(child, entry->d_name);
            if (stat(child, &status) == 0) is_directory = S_ISDIR(status.st_mode);
        }
        if ((unsigned int)total < capacity) {
            strcpy(entries[total].name, entry->d_name);
            entries[total].directory = (unsigned char)is_directory;
        }
        ++total;
    }
    closedir(directory);
    (void)host_context;
    return total;
}

static const struct x70_ota_file_ops file_ops = {
    .context = &host,
    .open = host_open,
    .read = host_read,
    .write = host_write,
    .sync = host_sync,
    .close = host_close,
    .rename = host_rename,
    .remove = host_remove,
    .list = host_list,
    .size = host_size,
};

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
        words[index] = (uint32_t)block[index * 4] << 24
            | (uint32_t)block[index * 4 + 1] << 16
            | (uint32_t)block[index * 4 + 2] << 8
            | (uint32_t)block[index * 4 + 3];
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
        uint32_t s1 = rotate_right(e, 6) ^ rotate_right(e, 11) ^ rotate_right(e, 25);
        uint32_t choose = (e & f) ^ (~e & g);
        uint32_t first = h + s1 + choose + constants[index] + words[index];
        uint32_t s0 = rotate_right(a, 2) ^ rotate_right(a, 13) ^ rotate_right(a, 22);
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
        sha->block[56 + index] = (unsigned char)(bits >> (56 - index * 8));
    sha256_block(sha, sha->block);
    for (index = 0; index < 32; ++index)
        digest[index] = (unsigned char)(sha->state[index / 4] >> (24 - (index % 4) * 8));
    return 0;
}

static struct sha256 sha_context;

static const struct x70_ota_sha256 sha_ops = {
    &sha_context,
    sha256_init,
    sha256_update,
    sha256_finish
};

static struct x70_ota_store store;

static void digest_text(const char *text, unsigned char digest[32])
{
    struct sha256 local;
    sha256_init(&local);
    sha256_update(&local, text, (unsigned int)strlen(text));
    sha256_finish(&local, digest);
}

static void hex_digest(const unsigned char digest[32], char hash[65])
{
    static const char digits[] = "0123456789abcdef";
    int index;
    for (index = 0; index < 32; ++index) {
        hash[index * 2] = digits[digest[index] >> 4];
        hash[index * 2 + 1] = digits[digest[index] & 15];
    }
    hash[64] = 0;
}

static void digest_hash(const char *text, char hash[65])
{
    unsigned char digest[32];
    digest_text(text, digest);
    hex_digest(digest, hash);
}

static void store_path_for(const char *hash, char *path, size_t size)
{
    char name[X70_OTA_NAME_SIZE];
    if (x70_ota_hash_store_name(hash, name)) abort();
    snprintf(path, size, "FUJIMOD/SYSTEM/STORE/%s", name);
}

static void put_store(const char *hash, const void *data, size_t length)
{
    char path[X70_OTA_PATH_SIZE];
    store_path_for(hash, path, sizeof path);
    put_file(path, data, length);
}

static void put_partial(const char *hash, const void *data, size_t length)
{
    char path[X70_OTA_PATH_SIZE], name[X70_OTA_NAME_SIZE];
    size_t path_length;
    store_path_for(hash, path, sizeof path);
    path_length = strlen(path);
    memcpy(name, path + path_length - 12, 13);
    name[11] = '~';
    memcpy(path + path_length - 12, name, 12);
    put_file(path, data, length);
}

static void manifest_path(const char *firmware, int slot, char *path, size_t size)
{
    snprintf(path, size, "FUJIMOD/SYSTEM/%s/%c.JSN", firmware, slot == 0 ? 'A' : 'B');
}

static void put_manifest(const char *firmware, int slot, int gen, const char *entry,
                         const char *hash)
{
    char path[X70_OTA_PATH_SIZE], text[512];
    manifest_path(firmware, slot, path, sizeof path);
    snprintf(text, sizeof text, "{\"gen\":%d,\"version\":\"0.1\",\"fs\":{\"%s\":\"%s\"}}",
             gen, entry, hash);
    put_text(path, text);
}

static void put_manifest_two(const char *firmware, int slot, int gen, const char *entry1,
                             const char *hash1, const char *entry2, const char *hash2)
{
    char path[X70_OTA_PATH_SIZE], text[768];
    manifest_path(firmware, slot, path, sizeof path);
    snprintf(text, sizeof text,
             "{\"gen\":%d,\"version\":\"0.1\",\"fs\":{\"%s\":\"%s\",\"%s\":\"%s\"}}",
             gen, entry1, hash1, entry2, hash2);
    put_text(path, text);
}

static void default_store(void)
{
    store.files = &file_ops;
    store.sha256 = &sha_ops;
    store.base = host.root;
    store.firmware = "X70-110";
}

static void read_text_checked(const char *path, char *out, size_t capacity,
                              const char *expected)
{
    CHECK(read_text(path, out, capacity) >= 0);
    CHECK(!strcmp(out, expected));
}

static void scenario_names(void)
{
    unsigned char digest[32], parsed[32];
    char name[X70_OTA_NAME_SIZE], hash[65];
    digest_text("", digest);
    x70_ota_store_name(digest, name);
    CHECK(!strcmp(name, "E3B0C442.98F"));
    digest_text("abc", digest);
    x70_ota_store_name(digest, name);
    CHECK(!strcmp(name, "BA7816BF.8F0"));
    CHECK(x70_ota_hash_store_name("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", name) == 0);
    CHECK(!strcmp(name, "E3B0C442.98F"));
    CHECK(x70_ota_hash_valid("E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855"));
    CHECK(!x70_ota_hash_valid("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b85"));
    CHECK(!x70_ota_hash_valid("z3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    CHECK(x70_ota_store_name_valid("E3B0C442.98F"));
    CHECK(!x70_ota_store_name_valid("E3B0C442.98"));
    CHECK(x70_ota_partial_name_valid("E3B0C442.98~"));
    CHECK(!x70_ota_partial_name_valid("E3B0C442.98F"));
    CHECK(x70_ota_hash_digest("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", parsed) == 0);
    digest_text("", digest);
    CHECK(!memcmp(digest, parsed, sizeof digest));
    hex_digest(digest, hash);
    CHECK(!strcmp(hash, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    CHECK(x70_ota_temporary_name("A.JSN", name, sizeof name) == 0);
    CHECK(!strcmp(name, "A.JS~"));
}

/* Stock file system services read 8.3 names only. */
static void scenario_firmware_folder(void)
{
    struct x70_ota_manifest a;
    char folder[FM_OTA_FOLDER_SIZE], h1[65];
    CHECK(FM_OTA_firmwareFolder("X70-110", folder) == 0 && !strcmp(folder, "X70-110"));
    CHECK(FM_OTA_firmwareFolder("XE2S-111", folder) == 0 && !strcmp(folder, "XE2S-111"));
    CHECK(FM_OTA_firmwareFolder("XH2S-730", folder) == 0 && !strcmp(folder, "XH2S-730"));
    CHECK(FM_OTA_firmwareFolder("X100T-111", folder) == 0 && !strcmp(folder, "X100T111"));
    CHECK(FM_OTA_firmwareFolder("X100S-121", folder) == 0 && !strcmp(folder, "X100S121"));
    CHECK(FM_OTA_firmwareFolder("X100VI-131", folder) == 0 && !strcmp(folder, "X100VI"));
    CHECK(FM_OTA_firmwareFolder("GFX100RF-113", folder) == 0 && !strcmp(folder, "GFX100RF"));
    CHECK(FM_OTA_firmwareFolder("MODEL1234-131", folder) == X70_OTA_ERROR_NAME && !folder[0]);
    CHECK(FM_OTA_firmwareFolder("X100VI-13A", folder) == X70_OTA_ERROR_NAME && !folder[0]);
    CHECK(FM_OTA_firmwareFolder("X100VI.131", folder) == X70_OTA_ERROR_NAME && !folder[0]);
    CHECK(FM_OTA_firmwareFolder("X1.10", folder) == X70_OTA_ERROR_NAME);
    CHECK(FM_OTA_firmwareFolder("---------", folder) == X70_OTA_ERROR_NAME);
    CHECK(FM_OTA_firmwareFolder("X70/110", folder) == X70_OTA_ERROR_NAME);
    CHECK(FM_OTA_firmwareFolder("", folder) == X70_OTA_ERROR_NAME);
    digest_hash("one", h1);
    store.firmware = "X100T-111";
    put_manifest("X100T111", 0, 4, "/a", h1);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1 && a.gen == 4);
    store.firmware = "X100VI-131";
    put_manifest("X100VI", 0, 5, "/a", h1);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == X70_OTA_ERROR_FORMAT && !a.parsed);
    struct x70_ota_manifest b;
    char text[X70_OTA_MANIFEST_SIZE];
    int gen, slot;
    struct x70_ota_file_entry file = {.path = "/a", .hash = h1};
    CHECK(x70_ota_manifest_commit(&store, &a, &b, "0.4.0", 0, 0, &file, 1,
                                  text, sizeof text, &gen, &slot) == 1);
    CHECK(x70_ota_manifest_read(&store, slot, &a) == 1);
    CHECK(!strcmp(a.document.firmware, "X100VI-131"));
    store.firmware = "X100VI-132";
    CHECK(x70_ota_manifest_read(&store, slot, &a) == X70_OTA_ERROR_FORMAT && !a.parsed);
    put_text("FUJIMOD/SYSTEM/X100VI/B.JSN",
             "{\"gen\":99,\"firmware\":\"X100VI-132\",\"fs\":{}}");
    store.firmware = "X100VI-131";
    struct x70_ota_state_workspace workspace;
    struct x70_ota_boot_plan plan;
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, "FM_XP5.BIN", 0, 0, 0, &plan) == 0);
    CHECK(plan.gen == gen && plan.slot == slot && !b.parsed);
    store.firmware = "X100VI-13A";
    CHECK(x70_ota_manifest_read(&store, 0, &a) == X70_OTA_ERROR_NAME);
}

static void scenario_xh2s_identity(void)
{
    struct x70_ota_manifest a, b;
    struct x70_ota_state_workspace workspace;
    struct x70_ota_boot_plan plan;
    char expected[65], foreign[65], got[65], path[X70_OTA_PATH_SIZE], text[1024], data[64];
    const char *wrong[] = {"XH2S-731", "XH2-533"};
    store.firmware = "XH2S-730";
    digest_hash("right payload", expected);
    digest_hash("foreign payload", foreign);
    put_store(expected, "right payload", strlen("right payload"));
    put_store(foreign, "foreign payload", strlen("foreign payload"));
    put_manifest("XH2S-730", 0, 7, "/boot/fujimod.bin", expected);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1 && a.parsed && !a.document.firmware[0]);
    for (unsigned i = 0; i < sizeof wrong / sizeof wrong[0]; ++i) {
        snprintf(text, sizeof text, "{\"gen\":99,\"firmware\":\"%s\",\"fs\":{\"/boot/fujimod.bin\":\"%s\"}}", wrong[i], foreign);
        put_text("FUJIMOD/SYSTEM/XH2S-730/B.JSN", text);
        CHECK(x70_ota_manifest_read(&store, 1, &b) == X70_OTA_ERROR_FORMAT && !b.parsed);
        CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, 0, &plan) == 0);
        CHECK(plan.gen == 7 && plan.slot == 0 && !b.parsed);
        CHECK(x70_ota_manifest_hash(&a, "/boot/fujimod.bin", got) == 1 && !strcmp(got, expected));
        store_path_for(got, path, sizeof path);
        read_text_checked(path, data, sizeof data, "right payload");
    }
    put_text("FUJIMOD/SYSTEM/XH2S-730/A.JSN", text);
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, 0, &plan) == 0);
    CHECK(plan.gen == -1 && plan.slot == -1 && !a.parsed && !b.parsed);
    put_manifest("XH2S-730", 0, 7, "/boot/fujimod.bin", expected);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1 && a.parsed && !a.document.firmware[0]);
    store.firmware = "";
    CHECK(x70_ota_manifest_read(&store, 0, &a) == X70_OTA_ERROR_NAME);
    store.firmware = 0;
    CHECK(x70_ota_manifest_read(&store, 0, &a) == X70_OTA_ERROR_NAME);
}

static void scenario_choice(void)
{
    struct x70_ota_manifest a, b;
    const struct x70_ota_manifest *selected;
    char h1[65], h2[65];
    digest_hash("one", h1);
    digest_hash("two", h2);
    put_manifest("X70-110", 0, 7, "/a", h1);
    put_manifest("X70-110", 1, 8, "/b", h2);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1);
    CHECK(x70_ota_manifest_read(&store, 1, &b) == 1);
    CHECK(x70_ota_manifest_select(&a, &b, &selected) == 1 && selected == &b);
    put_manifest("X70-110", 0, 8, "/a", h1);
    put_manifest("X70-110", 1, 7, "/b", h2);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1);
    CHECK(x70_ota_manifest_read(&store, 1, &b) == 1);
    CHECK(x70_ota_manifest_select(&a, &b, &selected) == 1 && selected == &a);
    put_text("FUJIMOD/SYSTEM/X70-110/A.JSN", "{");
    put_manifest("X70-110", 1, 3, "/b", h2);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == X70_OTA_ERROR_FORMAT);
    CHECK(x70_ota_manifest_read(&store, 1, &b) == 1);
    CHECK(x70_ota_manifest_select(&a, &b, &selected) == 1 && selected == &b);
    put_text("FUJIMOD/SYSTEM/X70-110/B.JSN", "{");
    CHECK(x70_ota_manifest_read(&store, 1, &b) == X70_OTA_ERROR_FORMAT);
    CHECK(x70_ota_manifest_select(&a, &b, &selected) == 0 && selected == 0);
    put_manifest("X70-110", 0, 5, "/a", h1);
    put_manifest("X70-110", 1, 5, "/b", h2);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1);
    CHECK(x70_ota_manifest_read(&store, 1, &b) == 1);
    CHECK(x70_ota_manifest_select(&a, &b, &selected) == 1 && selected == &a);
}

static void scenario_manifest_recovery(void)
{
    struct x70_ota_manifest a;
    char h1[65];
    digest_hash("one", h1);
    put_manifest("X70-110", 0, 4, "/a", h1);
    put_text("FUJIMOD/SYSTEM/X70-110/A.JS~", "{\"gen\":5,\"fs\":{\"/a\":\"");
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1 && a.gen == 4);
    CHECK(!exists("FUJIMOD/SYSTEM/X70-110/A.JS~"));
    (void)host_remove(&host, "FUJIMOD/SYSTEM/X70-110/A.JSN");
    put_text("FUJIMOD/SYSTEM/X70-110/A.JS~", "{\"gen\":6,\"fs\":{}}");
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1 && a.gen == 6);
    CHECK(exists("FUJIMOD/SYSTEM/X70-110/A.JSN"));
    CHECK(!exists("FUJIMOD/SYSTEM/X70-110/A.JS~"));
}

static void scenario_commit_layout(void)
{
    struct x70_ota_manifest a, b;
    struct x70_ota_file_entry files[2];
    char h1[65], h2[65], text[4096], hash[65], path[X70_OTA_PATH_SIZE], name[13];
    int gen = -1, slot = -1;
    digest_hash("one", h1);
    digest_hash("two", h2);
    put_manifest("X70-110", 0, 7, "/old", h1);
    put_manifest("X70-110", 1, 8, "/old", h2);
    files[0].path = "/etc/ssl/cert.pem";
    files[0].hash = h1;
    files[1].path = "/firmware.patch";
    files[1].hash = h2;
    CHECK(x70_ota_manifest_commit(&store, &a, &b, "0.4.0", "2026-11-10",
                                  "abcdef0123456789", files, 2, text,
                                  sizeof text, &gen, &slot) == 1);
    CHECK(gen == 9 && slot == 0);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1 && a.gen == 9);
    CHECK(!strcmp(a.document.date, "2026-11-10"));
    CHECK(!strcmp(a.document.commit, "abcdef0123456789"));
    CHECK(x70_ota_manifest_read(&store, 1, &b) == 1 && b.gen == 8);
    CHECK(x70_ota_manifest_hash(&a, "/etc/ssl/cert.pem", hash) == 1 && !strcmp(hash, h1));
    CHECK(x70_ota_manifest_hash(&a, "/firmware.patch", hash) == 1 && !strcmp(hash, h2));
    CHECK(strstr(a.text, "\"version\": \"0.4.0\"") != 0);
    CHECK(strstr(a.text, "\"date\": \"2026-11-10\"") != 0);
    CHECK(strstr(a.text, "\"commit\": \"abcdef0123456789\"") != 0);
    CHECK(x70_ota_hash_store_name(h1, name) == 0);
    CHECK(x70_ota_store_path(&store, h1, path, sizeof path) == 0);
    CHECK(!strcmp(path + strlen(path) - 12, name));
}

static void scenario_commit_missing(void)
{
    struct x70_ota_manifest a, b;
    char text[4096];
    int gen = -1, slot = -1;
    CHECK(x70_ota_manifest_commit(&store, &a, &b, "0.1.0", 0, 0, 0, 0, text,
                                  sizeof text, &gen, &slot) == 1);
    CHECK(gen == 0 && slot == 0);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1 && a.gen == 0);
    CHECK(x70_ota_manifest_read(&store, 1, &b) == X70_OTA_ERROR_MISSING);
}

static void scenario_commit_torn(void)
{
    struct x70_ota_manifest a, b;
    char h2[65], text[4096];
    int gen = -1, slot = -1;
    digest_hash("two", h2);
    put_text("FUJIMOD/SYSTEM/X70-110/A.JSN", "{");
    put_manifest("X70-110", 1, 8, "/b", h2);
    CHECK(x70_ota_manifest_commit(&store, &a, &b, 0, 0, 0, 0, 0, text, sizeof text,
                                  &gen, &slot) == 1);
    CHECK(gen == 9 && slot == 0);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1 && a.gen == 9);
}

static void scenario_commit_tie(void)
{
    struct x70_ota_manifest a, b;
    char h1[65], text[4096];
    int gen = -1, slot = -1;
    digest_hash("one", h1);
    put_manifest("X70-110", 0, 5, "/a", h1);
    put_manifest("X70-110", 1, 5, "/b", h1);
    CHECK(x70_ota_manifest_commit(&store, &a, &b, 0, 0, 0, 0, 0, text, sizeof text,
                                  &gen, &slot) == 1);
    CHECK(gen == 6 && slot == 1);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1 && a.gen == 5);
    CHECK(x70_ota_manifest_read(&store, 1, &b) == 1 && b.gen == 6);
}

static void scenario_commit_duplicate(void)
{
    struct x70_ota_manifest a, b;
    struct x70_ota_file_entry files[2];
    char h1[65], text[4096];
    int gen = -1, slot = -1;
    digest_hash("one", h1);
    put_manifest("X70-110", 0, 5, "/a", h1);
    files[0].path = "/a";
    files[0].hash = h1;
    files[1].path = "/a";
    files[1].hash = h1;
    CHECK(x70_ota_manifest_commit(&store, &a, &b, 0, 0, 0, files, 2, text, sizeof text,
                                  &gen, &slot) == X70_OTA_ERROR_NAME);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1 && a.gen == 5);
}

static void scenario_replace_recover(void)
{
    char text[64];
    put_text("FUJIMOD/X.JSN", "old");
    put_text("FUJIMOD/X.JS~", "new");
    CHECK(x70_ota_recover(&store, "FUJIMOD/X.JSN") == 0);
    read_text_checked("FUJIMOD/X.JSN", text, sizeof text, "old");
    CHECK(!exists("FUJIMOD/X.JS~"));
    put_text("FUJIMOD/X.JS~", "new");
    CHECK(host_remove(&host, "FUJIMOD/X.JSN") == 0);
    CHECK(x70_ota_recover(&store, "FUJIMOD/X.JSN") == 0);
    read_text_checked("FUJIMOD/X.JSN", text, sizeof text, "new");
    CHECK(x70_ota_recover(&store, "FUJIMOD/X.JSN") == 0);
    CHECK(host_remove(&host, "FUJIMOD/X.JSN") == 0);
    CHECK(x70_ota_recover(&store, "FUJIMOD/X.JSN") == X70_OTA_ERROR_MISSING);
    put_text("FUJIMOD/Y.JS~", "solo");
    CHECK(x70_ota_recover(&store, "FUJIMOD/Y.JSN") == 0);
    read_text_checked("FUJIMOD/Y.JSN", text, sizeof text, "solo");
    CHECK(!exists("FUJIMOD/Y.JS~"));
}

static int failing_write(struct x70_ota_output *output, void *context)
{
    (void)context;
    if (x70_ota_output_write(output, "half", 4) < 0) return output->error;
    return X70_OTA_ERROR_IO;
}

static void scenario_replace_failure(void)
{
    char text[64];
    put_text("FUJIMOD/F.JSN", "old");
    CHECK(x70_ota_replace(&store, "FUJIMOD/F.JSN", failing_write, 0) < 0);
    read_text_checked("FUJIMOD/F.JSN", text, sizeof text, "old");
    CHECK(!exists("FUJIMOD/F.JS~"));
    host.fail_sync = 1;
    CHECK(x70_ota_replace_buffer(&store, "FUJIMOD/F.JSN", "new", 3) < 0);
    host.fail_sync = 0;
    read_text_checked("FUJIMOD/F.JSN", text, sizeof text, "old");
    CHECK(!exists("FUJIMOD/F.JS~"));
}

static void scenario_download_resume(void)
{
    const char *payload = "0123456789abcdef";
    unsigned char digest[32];
    char hash[65], path[X70_OTA_PATH_SIZE], text[64];
    struct x70_ota_download download;
    char buffer[32];
    int existing = -1;
    digest_text(payload, digest);
    hex_digest(digest, hash);
    put_partial(hash, payload, 6);
    CHECK(x70_ota_download_begin(&store, digest, 16, &download, buffer, sizeof buffer,
                                 &existing) == 0);
    CHECK(existing == 0 && download.offset == 6 && download.total == 6);
    CHECK(x70_ota_download_write(&download, payload + 6, 10) == 0);
    CHECK(x70_ota_download_finish(&download) == 0);
    store_path_for(hash, path, sizeof path);
    read_text_checked(path, text, sizeof text, payload);
    put_partial(hash, "ignored", 7);
    CHECK(x70_ota_download_begin(&store, digest, 16, &download, buffer, sizeof buffer,
                                 &existing) == 0);
    CHECK(existing == 1 && download.offset == 16);
    CHECK(x70_ota_download_finish(&download) == 0);
    path[strlen(path) - 1] = '~';
    CHECK(!exists(path));
}

static void scenario_download_bad_hash(void)
{
    const char *payload = "abcdef";
    unsigned char digest[32];
    char hash[65], path[X70_OTA_PATH_SIZE];
    struct x70_ota_download download;
    char buffer[16];
    int existing = -1;
    digest_text(payload, digest);
    hex_digest(digest, hash);
    put_partial(hash, "xxxxxx", 6);
    CHECK(x70_ota_download_begin(&store, digest, 6, &download, buffer, sizeof buffer,
                                 &existing) == 0);
    CHECK(x70_ota_download_finish(&download) == X70_OTA_ERROR_HASH);
    store_path_for(hash, path, sizeof path);
    CHECK(!exists(path));
}

static void scenario_download_conflict(void)
{
    const char *payload = "right";
    unsigned char digest[32];
    char hash[65], path[X70_OTA_PATH_SIZE], text[64];
    struct x70_ota_download download;
    char buffer[16];
    int existing = -1;
    digest_text(payload, digest);
    hex_digest(digest, hash);
    put_store(hash, "wrong", 5);
    put_partial(hash, "junk", 4);
    CHECK(x70_ota_download_begin(&store, digest, 5, &download, buffer, sizeof buffer,
                                 &existing) == X70_OTA_ERROR_EXISTS);
    store_path_for(hash, path, sizeof path);
    read_text_checked(path, text, sizeof text, "wrong");
    put_store(hash, payload, 5);
    CHECK(x70_ota_download_begin(&store, digest, 5, &download, buffer, sizeof buffer,
                                 &existing) == 0);
    CHECK(existing == 1 && download.offset == 5);
    read_text_checked(path, text, sizeof text, payload);
}

static void scenario_download_restart(void)
{
    const char *payload = "abc";
    unsigned char digest[32];
    char hash[65], path[X70_OTA_PATH_SIZE], text[64];
    struct x70_ota_download download;
    char buffer[16];
    int existing = -1;
    digest_text(payload, digest);
    hex_digest(digest, hash);
    put_partial(hash, "abcdef", 6);
    CHECK(x70_ota_download_begin(&store, digest, 3, &download, buffer, sizeof buffer,
                                 &existing) == 0);
    CHECK(existing == 0 && download.offset == 0);
    CHECK(x70_ota_download_write(&download, payload, 3) == 0);
    CHECK(x70_ota_download_finish(&download) == 0);
    store_path_for(hash, path, sizeof path);
    read_text_checked(path, text, sizeof text, payload);
}

static void scenario_download_complete_partial(void)
{
    const char *payload = "abc";
    unsigned char digest[32];
    char hash[65], path[X70_OTA_PATH_SIZE], text[64];
    struct x70_ota_download download;
    char buffer[16];
    int existing = -1;
    digest_text(payload, digest);
    hex_digest(digest, hash);
    put_partial(hash, payload, 3);
    CHECK(x70_ota_download_begin(&store, digest, 3, &download, buffer, sizeof buffer,
                                 &existing) == 0);
    CHECK(existing == 0 && download.offset == 3);
    CHECK(x70_ota_download_finish(&download) == 0);
    store_path_for(hash, path, sizeof path);
    read_text_checked(path, text, sizeof text, payload);
}

static void scenario_sweep_roots(void)
{
    char h1[65], h2[65], h3[65], h4[65], h5[65], h6[65], h7[65];
    char path[X70_OTA_PATH_SIZE];
    struct x70_ota_sweep sweep;
    struct x70_ota_manifest scratch;
    struct x70_ota_root roots[16];
    struct x70_ota_dirent entries[32];
    struct x70_ota_file_entry pending[1];
    digest_hash("one", h1);
    digest_hash("two", h2);
    digest_hash("three", h3);
    digest_hash("four", h4);
    digest_hash("five", h5);
    digest_hash("six", h6);
    digest_hash("seven", h7);
    put_manifest("X70-110", 0, 1, "/a", h1);
    put_manifest("X70-110", 1, 2, "/b", h2);
    put_manifest("X-T20", 0, 1, "/c", h3);
    put_manifest("UNKNOWN", 1, 1, "/d", h4);
    put_store(h1, "one", 3);
    put_store(h2, "two", 3);
    put_store(h3, "three", 5);
    put_store(h4, "four", 4);
    put_store(h6, "six", 3);
    put_store(h7, "seven", 5);
    put_partial(h1, "keep", 4);
    put_partial(h5, "drop", 4);
    put_text("FUJIMOD/SYSTEM/STORE/JUNK.XX~", "temp");
    pending[0].path = "/p";
    pending[0].hash = h7;
    memset(&sweep, 0, sizeof sweep);
    sweep.store = &store;
    sweep.scratch = &scratch;
    sweep.roots = roots;
    sweep.root_capacity = 16;
    sweep.entries = entries;
    sweep.entry_capacity = 32;
    sweep.pending = pending;
    sweep.pending_count = 1;
    CHECK(x70_ota_sweep(&sweep) == 0);
    CHECK(sweep.root_count == 5);
    CHECK(sweep.removed == 3);
    store_path_for(h1, path, sizeof path);
    CHECK(exists(path));
    store_path_for(h2, path, sizeof path);
    CHECK(exists(path));
    store_path_for(h3, path, sizeof path);
    CHECK(exists(path));
    store_path_for(h4, path, sizeof path);
    CHECK(exists(path));
    store_path_for(h5, path, sizeof path);
    CHECK(!exists(path));
    store_path_for(h6, path, sizeof path);
    CHECK(!exists(path));
    store_path_for(h7, path, sizeof path);
    CHECK(exists(path));
    store_path_for(h1, path, sizeof path);
    path[strlen(path) - 1] = '~';
    CHECK(exists(path));
    store_path_for(h5, path, sizeof path);
    path[strlen(path) - 1] = '~';
    CHECK(!exists(path));
    CHECK(!exists("FUJIMOD/SYSTEM/STORE/JUNK.XX~"));
}

static void scenario_sweep_torn(void)
{
    char h1[65], h2[65];
    struct x70_ota_sweep sweep;
    struct x70_ota_manifest scratch;
    struct x70_ota_root roots[8];
    struct x70_ota_dirent entries[16];
    digest_hash("one", h1);
    digest_hash("two", h2);
    put_manifest("X70-110", 0, 1, "/a", h1);
    put_text("FUJIMOD/SYSTEM/X-T20/A.JSN", "{");
    put_store(h1, "one", 3);
    put_store(h2, "two", 3);
    memset(&sweep, 0, sizeof sweep);
    sweep.store = &store;
    sweep.scratch = &scratch;
    sweep.roots = roots;
    sweep.root_capacity = 8;
    sweep.entries = entries;
    sweep.entry_capacity = 16;
    CHECK(x70_ota_sweep(&sweep) == X70_OTA_ERROR_FORMAT);
    CHECK(sweep.removed == 0);
    {
        char path[X70_OTA_PATH_SIZE];
        store_path_for(h1, path, sizeof path);
        CHECK(exists(path));
        store_path_for(h2, path, sizeof path);
        CHECK(exists(path));
    }
}

static void scenario_sweep_missing(void)
{
    struct x70_ota_sweep sweep;
    struct x70_ota_manifest scratch;
    struct x70_ota_root roots[2];
    struct x70_ota_dirent entries[4];
    memset(&sweep, 0, sizeof sweep);
    sweep.store = &store;
    sweep.scratch = &scratch;
    sweep.roots = roots;
    sweep.root_capacity = 2;
    sweep.entries = entries;
    sweep.entry_capacity = 4;
    CHECK(x70_ota_sweep(&sweep) == 0);
    CHECK(sweep.removed == 0);
}

static void scenario_bounds(void)
{
    char text[16], h1[65], path[X70_OTA_PATH_SIZE];
    int length = -1;
    struct x70_ota_sweep sweep;
    struct x70_ota_manifest scratch;
    struct x70_ota_root roots[4];
    struct x70_ota_dirent entries[1];
    put_text("FUJIMOD/LONG.TXT", "0123456789");
    CHECK(x70_ota_file_read(&store, "FUJIMOD/LONG.TXT", text, 10, &length)
          == X70_OTA_ERROR_SPACE);
    CHECK(x70_ota_file_read(&store, "FUJIMOD/LONG.TXT", text, 11, &length) == 0);
    CHECK(length == 10 && !strcmp(text, "0123456789"));
    digest_hash("one", h1);
    put_manifest("X70-110", 0, 1, "/a", h1);
    put_store(h1, "one", 3);
    memset(&sweep, 0, sizeof sweep);
    sweep.store = &store;
    sweep.scratch = &scratch;
    sweep.roots = roots;
    sweep.root_capacity = 4;
    sweep.entries = entries;
    sweep.entry_capacity = 1;
    CHECK(x70_ota_sweep(&sweep) == X70_OTA_ERROR_SPACE);
    store_path_for(h1, path, sizeof path);
    CHECK(exists(path));
}

static void boot(struct x70_ota_manifest *a, struct x70_ota_manifest *b,
                 struct x70_ota_state_workspace *workspace, struct x70_ota_boot_plan *plan)
{
    CHECK(x70_ota_boot_plan(&store, a, b, workspace, 0, 0, 0, 0, plan) == 0);
}

static void scenario_state_boot(void)
{
    struct x70_ota_manifest a, b;
    struct x70_ota_state_workspace workspace;
    struct x70_ota_state state;
    struct x70_ota_boot_plan plan;
    char h1[65];
    digest_hash("one", h1);
    put_manifest("X70-110", 0, 7, "/a", h1);
    boot(&a, &b, &workspace, &plan);
    CHECK(plan.gen == 7 && plan.slot == 0 && plan.release_attempts == 1);
    boot(&a, &b, &workspace, &plan);
    CHECK(plan.gen == 7 && plan.release_attempts == 2);
    boot(&a, &b, &workspace, &plan);
    CHECK(plan.gen == -1 && plan.slot == -1);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.slot[0].gen == 7 && state.slot[0].attempts == 2
          && !state.slot[0].confirmed);
    state.last_boot.present = 1;
    state.last_boot.slot = 0;
    state.last_boot.gen = 7;
    state.last_boot.attempt = 2;
    state.last_boot.stage1 = X70_OTA_STAGE1_INTERNAL_FLASH;
    state.last_boot.result = X70_OTA_BOOT_RUNNING;
    CHECK(x70_ota_state_write(&store, &state) == 0);
    CHECK(x70_ota_confirm(&store, 0, 7, 0, UINT64_C(0x123456789), 0, &workspace) == 0);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.slot[0].confirmed == 1);
    CHECK(state.last_boot.present && state.last_boot.slot == 0 &&
          state.last_boot.gen == 7 && state.last_boot.attempt == 2 &&
          state.last_boot.result == X70_OTA_BOOT_CONFIRMED &&
          state.last_boot.rec_cycles == UINT64_C(0x123456789) &&
          (state.last_boot.time_fields & X70_OTA_TIME_REC));
    boot(&a, &b, &workspace, &plan);
    CHECK(plan.gen == 7 && plan.release_attempts == 2);
    boot(&a, &b, &workspace, &plan);
    CHECK(plan.gen == 7 && plan.release_attempts == 2);
}

static void scenario_state_torn(void)
{
    struct x70_ota_manifest a, b;
    struct x70_ota_state_workspace workspace;
    struct x70_ota_state state;
    struct x70_ota_boot_plan plan;
    char h1[65];
    digest_hash("one", h1);
    put_manifest("X70-110", 0, 7, "/a", h1);
    put_text("FUJIMOD/SYSTEM/X70-110/STATE.JSN", "{");
    boot(&a, &b, &workspace, &plan);
    CHECK(plan.gen == 7 && plan.release_attempts == 1);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.slot[0].gen == 7 && state.slot[0].attempts == 1);
}

static void scenario_state_reuse_confirmed(void)
{
    struct x70_ota_manifest a, b;
    struct x70_ota_state_workspace workspace;
    struct x70_ota_state state;
    struct x70_ota_boot_plan plan;
    const struct x70_ota_last_boot last = {.stage1 = X70_OTA_STAGE1_SD_CARD};
    char hash[65];

    store.reuse_confirmed_boot = 1;
    digest_hash("one", hash);
    put_manifest("X70-110", 0, 7, "/a", hash);
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &last, &plan) == 0);
    CHECK(x70_ota_confirm(&store, 0, 7, 0, X70_OTA_CYCLES_UNMEASURED, 0, &workspace) == 0);
    host.fail_sync = 1;
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &last, &plan) == 0);
    CHECK(plan.gen == 7 && plan.slot == 0 && plan.release_attempts == 1);
    CHECK(x70_ota_confirm(&store, 0, 7, 0, X70_OTA_CYCLES_UNMEASURED, 0, &workspace) == 0);

    put_manifest("X70-110", 1, 8, "/b", hash);
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &last, &plan) == X70_OTA_ERROR_IO);
    CHECK(plan.gen == -1 && plan.slot == -1 && plan.release_attempts == 0);
    host.fail_sync = 0;
    for (int attempt = 1; attempt <= 2; ++attempt) {
        CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &last, &plan) == 0);
        CHECK(plan.gen == 8 && plan.slot == 1 && plan.release_attempts == attempt);
    }
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &last, &plan) == 0);
    CHECK(plan.gen == 7 && plan.slot == 0 && plan.release_attempts == 1);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.last_boot.result == X70_OTA_BOOT_RUNNING);
    CHECK(!strcmp(state.last_boot.error, "previous boot ended before REC"));
}

/* A confirmed release's later boots bring new times. They keep the stored
 * record, with no write, while it names the same stage 1 and no error. */
static void scenario_state_reuse_timed(void)
{
    struct x70_ota_manifest a, b;
    struct x70_ota_state_workspace workspace;
    struct x70_ota_state state;
    struct x70_ota_boot_plan plan;
    struct x70_ota_last_boot timed = {
        .stage1 = X70_OTA_STAGE1_INTERNAL_FLASH,
        .time_fields = X70_OTA_TIME_STAGE2, .stage2_cycles = 100,
    };
    char hash[65];

    store.reuse_confirmed_boot = 1;
    digest_hash("one", hash);
    put_manifest("X70-110", 0, 7, "/a", hash);
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &timed, &plan) == 0);
    CHECK(x70_ota_confirm(&store, 0, 7, 0, 1000, &timed, &workspace) == 0);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.last_boot.result == X70_OTA_BOOT_CONFIRMED && state.last_boot.rec_cycles == 1000);

    /* The next boot: nothing is written, so a failing card cannot matter. */
    host.fail_sync = 1;
    timed.stage2_cycles = 200;
    CHECK(x70_ota_confirm(&store, 0, 7, 0, 2000, &timed, &workspace) == 0);
    host.fail_sync = 0;
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.last_boot.rec_cycles == 1000);
    CHECK(state.slot[0].confirmed && state.slot[0].attempts == 1);

    /* Another stage 1 started this boot: the record is this boot's. */
    timed.stage1 = X70_OTA_STAGE1_SD_CARD;
    CHECK(x70_ota_confirm(&store, 0, 7, 0, 3000, &timed, &workspace) == 0);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.last_boot.stage1 == X70_OTA_STAGE1_SD_CARD && state.last_boot.rec_cycles == 3000);

    /* A record that carries a note is replaced by the next healthy boot. */
    strcpy(state.last_boot.error, "previous boot ended before REC");
    CHECK(x70_ota_state_write(&store, &state) == 0);
    CHECK(x70_ota_confirm(&store, 0, 7, 0, 4000, &timed, &workspace) == 0);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.last_boot.rec_cycles == 4000 && !state.last_boot.error[0]);

    /* Without the option every confirmation writes. */
    store.reuse_confirmed_boot = 0;
    CHECK(x70_ota_confirm(&store, 0, 7, 0, 5000, &timed, &workspace) == 0);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.last_boot.rec_cycles == 5000);
}

/* The guard for boot time on a running camera: with the store every
 * confirmation worker uses, a healthy boot of a confirmed release leaves
 * STATE.JSN alone. Any write here fails the scenario. */
static void scenario_running_store_healthy_boot(void)
{
    struct x70_ota_manifest a, b;
    struct x70_ota_state_workspace workspace;
    struct x70_ota_state state;
    struct x70_ota_boot_plan plan;
    struct x70_ota_last_boot timed = {
        .stage1 = X70_OTA_STAGE1_INTERNAL_FLASH,
        .time_fields = X70_OTA_TIME_STAGE2, .stage2_cycles = 100,
    };
    const char *path = "FUJIMOD/SYSTEM/X70-110/STATE.JSN";
    char before[2048], after[2048];
    char hash[65];

    x70_ota_running_store_init(&store, &file_ops, &sha_ops, host.root, "X70-110");
    CHECK(store.reuse_confirmed_boot == 1);
    digest_hash("one", hash);
    put_manifest("X70-110", 0, 7, "/a", hash);
    /* The release's first boot: the loader plans it, the worker confirms. */
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &timed, &plan) == 0);
    CHECK(x70_ota_confirm(&store, 0, 7, 0, 1000, &timed, &workspace) == 0);
    CHECK(read_text(path, before, sizeof before) > 0);

    /* Three everyday starts, each with its own times. */
    host.fail_sync = 1;
    for (int start = 1; start <= 3; ++start) {
        timed.stage2_cycles = 100u + (unsigned int)start;
        CHECK(x70_ota_confirm(&store, 0, 7, 0, 1000u + (unsigned int)start, &timed, &workspace) == 0);
    }
    host.fail_sync = 0;
    CHECK(read_text(path, after, sizeof after) > 0);
    CHECK(!strcmp(before, after));
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.slot[0].confirmed && state.slot[0].attempts == 1);
    CHECK(state.last_boot.result == X70_OTA_BOOT_CONFIRMED && state.last_boot.rec_cycles == 1000);
}

static void scenario_state_abandoned(void)
{
    struct x70_ota_manifest a, b;
    struct x70_ota_state_workspace workspace;
    struct x70_ota_state state;
    struct x70_ota_boot_plan plan;
    struct x70_ota_last_boot last;
    char h1[65];
    digest_hash("one", h1);
    put_manifest("X70-110", 0, 7, "/a", h1);
    memset(&last, 0, sizeof last);
    last.stage1 = X70_OTA_STAGE1_SD_CARD;
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &last, &plan) == 0);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.last_boot.result == X70_OTA_BOOT_RUNNING && !state.last_boot.error[0]);
    /* The boot stopped before REC: the next boot records it. */
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &last, &plan) == 0);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.last_boot.result == X70_OTA_BOOT_RUNNING && state.last_boot.attempt == 2);
    CHECK(!strcmp(state.last_boot.error, "previous boot ended before REC"));
    /* A confirmed boot keeps the note. */
    CHECK(x70_ota_confirm(&store, 0, 7, 0, 1, &last, &workspace) == 0);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.last_boot.result == X70_OTA_BOOT_CONFIRMED && state.last_boot.error[0]);
    /* The confirmed release is then planned without a write, and its
     * confirmation writes that boot's whole record. */
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &last, &plan) == 0);
    CHECK(plan.gen == 7 && plan.slot == 0 && plan.release_attempts == 2);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.last_boot.result == X70_OTA_BOOT_CONFIRMED && state.last_boot.error[0]);
    last.stage2_cycles = 5;
    last.time_fields = X70_OTA_TIME_STAGE2;
    CHECK(x70_ota_confirm(&store, 0, 7, 0, 9, &last, &workspace) == 0);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.last_boot.result == X70_OTA_BOOT_CONFIRMED && !state.last_boot.error[0]);
    CHECK(state.last_boot.attempt == 2 && state.last_boot.stage1 == X70_OTA_STAGE1_SD_CARD);
    CHECK(state.last_boot.stage2_cycles == 5 && state.last_boot.rec_cycles == 9);
    CHECK(state.last_boot.time_fields == (X70_OTA_TIME_STAGE2 | X70_OTA_TIME_REC));
}

/* The no-release record says what the attempt that exhausted the release
 * reached, and a later no-release boot keeps that line. */
static void scenario_state_no_release_keeps_attempt(void)
{
    struct x70_ota_manifest a, b;
    struct x70_ota_state_workspace workspace;
    struct x70_ota_state state;
    struct x70_ota_boot_plan plan;
    struct x70_ota_last_boot last;
    const char *expected = "no release: A gen 7 failed twice"
        "\nlast attempt: ended before REC, reached the patch: previous boot ended before REC";
    char h1[65];
    int boots;
    digest_hash("one", h1);
    put_manifest("X70-110", 0, 7, "/a", h1);
    memset(&last, 0, sizeof last);
    last.stage1 = X70_OTA_STAGE1_INTERNAL_FLASH;
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &last, &plan) == 0);
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &last, &plan) == 0);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    state.last_boot.time_fields |= X70_OTA_TIME_STAGE3 | X70_OTA_TIME_PATCH;
    CHECK(x70_ota_state_write(&store, &state) == 0);
    for (boots = 0; boots < 2; ++boots) {
        CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, &last, &plan) == 0);
        CHECK(plan.gen == -1);
        CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
        CHECK(state.last_boot.result == X70_OTA_BOOT_NO_RELEASE);
        CHECK(!strcmp(state.last_boot.error, expected));
    }
}

static void scenario_state_skip_other(void)
{
    struct x70_ota_manifest a, b;
    struct x70_ota_state_workspace workspace;
    struct x70_ota_state state;
    struct x70_ota_boot_plan plan;
    char h1[65], h2[65];
    digest_hash("one", h1);
    digest_hash("two", h2);
    put_manifest("X70-110", 0, 7, "/a", h1);
    put_manifest("X70-110", 1, 8, "/b", h2);
    boot(&a, &b, &workspace, &plan);
    CHECK(plan.gen == 8 && plan.slot == 1 && plan.release_attempts == 1);
    boot(&a, &b, &workspace, &plan);
    CHECK(plan.gen == 8 && plan.slot == 1 && plan.release_attempts == 2);
    boot(&a, &b, &workspace, &plan);
    CHECK(plan.gen == 7 && plan.slot == 0 && plan.release_attempts == 1);
    CHECK(x70_ota_confirm(&store, 0, 7, 0, 0, 0, &workspace) == 0);
    boot(&a, &b, &workspace, &plan);
    CHECK(plan.gen == 7 && plan.slot == 0 && plan.release_attempts == 1);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.slot[0].confirmed == 1);
    CHECK(state.slot[1].gen == 8 && state.slot[1].attempts == 2
          && !state.slot[1].confirmed);
    boot(&a, &b, &workspace, &plan);
    CHECK(plan.gen == 7 && plan.slot == 0);
}

static void scenario_stage2_chain(void)
{
    struct x70_ota_state_workspace workspace;
    struct x70_ota_state state;
    struct x70_ota_boot_plan plan;
    char text[64];
    put_text("FM_EXR2.BIN", "old");
    put_text("FM_EXR2.NEW", "new");
    CHECK(x70_ota_stage2_plan(&store, "FM_EXR2.BIN", 0, 0, &workspace, &plan) == 0);
    CHECK(plan.stage2_action == X70_OTA_STAGE2_CHAIN && plan.stage2_attempts == 1);
    CHECK(x70_ota_stage2_plan(&store, "FM_EXR2.BIN", 0, 0, &workspace, &plan) == 0);
    CHECK(plan.stage2_action == X70_OTA_STAGE2_CHAIN && plan.stage2_attempts == 2);
    CHECK(x70_ota_stage2_plan(&store, "FM_EXR2.BIN", 0, 0, &workspace, &plan) == 0);
    CHECK(plan.stage2_action == X70_OTA_STAGE2_PROVEN && plan.stage2_error == 0);
    CHECK(!exists("FM_EXR2.NEW"));
    read_text_checked("FM_EXR2.BIN", text, sizeof text, "old");
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.stage2_attempts == 0 && !state.stage2_confirmed);
    put_text("FM_EXR2.NEW", "new");
    CHECK(x70_ota_stage2_plan(&store, "FM_EXR2.BIN", 0, 1, &workspace, &plan) == 0);
    CHECK(plan.stage2_action == X70_OTA_STAGE2_PROVEN);
}

static void scenario_stage2_promote(void)
{
    struct x70_ota_state_workspace workspace;
    struct x70_ota_state state;
    struct x70_ota_boot_plan plan;
    char text[64];
    put_text("FM_EXR2.BIN", "old");
    put_text("FM_EXR2.NEW", "new");
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 0);
    state.stage2_attempts = 1;
    state.stage2_confirmed = 1;
    CHECK(x70_ota_state_write(&store, &state) == 0);
    CHECK(x70_ota_stage2_plan(&store, "FM_EXR2.BIN", 0, 0, &workspace, &plan) == 0);
    CHECK(plan.stage2_action == X70_OTA_STAGE2_PROVEN && plan.stage2_error == 0);
    read_text_checked("FM_EXR2.BIN", text, sizeof text, "new");
    CHECK(!exists("FM_EXR2.NEW"));
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.stage2_attempts == 0 && !state.stage2_confirmed);
    CHECK(x70_ota_confirm(&store, 0, 7, 1, 0, 0, &workspace) == 0);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.stage2_confirmed == 1);
    put_text("FM_EXR2.NEW", "newer");
    CHECK(x70_ota_stage2_plan(&store, "FM_EXR2.BIN", 0, 0, &workspace, &plan) == 0);
    read_text_checked("FM_EXR2.BIN", text, sizeof text, "newer");
    CHECK(!exists("FM_EXR2.NEW"));
}

static void scenario_stage2_exhausted(void)
{
    struct x70_ota_state_workspace workspace;
    struct x70_ota_state state;
    struct x70_ota_boot_plan plan;
    char text[64];
    put_text("FM_EXR2.BIN", "old");
    put_text("FM_EXR2.NEW", "new");
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 0);
    state.stage2_attempts = 2;
    CHECK(x70_ota_state_write(&store, &state) == 0);
    CHECK(x70_ota_stage2_plan(&store, "FM_EXR2.BIN", 0, 0, &workspace, &plan) == 0);
    CHECK(plan.stage2_action == X70_OTA_STAGE2_PROVEN);
    CHECK(!exists("FM_EXR2.NEW"));
    read_text_checked("FM_EXR2.BIN", text, sizeof text, "old");
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.stage2_attempts == 0);
}

struct scenario {
    const char *name;
    void (*run)(void);
};

static const struct scenario scenarios[] = {
    {"names", scenario_names},
    {"firmware_folder", scenario_firmware_folder},
    {"xh2s_identity", scenario_xh2s_identity},
    {"choice", scenario_choice},
    {"manifest_recovery", scenario_manifest_recovery},
    {"commit_layout", scenario_commit_layout},
    {"commit_missing", scenario_commit_missing},
    {"commit_torn", scenario_commit_torn},
    {"commit_tie", scenario_commit_tie},
    {"commit_duplicate", scenario_commit_duplicate},
    {"replace_recover", scenario_replace_recover},
    {"replace_failure", scenario_replace_failure},
    {"download_resume", scenario_download_resume},
    {"download_bad_hash", scenario_download_bad_hash},
    {"download_conflict", scenario_download_conflict},
    {"download_restart", scenario_download_restart},
    {"download_complete_partial", scenario_download_complete_partial},
    {"sweep_roots", scenario_sweep_roots},
    {"sweep_torn", scenario_sweep_torn},
    {"sweep_missing", scenario_sweep_missing},
    {"bounds", scenario_bounds},
    {"state_boot", scenario_state_boot},
    {"state_torn", scenario_state_torn},
    {"state_reuse_confirmed", scenario_state_reuse_confirmed},
    {"state_reuse_timed", scenario_state_reuse_timed},
    {"running_store_healthy_boot", scenario_running_store_healthy_boot},
    {"state_abandoned", scenario_state_abandoned},
    {"state_no_release_keeps_attempt", scenario_state_no_release_keeps_attempt},
    {"state_skip_other", scenario_state_skip_other},
    {"stage2_chain", scenario_stage2_chain},
    {"stage2_promote", scenario_stage2_promote},
    {"stage2_exhausted", scenario_stage2_exhausted}
};

int main(int argc, char **argv)
{
    size_t length, index;
    if (argc != 3) {
        fprintf(stderr, "usage: %s SCENARIO DIRECTORY\n", argv[0]);
        return 2;
    }
    length = strlen(argv[2]);
    if (length + 2 > sizeof host.root) return 2;
    memcpy(host.root, argv[2], length);
    if (!length || host.root[length - 1] != '/') host.root[length++] = '/';
    host.root[length] = 0;
    (void)mkdir(host.root, 0777);
    default_store();
    for (index = 0; index < sizeof scenarios / sizeof scenarios[0]; ++index) {
        if (strcmp(scenarios[index].name, argv[1])) continue;
        scenarios[index].run();
        if (failures) {
            printf("FAIL %s (%d)\n", scenarios[index].name, failures);
            return 1;
        }
        printf("PASS %s\n", scenarios[index].name);
        return 0;
    }
    fprintf(stderr, "unknown scenario %s\n", argv[1]);
    return 2;
}
