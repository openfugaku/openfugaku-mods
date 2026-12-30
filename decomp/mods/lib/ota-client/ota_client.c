/* One OTA update over coreHTTP and the atomic OTA store. */
#include "x70_ota_client.h"
#include "x70_ota_running_store.h"

#include <string.h>

struct update {
    const struct x70_ota_client_config *config;
    struct x70_ota_client_workspace *workspace;
    struct x70_ota_client_result *result;
    const struct x70_ota_manifest *active;
    int canceled;
};

struct release_sink {
    struct update *update;
    unsigned int length;
    int error;
};

struct download_sink {
    struct update *update;
    struct x70_ota_download *download;
    struct x70_ota_client_file *file;
    unsigned int index;
    unsigned int count;
    int error;
};

static int finish(struct update *update, int status)
{
    update->result->status = status;
    return status;
}

static int report(struct update *update, int phase, const char *path,
                  uint32_t completed, uint32_t total, unsigned int index,
                  unsigned int count, unsigned int removed)
{
    struct x70_ota_client_progress progress;
    const struct x70_ota_client_config *config = update->config;
    if (!config->progress) return 0;
    memset(&progress, 0, sizeof progress);
    progress.phase = phase;
    progress.path = path;
    progress.completed = completed;
    progress.total = total;
    progress.index = index;
    progress.count = count;
    progress.removed = removed;
    progress.gen = update->result->gen;
    progress.slot = update->result->slot;
    if (config->progress(config->progress_context, &progress)) {
        update->canceled = 1;
        return 1;
    }
    return 0;
}

static int store_error(struct update *update, int error)
{
    update->result->error = error;
    switch (error) {
    case X70_OTA_ERROR_HASH:
    case X70_OTA_ERROR_EXISTS:
        return X70_OTA_CLIENT_ERROR_HASH;
    case X70_OTA_ERROR_SIZE:
        return X70_OTA_CLIENT_ERROR_SIZE;
    case X70_OTA_ERROR_INCOMPLETE:
        return X70_OTA_CLIENT_ERROR_INCOMPLETE;
    case X70_OTA_ERROR_SPACE:
        return X70_OTA_CLIENT_ERROR_SPACE;
    case X70_OTA_ERROR_FORMAT:
        return X70_OTA_CLIENT_ERROR_FORMAT;
    default:
        return X70_OTA_CLIENT_ERROR_STORE;
    }
}

static int http_error(struct update *update, FmHttpsStatus status)
{
    if (update->canceled) return X70_OTA_CLIENT_CANCELED;
    switch (status) {
    case FM_HTTPS_OK:
        return 0;
    case FM_HTTPS_INVALID_ARGUMENT:
    case FM_HTTPS_INVALID_URL:
        return X70_OTA_CLIENT_ERROR_ARGUMENT;
    case FM_HTTPS_RESOLVE_FAILED:
        return X70_OTA_CLIENT_ERROR_RESOLVE;
    case FM_HTTPS_CONNECT_FAILED:
    case FM_HTTPS_TLS_SETUP_FAILED:
    case FM_HTTPS_TLS_HANDSHAKE_FAILED:
    case FM_HTTPS_NO_TRUST_ANCHORS:
        return X70_OTA_CLIENT_ERROR_NETWORK;
    case FM_HTTPS_RESPONSE_TOO_LARGE:
        return X70_OTA_CLIENT_ERROR_SPACE;
    case FM_HTTPS_OUT_OF_MEMORY:
        return X70_OTA_CLIENT_ERROR_MEMORY;
    case FM_HTTPS_RANGE_UNSUPPORTED:
        return X70_OTA_CLIENT_ERROR_PROTOCOL;
    case FM_HTTPS_SINK_FAILED:
        return X70_OTA_CLIENT_ERROR_STORE;
    case FM_HTTPS_HTTP_FAILED:
        return X70_OTA_CLIENT_ERROR_HTTP;
    }
    return X70_OTA_CLIENT_ERROR_HTTP;
}

static int append_text(char *out, int capacity, int *length, const char *text)
{
    while (*text) {
        if (*length + 1 >= capacity) return X70_OTA_CLIENT_ERROR_SPACE;
        out[(*length)++] = *text++;
    }
    out[*length] = 0;
    return 0;
}

