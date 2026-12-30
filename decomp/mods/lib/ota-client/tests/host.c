/* Host execution of lib/ota-client over a POSIX card directory. */
#include "x70_ota_client.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char card_root[PATH_MAX];
static unsigned int resolve_calls;

static void path_of(const char *path, char *out, size_t size)
{
    size_t root_length = strlen(card_root);
    size_t path_length = strlen(path);
    if (path[0] == '/') {
        if (path_length + 1 > size) abort();
        memcpy(out, path, path_length + 1);
        return;
    }
    if (root_length + path_length + 2 > size) abort();
    memcpy(out, card_root, root_length);
    out[root_length] = '/';
    memcpy(out + root_length + 1, path, path_length + 1);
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

static int host_open(void *context, const char *path, int mode, void **file)
{
    char full[PATH_MAX];
    int flags;
    int descriptor;
    (void)context;
    path_of(path, full, sizeof full);
    if (mode == X70_OTA_OPEN_READ)
        flags = O_RDONLY;
    else if (mode == X70_OTA_OPEN_WRITE) {
        ensure_parents(full);
        flags = O_WRONLY | O_CREAT | O_TRUNC;
    } else if (mode == X70_OTA_OPEN_APPEND) {
        ensure_parents(full);
        flags = O_WRONLY | O_CREAT | O_APPEND;
    } else
        return X70_OTA_ERROR_IO;
    descriptor = open(full, flags, 0666);
    if (descriptor < 0)
        return errno == ENOENT ? X70_OTA_ERROR_MISSING : X70_OTA_ERROR_IO;
    *file = (void *)(intptr_t)descriptor;
    return 0;
}

static int host_read(void *context, void *file, void *data, unsigned int length)
{
    ssize_t count;
    (void)context;
    count = read((int)(intptr_t)file, data, length);
    if (count < 0) return X70_OTA_ERROR_IO;
    return (int)count;
}

static int host_write(void *context, void *file, const void *data, unsigned int length)
{
    const unsigned char *cursor = data;
    (void)context;
    while (length) {
        ssize_t count = write((int)(intptr_t)file, cursor, length);
        if (count <= 0) return X70_OTA_ERROR_IO;
        cursor += count;
        length -= (unsigned int)count;
    }
    return 0;
}

static int host_sync(void *context, void *file)
{
    (void)context;
    return fsync((int)(intptr_t)file) == 0 ? 0 : X70_OTA_ERROR_IO;
}

static int host_close(void *context, void *file)
{
    (void)context;
    return close((int)(intptr_t)file) == 0 ? 0 : X70_OTA_ERROR_IO;
}

static int host_rename(void *context, const char *from, const char *to)
{
    char full_from[PATH_MAX], full_to[PATH_MAX];
    (void)context;
    path_of(from, full_from, sizeof full_from);
    path_of(to, full_to, sizeof full_to);
    ensure_parents(full_to);
    if (rename(full_from, full_to) == 0) return 0;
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

static int host_list(void *context, const char *path, struct x70_ota_dirent *entries,
                     unsigned int capacity)
{
    char full[PATH_MAX];
    DIR *directory;
    struct dirent *entry;
    unsigned int total = 0;
    (void)context;
    path_of(path, full, sizeof full);
    directory = opendir(full);
    if (!directory) return errno == ENOENT ? X70_OTA_ERROR_MISSING : X70_OTA_ERROR_IO;
    while ((entry = readdir(directory)) != 0) {
        char entry_path[PATH_MAX];
        struct stat status;
        size_t length;
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        ++total;
        length = strlen(entry->d_name);
        if (total > capacity || length >= X70_OTA_DIRENT_NAME) continue;
        if (snprintf(entry_path, sizeof entry_path, "%s/%s", full, entry->d_name)
                >= (int)sizeof entry_path)
            continue;
        if (stat(entry_path, &status) != 0) continue;
        memset(&entries[total - 1], 0, sizeof entries[total - 1]);
        memcpy(entries[total - 1].name, entry->d_name, length + 1);
        entries[total - 1].directory = S_ISDIR(status.st_mode) ? 1 : 0;
    }
    closedir(directory);
    return (int)total;
}

static int host_size(void *context, const char *path, uint32_t *size)
{
    char full[PATH_MAX];
    struct stat status;
    (void)context;
    path_of(path, full, sizeof full);
    if (stat(full, &status) != 0)
        return errno == ENOENT ? X70_OTA_ERROR_MISSING : X70_OTA_ERROR_IO;
    if (status.st_size < 0 || (uint64_t)status.st_size > UINT32_MAX)
        return X70_OTA_ERROR_IO;
    *size = (uint32_t)status.st_size;
    return 0;
}

static const struct x70_ota_file_ops file_ops = {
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

static unsigned int sha256_inits;

static int sha256_init(void *context)
{
    ++sha256_inits;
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
        digest[index] = (unsigned char)(sha->state[index / 4]
                                        >> (24 - (index % 4) * 8));
    return 0;
}

int nuttx_net_dns_lookup(const char *hostname, struct in_addr *address,
                         unsigned int capacity, unsigned int *count)
{
    struct addrinfo hints, *found = 0, *cursor;
    unsigned int written = 0;
    int result;
    ++resolve_calls;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    result = getaddrinfo(hostname, 0, &hints, &found);
    if (result) return -1;
    for (cursor = found; cursor && written < capacity; cursor = cursor->ai_next) {
        if (cursor->ai_family != AF_INET) continue;
        address[written++] = ((const struct sockaddr_in *)cursor->ai_addr)->sin_addr;
    }
    freeaddrinfo(found);
    *count = written;
    return written ? 0 : -1;
}

static unsigned char *read_file(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    unsigned char *bytes;
    long size;
    if (!file || fseek(file, 0, SEEK_END) != 0) {
        if (file) fclose(file);
        return 0;
    }
    size = ftell(file);
    if (size <= 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return 0;
    }
    bytes = malloc((size_t)size);
    if (!bytes || fread(bytes, 1, (size_t)size, file) != (size_t)size) {
        free(bytes);
        fclose(file);
        return 0;
    }
    fclose(file);
    *length = (size_t)size;
    return bytes;
}

struct progress_state {
    unsigned int calls;
    unsigned int check, sweep, download, commit, done;
    uint32_t cancel_after;
    int canceled;
};

static int progress_callback(void *context,
                             const struct x70_ota_client_progress *progress)
{
    struct progress_state *state = context;
    ++state->calls;
    if (progress->phase == X70_OTA_CLIENT_PHASE_CHECK) ++state->check;
    if (progress->phase == X70_OTA_CLIENT_PHASE_SWEEP) ++state->sweep;
    if (progress->phase == X70_OTA_CLIENT_PHASE_DOWNLOAD) ++state->download;
    if (progress->phase == X70_OTA_CLIENT_PHASE_COMMIT) ++state->commit;
    if (progress->phase == X70_OTA_CLIENT_PHASE_DONE) ++state->done;
    if (!state->canceled && state->cancel_after
            && progress->phase == X70_OTA_CLIENT_PHASE_DOWNLOAD
            && progress->completed >= state->cancel_after) {
        state->canceled = 1;
        return 1;
    }
    return 0;
}

static void print_phases(const struct progress_state *state)
{
    int first = 1;
    printf("phases=");
    if (state->check) { printf("check"); first = 0; }
    if (state->sweep) { printf("%ssweep", first ? "" : ","); first = 0; }
    if (state->download) { printf("%sdownload", first ? "" : ","); first = 0; }
    if (state->commit) { printf("%scommit", first ? "" : ","); first = 0; }
    if (state->done) { printf("%sdone", first ? "" : ","); }
    printf("\n");
}

int main(int argc, char **argv)
{
    static unsigned char request_buffer[4096];
    static unsigned char response_buffer[65536];
    static struct sha256 sha;
    static struct x70_ota_client_workspace workspace;
    static struct x70_ota_store store;
    FmHttpsConfig https_config;
    FmHttpsClient *client;
    FmHttpsStatus https_status = FM_HTTPS_OK;
    struct x70_ota_client_config config;
    struct x70_ota_client_result result;
    struct progress_state progress;
    unsigned char *certificate;
    size_t certificate_length;
    int status, prepare_download;
    if (argc < 6 || argc > 8) {
        fprintf(stderr, "usage: %s HOST PORT CA CARD FIRMWARE "
                        "[check|download|prepare-download|preserve-download] [CANCEL_AFTER]\n",
                argv[0]);
        return 2;
    }
    prepare_download = argc >= 7 &&
        (!strcmp(argv[6], "prepare-download") || !strcmp(argv[6], "preserve-download"));
    if (strlen(argv[4]) + 1 > sizeof card_root) return 2;
    strcpy(card_root, argv[4]);
    certificate = read_file(argv[3], &certificate_length);
    if (!certificate) {
        fprintf(stderr, "cannot read %s\n", argv[3]);
        return 2;
    }
    memset(&https_config, 0, sizeof https_config);
    https_config.root_ca_pem = certificate;
    https_config.root_ca_pem_size = certificate_length;
    https_config.request_buffer = request_buffer;
    https_config.request_buffer_size = sizeof request_buffer;
    https_config.response_buffer = response_buffer;
    https_config.response_buffer_size = prepare_download ? sizeof response_buffer : 16384;
    https_config.receive_timeout_ms = 10000;
    https_config.send_timeout_ms = 10000;
    client = fm_https_client_create(&https_config, &https_status);
    if (!client) {
        fprintf(stderr, "client create failed: %s\n",
                fm_https_status_string(https_status));
        return 2;
    }
    memset(&store, 0, sizeof store);
    store.files = &file_ops;
    store.sha256 = &(const struct x70_ota_sha256){
        &sha, sha256_init, sha256_update, sha256_finish
    };
    store.base = "";
    store.firmware = argv[5];
    memset(&config, 0, sizeof config);
    config.store = &store;
    config.https = client;
    config.host = argv[1];
    config.port = (unsigned int)strtoul(argv[2], 0, 10);
    config.progress = progress_callback;
    config.progress_context = &progress;
    config.running_gen = -1;
    config.preserve_store = argc >= 7 && !strcmp(argv[6], "preserve-download");
    memset(&progress, 0, sizeof progress);
    progress.cancel_after = argc == 8 ? (uint32_t)strtoul(argv[7], 0, 10) : 0;
    if (prepare_download)
        status = x70_ota_client_prepare_download(&config, &workspace, &result);
    else
        status = x70_ota_client_check(&config, &workspace, &result);
    printf("preparation_hashes=%u\n", sha256_inits);
    if (status == X70_OTA_CLIENT_AVAILABLE && (argc < 7 || strcmp(argv[6], "check")))
        status = x70_ota_client_download(&config, &workspace, &result);
    printf("status=%d\n", status);
    printf("hashes=%u\n", sha256_inits);
    printf("name=%s\n", x70_ota_client_status_string(status));
    printf("error=%d\n", result.error);
    printf("gen=%d\n", result.gen);
    printf("slot=%d\n", result.slot);
    printf("downloaded=%u\n", result.downloaded);
    printf("reused=%u\n", result.reused);
    printf("removed=%u\n", result.removed);
    printf("file_count=%u\n", result.file_count);
    printf("missing_files=%u\n", result.missing_files);
    printf("missing_bytes=%u\n", result.missing_bytes);
    printf("version=%s\n", result.version);
    printf("previous=%s\n", result.previous_version);
    for (unsigned int index = 0; index < workspace.file_count; ++index) {
        printf("file_%u_size=%u\n", index, workspace.files[index].size);
        printf("file_%u_done=%u\n", index, workspace.files[index].done);
        printf("file_%u_present=%u\n", index, workspace.files[index].present);
    }
    printf("progress_calls=%u\n", progress.calls);
    printf("canceled=%d\n", progress.canceled);
    printf("resolve_calls=%u\n", resolve_calls);
    print_phases(&progress);
    fm_https_client_destroy(client);
    free(certificate);
    return status < 0 ? 1 : 0;
}