static int append_uint(char *out, int capacity, int *length, unsigned int value)
{
    char digits[10];
    int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10U);
        value /= 10U;
    } while (value);
    while (count) {
        if (*length + 1 >= capacity) return X70_OTA_CLIENT_ERROR_SPACE;
        out[(*length)++] = digits[--count];
    }
    out[*length] = 0;
    return 0;
}

static int make_url(char *out, int capacity, const char *host,
                    unsigned int port, const char *suffix)
{
    int length = 0;
    int result;
    if (!out || capacity <= 0) return X70_OTA_CLIENT_ERROR_ARGUMENT;
    out[0] = 0;
    if ((result = append_text(out, capacity, &length, "https://")) != 0
            || (result = append_text(out, capacity, &length, host)) != 0
            || (result = append_text(out, capacity, &length, ":")) != 0
            || (result = append_uint(out, capacity, &length, port)) != 0
            || (result = append_text(out, capacity, &length, suffix)) != 0)
        return result;
    return 0;
}

static int latest_suffix(char *out, int capacity, const char *firmware)
{
    int length = 0;
    int result;
    out[0] = 0;
    if ((result = append_text(out, capacity, &length, "/ota/")) != 0
            || (result = append_text(out, capacity, &length, firmware)) != 0
            || (result = append_text(out, capacity, &length, "/latest.json")) != 0)
        return result;
    return 0;
}

static int store_suffix(char *out, int capacity, const char *name)
{
    int length = 0;
    int result;
    out[0] = 0;
    if ((result = append_text(out, capacity, &length, "/ota/store/")) != 0
            || (result = append_text(out, capacity, &length, name)) != 0)
        return result;
    return 0;
}

static int valid_path(const char *path)
{
    int length, start = 1, index;
    if (!path) return 0;
    length = (int)strlen(path);
    if (length < 2 || length >= X70_OTA_CLIENT_PATH_SIZE || path[0] != '/')
        return 0;
    if (path[length - 1] == '/') return 0;
    for (index = 1; index <= length; ++index) {
        int segment;
        if (path[index] != '/' && path[index] != 0) continue;
        segment = index - start;
        if (segment <= 0) return 0;
        if (segment == 1 && path[start] == '.') return 0;
        if (segment == 2 && path[start] == '.' && path[start + 1] == '.')
            return 0;
        start = index + 1;
    }
    return 1;
}

static int release_sink(void *context, const uint8_t *data, size_t length)
{
    struct release_sink *sink = context;
    struct update *update = sink->update;
    if (length > X70_OTA_CLIENT_RELEASE_SIZE - sink->length) {
        sink->error = X70_OTA_CLIENT_ERROR_SPACE;
        return -1;
    }
    memcpy(update->workspace->scratch.release + sink->length, data, length);
    sink->length += (unsigned int)length;
    return 0;
}

static int download_sink(void *context, const uint8_t *data, size_t length)
{
    struct download_sink *sink = context;
    int result;
    if (length > 0xffffffffU) return -1;
    result = x70_ota_download_write(sink->download, data, (unsigned int)length);
    if (result < 0) {
        sink->error = result;
        return -1;
    }
    if (report(sink->update, X70_OTA_CLIENT_PHASE_DOWNLOAD,
               sink->file->path, sink->download->total, sink->file->size,
               sink->index, sink->count, 0))
        return -1;
    return 0;
}

static int parse_release(struct update *update)
{
    struct x70_ota_client_workspace *workspace = update->workspace;
    struct x70_ota_store *store = update->config->store;
    ota_release_manifest_t *document = &workspace->release_manifest;
    unsigned int index;
    if (json_parse_ota_release_manifest_with_len(
            workspace->scratch.release, (size_t)workspace->release_length, document))
        return X70_OTA_CLIENT_ERROR_FORMAT;
    if (!store->firmware || strcmp(document->firmware, store->firmware))
        return X70_OTA_CLIENT_ERROR_FORMAT;
    if (!document->version[0]
            || strlen(document->version) >= X70_OTA_CLIENT_VERSION_SIZE)
        return X70_OTA_CLIENT_ERROR_FORMAT;
    memcpy(update->result->version, document->version,
           strlen(document->version) + 1);
    if (document->fs.n == 0 || document->fs.n > X70_OTA_CLIENT_FILES)
        return X70_OTA_CLIENT_ERROR_SPACE;
    workspace->file_count = document->fs.n;
    for (index = 0; index < workspace->file_count; ++index) {
        struct x70_ota_client_file *file = &workspace->files[index];
        const ota_release_manifest_fs_item_t *item =
            &document->fs.items[index];
        memcpy(file->path, item->path, X70_OTA_CLIENT_PATH_SIZE);
        if (!valid_path(file->path))
            return X70_OTA_CLIENT_ERROR_FORMAT;
        memcpy(file->hash, item->value.sha256, X70_OTA_HASH_SIZE);
        if (!x70_ota_hash_valid(file->hash))
            return X70_OTA_CLIENT_ERROR_FORMAT;
        file->size = item->value.size;
        if (x70_ota_hash_digest(file->hash, file->digest) != 0)
            return X70_OTA_CLIENT_ERROR_FORMAT;
    }
    return 0;
}

static int manifest_version(const struct x70_ota_manifest *manifest,
                            char *out, int capacity)
{
    int length;
    if (!manifest || !manifest->parsed) return 0;
    length = (int)strlen(manifest->document.version);
    if (length >= capacity) return -1;
    memcpy(out, manifest->document.version, (size_t)length + 1);
    return 1;
}

static int read_active(struct update *update)
{
    struct x70_ota_client_workspace *workspace = update->workspace;
    struct x70_ota_store *store = update->config->store;
    const struct x70_ota_manifest *selected = 0;
    int result_a, result_b;
    result_a = x70_ota_manifest_read(store, 0, &workspace->manifest[0]);
    result_b = x70_ota_manifest_read(store, 1, &workspace->manifest[1]);
    if (result_a == X70_OTA_ERROR_IO)
        return store_error(update, result_a);
    if (result_b == X70_OTA_ERROR_IO)
        return store_error(update, result_b);
    if (result_a < 0) workspace->manifest[0].parsed = 0;
    if (result_b < 0) workspace->manifest[1].parsed = 0;
    result_a = x70_ota_release_current(store, &workspace->manifest[0], &workspace->manifest[1],
                                       update->config->running_gen,
                                       workspace->scratch.manifest_text,
                                       sizeof workspace->scratch.manifest_text, &selected);
    if (result_a < 0) return store_error(update, result_a);
    update->active = selected;
    if (!selected) return 0;
    update->result->gen = selected->gen;
    update->result->slot = selected->slot;
    if (manifest_version(selected, update->result->previous_version,
                         X70_OTA_CLIENT_VERSION_SIZE) < 0)
        update->result->previous_version[0] = 0;
    return 0;
}

static int fetch_latest(struct update *update)
{
    const struct x70_ota_client_config *config = update->config;
    struct x70_ota_client_workspace *workspace = update->workspace;
    struct release_sink sink;
    FmHttpsResponse response;
    char suffix[X70_OTA_CLIENT_PATH_SIZE + 32];
    char url[X70_OTA_CLIENT_URL_SIZE];
    int result;
    result = latest_suffix(suffix, sizeof suffix, config->store->firmware);
    if (result) return result;
    result = make_url(url, sizeof url, config->host, config->port, suffix);
    if (result) return result;
    sink.update = update;
    sink.length = 0;
    sink.error = 0;
    result = http_error(update, fm_https_get(config->https, url, 0,
                                             release_sink, &sink, &response));
    if (result) return sink.error ? sink.error : result;
    if (response.status_code != 200) return X70_OTA_CLIENT_ERROR_HTTP;
    workspace->release_length = (int)sink.length;
    return 0;
}

static int run_sweep(struct update *update)
{
    struct x70_ota_client_workspace *workspace = update->workspace;
    struct x70_ota_store *store = update->config->store;
    struct x70_ota_sweep sweep;
    unsigned int index;
    int result;
    if (report(update, X70_OTA_CLIENT_PHASE_SWEEP, 0, 0, 0, 0, 0, 0))
        return X70_OTA_CLIENT_CANCELED;
    for (index = 0; index < workspace->file_count; ++index) {
        workspace->pending[index].path = workspace->files[index].path;
        workspace->pending[index].hash = workspace->files[index].hash;
    }
    memset(&sweep, 0, sizeof sweep);
    sweep.store = store;
    sweep.scratch = &workspace->scratch.sweep.manifest;
    sweep.roots = workspace->scratch.sweep.roots;
    sweep.root_capacity = X70_OTA_CLIENT_ROOTS;
    sweep.entries = workspace->scratch.sweep.entries;
    sweep.entry_capacity = X70_OTA_CLIENT_ENTRIES;
    sweep.pending = workspace->pending;
    sweep.pending_count = workspace->file_count;
    result = x70_ota_sweep(&sweep);
    if (result < 0) return store_error(update, result);
    update->result->removed = sweep.removed;
    if (report(update, X70_OTA_CLIENT_PHASE_SWEEP, 0, 0, 0, 0, 0,
               sweep.removed))
        return X70_OTA_CLIENT_CANCELED;
    return 0;
}

static int download_file(struct update *update, unsigned int index)
{
    struct x70_ota_client_workspace *workspace = update->workspace;
    struct x70_ota_client_file *file = &workspace->files[index];
    const struct x70_ota_client_config *config = update->config;
    struct x70_ota_download download;
    int existing = 0;
    int result;
    result = x70_ota_download_begin(config->store, file->digest, file->size,
                                    &download, workspace->scratch.chunk,
                                    sizeof workspace->scratch.chunk, &existing);
    if (result < 0) return store_error(update, result);
    if (report(update, X70_OTA_CLIENT_PHASE_DOWNLOAD, file->path, download.offset,
               file->size, index, workspace->file_count, 0)) {
        x70_ota_download_abort(&download, 0);
        return X70_OTA_CLIENT_CANCELED;
    }
    if (existing) {
        ++update->result->reused;
        if (report(update, X70_OTA_CLIENT_PHASE_DOWNLOAD, file->path, file->size,
                   file->size, index, workspace->file_count, 0)) {
            x70_ota_download_abort(&download, 0);
            return X70_OTA_CLIENT_CANCELED;
        }
        return 0;
    }
    if (download.offset < file->size) {
        struct download_sink sink;
        FmHttpsResponse response;
        char suffix[X70_OTA_CLIENT_PATH_SIZE];
        char url[X70_OTA_CLIENT_URL_SIZE];
        FmHttpsStatus status;
        result = store_suffix(suffix, sizeof suffix, download.name);
        if (result) {
            x70_ota_download_abort(&download, 0);
            return result;
        }
        result = make_url(url, sizeof url, config->host, config->port, suffix);
        if (result) {
            x70_ota_download_abort(&download, 0);
            return result;
        }
        sink.update = update;
        sink.download = &download;
        sink.file = file;
        sink.index = index;
        sink.count = workspace->file_count;
        sink.error = 0;
        status = fm_https_get(config->https, url, download.offset,
                              download_sink, &sink, &response);
        if (status != FM_HTTPS_OK) {
            int code;
            if (update->canceled)
                code = X70_OTA_CLIENT_CANCELED;
            else if (sink.error)
                code = store_error(update, sink.error);
            else
                code = http_error(update, status);
            x70_ota_download_abort(&download, 0);
            return code;
        }
        if (response.status_code != 200 && response.status_code != 206) {
            x70_ota_download_abort(&download, 0);
            return X70_OTA_CLIENT_ERROR_HTTP;
        }
    }
    result = x70_ota_download_finish(&download);
    if (result < 0) {
        x70_ota_download_abort(&download, 0);
        return store_error(update, result);
    }
    ++update->result->downloaded;
    if (report(update, X70_OTA_CLIENT_PHASE_DOWNLOAD, file->path, file->size,
               file->size, index, workspace->file_count, 0))
        return X70_OTA_CLIENT_CANCELED;
    return 0;
}

static int commit_release(struct update *update)
{
    struct x70_ota_client_workspace *workspace = update->workspace;
    struct x70_ota_store *store = update->config->store;
    int gen = -1, slot = -1;
    int result;
    if (report(update, X70_OTA_CLIENT_PHASE_COMMIT, 0, 0, 0, 0,
               workspace->file_count, 0))
        return X70_OTA_CLIENT_CANCELED;
    result = x70_ota_release_commit(store, &workspace->manifest[0],
                                    &workspace->manifest[1],
                                    update->result->version,
                                    workspace->release_manifest.date,
                                    workspace->release_manifest.commit,
                                    workspace->pending,
                                    (int)workspace->file_count,
                                    update->config->running_gen,
                                    workspace->scratch.manifest_text,
                                    sizeof workspace->scratch.manifest_text,
                                    &gen, &slot);
    if (result < 0) return store_error(update, result);
    update->result->gen = gen;
    update->result->slot = slot;
    return 0;
}

static int valid_config(const struct x70_ota_client_config *config,
                        const struct x70_ota_client_workspace *workspace,
                        const struct x70_ota_client_result *result)
{
    if (!config || !workspace || !result || !config->store || !config->https
            || !config->store->files || !config->store->sha256
            || !config->host || !config->host[0]
            || !x70_ota_valid_firmware_name(config->store->firmware)
            || !config->port || config->port > 65535U)
        return 0;
    return 1;
}

static void initialize_update(struct update *update,
                              const struct x70_ota_client_config *config,
                              struct x70_ota_client_workspace *workspace,
                              struct x70_ota_client_result *result)
{
    memset(update, 0, sizeof *update);
    update->config = config;
    update->workspace = workspace;
    update->result = result;
}

static int inspect_file(struct update *update,
                        const struct x70_ota_client_file *file,
                        uint32_t *partial_size, int *complete, int verify)
{
    struct x70_ota_client_workspace *workspace = update->workspace;
    struct x70_ota_store *store = update->config->store;
    char final[X70_OTA_PATH_SIZE], partial[X70_OTA_PATH_SIZE];
    uint32_t actual = 0;
    unsigned char digest[32];
    void *handle;
    int status, short_target = 0;

    status = x70_ota_store_path(store, file->hash, final, sizeof final);
    if (status < 0) return store_error(update, status);
    status = store->files->size(store->files->context, final, &actual);
    if (status == 0 && actual < file->size && store->files->publish_blob) {
        short_target = 1;
        status = X70_OTA_ERROR_MISSING;
    }
    if (status == 0) {
        if (actual != file->size) return store_error(update, X70_OTA_ERROR_EXISTS);
        *complete = 1;
        *partial_size = file->size;
        if (!verify) return 0;
        status = store->files->open(store->files->context, final,
                                    X70_OTA_OPEN_READ, &handle);
        if (status < 0) return store_error(update, status);
        if (store->sha256->init(store->sha256->context) < 0) {
            store->files->close(store->files->context, handle);
            return X70_OTA_CLIENT_ERROR_STORE;
        }
        for (;;) {
            int count = store->files->read(store->files->context, handle,
                                           workspace->scratch.chunk,
                                           sizeof workspace->scratch.chunk);
            if (count < 0) {
                store->files->close(store->files->context, handle);
                return store_error(update, count);
            }
            if (!count) break;
            if (store->sha256->update(store->sha256->context, workspace->scratch.chunk,
                                      (unsigned int)count) < 0) {
                store->files->close(store->files->context, handle);
                return X70_OTA_CLIENT_ERROR_STORE;
            }
        }
        status = store->files->close(store->files->context, handle);
        if (status < 0) return store_error(update, status);
        if (store->sha256->finish(store->sha256->context, digest) < 0)
            return X70_OTA_CLIENT_ERROR_STORE;
        if (memcmp(digest, file->digest, sizeof digest))
            return store_error(update, X70_OTA_ERROR_EXISTS);
        return 0;
    }
    if (status != X70_OTA_ERROR_MISSING) return store_error(update, status);
    status = x70_ota_temporary_name(final, partial, sizeof partial);
    if (status < 0) return store_error(update, status);
    status = store->files->size(store->files->context, partial, &actual);
    if (short_target && (status == X70_OTA_ERROR_MISSING || (status == 0 && actual != file->size)))
        return store_error(update, X70_OTA_ERROR_EXISTS);
    if (status == X70_OTA_ERROR_MISSING) actual = 0;
    else if (status < 0) return store_error(update, status);
    *partial_size = actual > file->size ? 0 : actual;
    *complete = 0;
    return 0;
}

static int check(const struct x70_ota_client_config *config,
                 struct x70_ota_client_workspace *workspace,
                 struct x70_ota_client_result *result, int preparing_download)
{
    struct update update;
    unsigned int index;
    int status, same_version;
    if (!valid_config(config, workspace, result))
        return X70_OTA_CLIENT_ERROR_ARGUMENT;
    memset(workspace, 0, sizeof *workspace);
    memset(result, 0, sizeof *result);
    result->gen = -1;
    result->slot = -1;
    initialize_update(&update, config, workspace, result);
    if (report(&update, X70_OTA_CLIENT_PHASE_CHECK, 0, 0, 0, 0, 0, 0))
        return finish(&update, X70_OTA_CLIENT_CANCELED);
    status = fetch_latest(&update);
    if (status) return finish(&update, status);
    status = parse_release(&update);
    if (status) return finish(&update, status);
    status = read_active(&update);
    if (status) return finish(&update, status);
    same_version = update.active && !strcmp(result->previous_version, result->version);
    result->file_count = workspace->file_count;
    for (index = 0; index < workspace->file_count; ++index) {
        uint32_t partial_size = 0;
        int complete = 0;
        workspace->pending[index].path = workspace->files[index].path;
        workspace->pending[index].hash = workspace->files[index].hash;
        status = inspect_file(&update, &workspace->files[index], &partial_size,
                              &complete, !preparing_download || same_version);
        if (status) return finish(&update, status);
        workspace->files[index].present = (uint8_t)complete;
        workspace->files[index].done = complete
                                           ? workspace->files[index].size
                                           : partial_size;
        if (!complete) {
            uint32_t missing = workspace->files[index].size - partial_size;
            ++result->missing_files;
            if (result->missing_bytes > 0xffffffffU - missing)
                return finish(&update, X70_OTA_CLIENT_ERROR_SPACE);
            result->missing_bytes += missing;
        }
    }
    workspace->checked = 1;
    status = same_version ? X70_OTA_CLIENT_UP_TO_DATE : X70_OTA_CLIENT_AVAILABLE;
    (void)report(&update, X70_OTA_CLIENT_PHASE_DONE, 0, 0, 0, 0, 0, 0);
    return finish(&update, status);
}

int x70_ota_client_check(const struct x70_ota_client_config *config,
                         struct x70_ota_client_workspace *workspace,
                         struct x70_ota_client_result *result)
{
    return check(config, workspace, result, 0);
}

int x70_ota_client_prepare_download(const struct x70_ota_client_config *config,
                                    struct x70_ota_client_workspace *workspace,
                                    struct x70_ota_client_result *result)
{
    return check(config, workspace, result, 1);
}

int x70_ota_client_download(const struct x70_ota_client_config *config,
                            struct x70_ota_client_workspace *workspace,
                            struct x70_ota_client_result *result)
{
    struct update update;
    unsigned int index;
    int status;
    if (!valid_config(config, workspace, result) || !workspace->checked)
        return X70_OTA_CLIENT_ERROR_ARGUMENT;
    if (result->status == X70_OTA_CLIENT_UP_TO_DATE)
        return X70_OTA_CLIENT_UP_TO_DATE;
    if (result->status != X70_OTA_CLIENT_AVAILABLE)
        return X70_OTA_CLIENT_ERROR_ARGUMENT;
    initialize_update(&update, config, workspace, result);
    result->downloaded = result->reused = result->removed = 0;
    if (!config->preserve_store) {
        status = run_sweep(&update);
        if (status) return finish(&update, status);
    }
    for (index = 0; index < workspace->file_count; ++index) {
        status = download_file(&update, index);
        if (status) return finish(&update, status);
    }
    status = commit_release(&update);
    if (status) return finish(&update, status);
    (void)report(&update, X70_OTA_CLIENT_PHASE_DONE, 0, 0, 0, 0, 0, 0);
    return finish(&update, X70_OTA_CLIENT_UPDATED);
}

const char *x70_ota_client_status_string(int status)
{
    switch (status) {
    case X70_OTA_CLIENT_UPDATED: return "updated";
    case X70_OTA_CLIENT_UP_TO_DATE: return "up to date";
    case X70_OTA_CLIENT_CANCELED: return "canceled";
    case X70_OTA_CLIENT_AVAILABLE: return "available";
    case X70_OTA_CLIENT_ERROR_ARGUMENT: return "invalid argument";
    case X70_OTA_CLIENT_ERROR_RESOLVE: return "resolve failed";
    case X70_OTA_CLIENT_ERROR_NETWORK: return "network failed";
    case X70_OTA_CLIENT_ERROR_HTTP: return "HTTP failed";
    case X70_OTA_CLIENT_ERROR_FORMAT: return "format failed";
    case X70_OTA_CLIENT_ERROR_SPACE: return "buffer too small";
    case X70_OTA_CLIENT_ERROR_STORE: return "store failed";
    case X70_OTA_CLIENT_ERROR_HASH: return "hash mismatch";
    case X70_OTA_CLIENT_ERROR_SIZE: return "size mismatch";
    case X70_OTA_CLIENT_ERROR_INCOMPLETE: return "download incomplete";
    case X70_OTA_CLIENT_ERROR_PROTOCOL: return "protocol failed";
    case X70_OTA_CLIENT_ERROR_MEMORY: return "out of memory";
    }
    return "unknown";
}
