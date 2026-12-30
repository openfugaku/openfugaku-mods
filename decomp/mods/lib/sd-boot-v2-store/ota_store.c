/* Atomic update storage over injected file and SHA-256 operations. */
#include "x70_ota_running_store.h"
#include "fm_boot_message.h"

#include <string.h>

static const char hex_digits[] = "0123456789ABCDEF";

static unsigned int hex_value(char c)
{
    if (c >= '0' && c <= '9') return (unsigned int)(c - '0');
    if (c >= 'a' && c <= 'f') return (unsigned int)(c - 'a') + 10;
    if (c >= 'A' && c <= 'F') return (unsigned int)(c - 'A') + 10;
    return 16;
}

static char upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

static int same_name(const char *a, const char *b)
{
    while (*a && *b) {
        if (upper(*a) != upper(*b)) return 0;
        ++a;
        ++b;
    }
    return !*a && !*b;
}

static int copy_text(char *out, int capacity, const char *text)
{
    int length = 0;
    if (!text) text = "";
    while (text[length]) {
        if (length + 1 >= capacity) return X70_OTA_ERROR_SPACE;
        out[length] = text[length];
        ++length;
    }
    out[length] = 0;
    return 0;
}

static int join_path(char *out, int capacity, const char *first, const char *second)
{
    int length = 0;
    if (capacity <= 0) return X70_OTA_ERROR_SPACE;
    if (first) {
        while (first[length]) {
            if (length + 1 >= capacity) return X70_OTA_ERROR_SPACE;
            out[length] = first[length];
            ++length;
        }
    }
    if (length && out[length - 1] != '/' && second && *second) {
        if (length + 1 >= capacity) return X70_OTA_ERROR_SPACE;
        out[length++] = '/';
    }
    if (second) {
        int index = 0;
        while (second[index]) {
            if (length + 1 >= capacity) return X70_OTA_ERROR_SPACE;
            out[length++] = second[index++];
        }
    }
    out[length] = 0;
    return 0;
}

int x70_ota_valid_firmware_name(const char *firmware)
{
    int length = 0;
    if (!firmware || !*firmware) return 0;
    while (firmware[length]) {
        char c = firmware[length];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'))
            return 0;
        if (++length >= X70_OTA_DIRENT_NAME) return 0;
    }
    return 1;
}

/* A model-only folder requires a full firmware identity in each slot. */
static int model_folder_length(const char *firmware)
{
    int model = (int)strlen(firmware) - 4;
    if (model < 6 || model > 8 || firmware[model] != '-') return 0;
    for (int i = 0; i < model; ++i)
        if (firmware[i] == '-' || firmware[i] == '.') return 0;
    for (int i = model + 1; i < model + 4; ++i)
        if (firmware[i] < '0' || firmware[i] > '9') return 0;
    return model;
}

int FM_OTA_firmwareFolder(const char *firmware, char folder[FM_OTA_FOLDER_SIZE])
{
    int length = 0;
    if (!folder) return X70_OTA_ERROR_NAME;
    folder[0] = 0;
    if (!x70_ota_valid_firmware_name(firmware) || *firmware == '-' || *firmware == '_')
        return X70_OTA_ERROR_NAME;
    int model = model_folder_length(firmware);
    if (model) {
        memcpy(folder, firmware, model);
        folder[model] = 0;
        return 0;
    }
    int compact = strlen(firmware) > 8;
    for (int index = 0; firmware[index]; ++index) {
        if (compact && firmware[index] == '-') continue;
        if (firmware[index] == '.' || length == 8) {
            folder[0] = 0;
            return X70_OTA_ERROR_NAME;
        }
        folder[length++] = firmware[index];
    }
    folder[length] = 0;
    return 0;
}

static int system_dir(const struct x70_ota_store *store, char *out, int capacity)
{
    return join_path(out, capacity, store ? store->base : 0, "FUJIMOD/SYSTEM");
}

static int firmware_dir(const struct x70_ota_store *store, char *out, int capacity)
{
    char system[X70_OTA_PATH_SIZE], folder[FM_OTA_FOLDER_SIZE];
    int result;
    if (!store || FM_OTA_firmwareFolder(store->firmware, folder)) return X70_OTA_ERROR_NAME;
    result = system_dir(store, system, sizeof system);
    if (result) return result;
    return join_path(out, capacity, system, folder);
}

static int store_dir(const struct x70_ota_store *store, char *out, int capacity)
{
    char system[X70_OTA_PATH_SIZE];
    int result = system_dir(store, system, sizeof system);
    if (result) return result;
    return join_path(out, capacity, system, "STORE");
}

static int manifest_path(const struct x70_ota_store *store, int slot, char *out, int capacity)
{
    char directory[X70_OTA_PATH_SIZE];
    int result = firmware_dir(store, directory, sizeof directory);
    if (result) return result;
    return join_path(out, capacity, directory, slot == 0 ? "A.JSN" : "B.JSN");
}

static int state_path(const struct x70_ota_store *store, char *out, int capacity)
{
    char directory[X70_OTA_PATH_SIZE];
    int result = firmware_dir(store, directory, sizeof directory);
    if (result) return result;
    return join_path(out, capacity, directory, "STATE.JSN");
}

void x70_ota_store_name(const unsigned char digest[32], char name[X70_OTA_NAME_SIZE])
{
    int index;
    for (index = 0; index < 11; ++index) {
        unsigned char value = digest[index / 2];
        value = (unsigned char)(index & 1 ? value & 15 : value >> 4);
        name[index < 8 ? index : index + 1] = hex_digits[value];
    }
    name[8] = '.';
    name[12] = 0;
}

int x70_ota_hash_valid(const char *hash)
{
    int index;
    if (!hash) return 0;
    for (index = 0; index < 64; ++index)
        if (!hash[index] || hex_value(hash[index]) >= 16) return 0;
    return hash[64] == 0;
}

int x70_ota_hash_digest(const char *hash, unsigned char digest[32])
{
    int index;
    if (!x70_ota_hash_valid(hash)) return X70_OTA_ERROR_HASH;
    for (index = 0; index < 32; ++index)
        digest[index] = (unsigned char)(hex_value(hash[index * 2]) << 4
                                        | hex_value(hash[index * 2 + 1]));
    return 0;
}

int x70_ota_hash_store_name(const char *hash, char name[X70_OTA_NAME_SIZE])
{
    int index;
    if (!x70_ota_hash_valid(hash)) return X70_OTA_ERROR_HASH;
    for (index = 0; index < 11; ++index)
        name[index < 8 ? index : index + 1] = hex_digits[hex_value(hash[index])];
    name[8] = '.';
    name[12] = 0;
    return 0;
}

int x70_ota_store_name_valid(const char *name)
{
    int index;
    if (!name || strlen(name) != 12 || name[8] != '.') return 0;
    for (index = 0; index < 12; ++index) {
        if (index == 8) continue;
        if (hex_value(name[index]) >= 16) return 0;
    }
    return 1;
}

int x70_ota_partial_name_valid(const char *name)
{
    int index;
    if (!name || strlen(name) != 12 || name[8] != '.' || name[11] != '~') return 0;
    for (index = 0; index < 11; ++index) {
        if (index == 8) continue;
        if (hex_value(name[index]) >= 16) return 0;
    }
    return 1;
}

int x70_ota_temporary_name(const char *target, char *temporary, int capacity)
{
    int length = target ? (int)strlen(target) : 0;
    if (!target || length < 2 || target[length - 1] == '/' || target[length - 1] == '~')
        return X70_OTA_ERROR_NAME;
    if (length + 1 > capacity) return X70_OTA_ERROR_SPACE;
    memcpy(temporary, target, (unsigned int)length + 1);
    temporary[length - 1] = '~';
    return 0;
}

int x70_ota_file_read(struct x70_ota_store *store, const char *path, char *data,
                      int capacity, int *length)
{
    const struct x70_ota_file_ops *ops;
    void *file;
    int total = 0;
    int result;
    if (!store || !(ops = store->files) || !path || !data || capacity <= 0 || !length)
        return X70_OTA_ERROR_IO;
    result = ops->open(ops->context, path, X70_OTA_OPEN_READ, &file);
    if (result < 0) return result;
    for (;;) {
        int count = ops->read(ops->context, file, data + total, (unsigned int)(capacity - total));
        if (count < 0) {
            ops->close(ops->context, file);
            return count;
        }
        if (!count) break;
        total += count;
        if (total >= capacity) {
            ops->close(ops->context, file);
            return X70_OTA_ERROR_SPACE;
        }
    }
    result = ops->close(ops->context, file);
    if (result < 0) return result;
    data[total] = 0;
    *length = total;
    return 0;
}

int x70_ota_output_write(struct x70_ota_output *output, const void *data,
                         unsigned int length)
{
    int result;
    if (!output || output->error) return X70_OTA_ERROR_IO;
    if (!length) return 0;
    result = output->store->files->write(output->store->files->context, output->file,
                                         data, length);
    if (result < 0) {
        output->error = result;
        return result;
    }
    return 0;
}

int x70_ota_recover(struct x70_ota_store *store, const char *target)
{
    const struct x70_ota_file_ops *ops;
    char temporary[X70_OTA_PATH_SIZE];
    uint32_t target_size, temporary_size;
    int has_target, has_temporary, result;
    if (!store || !(ops = store->files) || !target) return X70_OTA_ERROR_IO;
    result = x70_ota_temporary_name(target, temporary, sizeof temporary);
    if (result) return result;
    result = ops->size(ops->context, target, &target_size);
    if (result < 0 && result != X70_OTA_ERROR_MISSING) return result;
    has_target = result == 0;
    result = ops->size(ops->context, temporary, &temporary_size);
    if (result < 0 && result != X70_OTA_ERROR_MISSING) return result;
    has_temporary = result == 0;
    if (!has_temporary)
        return has_target ? 0 : X70_OTA_ERROR_MISSING;
    if (has_target) {
        result = ops->remove(ops->context, temporary);
        return result == X70_OTA_ERROR_MISSING ? 0 : result;
    }
    return ops->rename(ops->context, temporary, target);
}

int x70_ota_replace(struct x70_ota_store *store, const char *target,
                    int (*write)(struct x70_ota_output *, void *), void *context)
{
    const struct x70_ota_file_ops *ops;
    struct x70_ota_output output;
    char temporary[X70_OTA_PATH_SIZE];
    int result, failure = 0;
    if (!store || !(ops = store->files) || !target || !write) return X70_OTA_ERROR_IO;
    result = x70_ota_temporary_name(target, temporary, sizeof temporary);
    if (result) return result;
    result = ops->open(ops->context, temporary, X70_OTA_OPEN_WRITE, &output.file);
    if (result < 0) return result;
    output.store = store;
    output.error = 0;
    result = write(&output, context);
    if (result < 0) failure = result;
    if (!failure) {
        result = ops->sync(ops->context, output.file);
        if (result < 0) failure = result;
    }
    result = ops->close(ops->context, output.file);
    if (result < 0 && !failure) failure = result;
    if (failure) {
        ops->remove(ops->context, temporary);
        return failure;
    }
    result = ops->remove(ops->context, target);
    if (result < 0 && result != X70_OTA_ERROR_MISSING) {
        ops->remove(ops->context, temporary);
        return result;
    }
    return ops->rename(ops->context, temporary, target);
}

struct replace_buffer_context {
    const void *data;
    unsigned int length;
};

static int replace_buffer_write(struct x70_ota_output *output, void *context)
{
    struct replace_buffer_context *source = context;
    return x70_ota_output_write(output, source->data, source->length);
}

int x70_ota_replace_buffer(struct x70_ota_store *store, const char *target,
                           const void *data, unsigned int length)
{
    struct replace_buffer_context source;
    source.data = data;
    source.length = length;
    return x70_ota_replace(store, target, replace_buffer_write, &source);
}

static int manifest_read_at(struct x70_ota_store *store, const char *path, int slot,
                            struct x70_ota_manifest *manifest)
{
    int result, index;
    memset(manifest, 0, sizeof *manifest);
    manifest->gen = -1;
    manifest->slot = slot;
    result = x70_ota_recover(store, path);
    if (result == X70_OTA_ERROR_MISSING) return X70_OTA_ERROR_MISSING;
    if (result < 0) return result;
    result = x70_ota_file_read(store, path, manifest->text, sizeof manifest->text,
                               &manifest->length);
    if (result < 0) return result;
    if (json_parse_ota_system_manifest_with_len(
            manifest->text, (size_t)manifest->length, &manifest->document))
        return X70_OTA_ERROR_FORMAT;
    for (index = 0; index < (int)manifest->document.fs.n; ++index) {
        if (!manifest->document.fs.items[index].path[0]
                || !x70_ota_hash_valid(
                       manifest->document.fs.items[index].value))
            return X70_OTA_ERROR_FORMAT;
    }
    manifest->gen = manifest->document.gen;
    manifest->parsed = 1;
    return 1;
}

int x70_ota_manifest_read(struct x70_ota_store *store, int slot,
                          struct x70_ota_manifest *manifest)
{
    char path[X70_OTA_PATH_SIZE];
    int result;
    if (!store || !manifest || (slot != 0 && slot != 1) || !x70_ota_valid_firmware_name(store->firmware))
        return X70_OTA_ERROR_NAME;
    result = manifest_path(store, slot, path, sizeof path);
    if (result) return result;
    result = manifest_read_at(store, path, slot, manifest);
    if (result == 1 && (manifest->document.firmware[0] || model_folder_length(store->firmware))
            && strcmp(manifest->document.firmware, store->firmware)) {
        manifest->parsed = 0;
        return X70_OTA_ERROR_FORMAT;
    }
    return result;
}

int x70_ota_manifest_select(const struct x70_ota_manifest *a,
                            const struct x70_ota_manifest *b,
                            const struct x70_ota_manifest **selected)
{
    if (!selected) return X70_OTA_ERROR_IO;
    *selected = 0;
    if (a && a->parsed && b && b->parsed)
        *selected = b->gen > a->gen ? b : a;
    else if (a && a->parsed)
        *selected = a;
    else if (b && b->parsed)
        *selected = b;
    return *selected ? 1 : 0;
}

int x70_ota_manifest_hash(const struct x70_ota_manifest *manifest, const char *path,
                          char hash[X70_OTA_HASH_SIZE])
{
    int index;
    if (!manifest || !path || !hash) return X70_OTA_ERROR_IO;
    if (!manifest->parsed) return X70_OTA_ERROR_FORMAT;
    for (index = 0; index < (int)manifest->document.fs.n; ++index) {
        if (!strcmp(manifest->document.fs.items[index].path, path)) {
            memcpy(hash, manifest->document.fs.items[index].value,
                   X70_OTA_HASH_SIZE);
            return 1;
        }
    }
    return 0;
}

int x70_ota_manifest_files(const struct x70_ota_manifest *manifest,
                           int (*visit)(void *context, const char *path, const char *hash),
                           void *context)
{
    int index, result;
    if (!manifest || !visit) return X70_OTA_ERROR_IO;
    if (!manifest->parsed) return X70_OTA_ERROR_FORMAT;
    for (index = 0; index < (int)manifest->document.fs.n; ++index) {
        result = visit(context, manifest->document.fs.items[index].path,
                       manifest->document.fs.items[index].value);
        if (result) return result;
    }
    return 0;
}

static int release_abandoned(const struct x70_ota_slot_state *entry, int gen)
{
    return entry->gen == gen && !entry->confirmed && entry->attempts >= X70_OTA_ATTEMPTS;
}

/* How well a slot's release is proven to boot. */
static int release_trust(const struct x70_ota_slot_state *entry, int gen, int running_gen)
{
    if (entry->gen == gen && entry->confirmed) return 3;
    if (gen == running_gen) return 2;
    return release_abandoned(entry, gen) ? 0 : 1;
}

/* STATE.JSN through the caller's text buffer. A torn or missing one proves
 * nothing, as in the boot plan. */
static int state_read_in(struct x70_ota_store *store, struct x70_ota_state *state,
                         char *text, int capacity)
{
    int result;
    if (!text || capacity < (int)sizeof(struct x70_ota_state_workspace))
        return X70_OTA_ERROR_SPACE;
    result = x70_ota_state_read(store, state, (struct x70_ota_state_workspace *)text);
    return result < 0 && result != X70_OTA_ERROR_FORMAT ? result : 0;
}

/* The slot a new release replaces when both hold one: the older, unless it is
 * the better proven of the two. A release that failed must not cost the one
 * the camera went back to. Kept out of the commit's frame, which holds a whole
 * manifest while it writes. */
static __attribute__((noinline)) int replaced_slot(struct x70_ota_store *store,
                                                   int gen_a, int gen_b, int running_gen,
                                                   char *text, int capacity)
{
    struct x70_ota_state state;
    const int older = gen_a < gen_b ? 0 : 1;
    int trust[2];
    int result = state_read_in(store, &state, text, capacity);
    if (result) return result;
    trust[0] = release_trust(&state.slot[0], gen_a, running_gen);
    trust[1] = release_trust(&state.slot[1], gen_b, running_gen);
    return trust[older] > trust[!older] ? !older : older;
}

int x70_ota_release_current(struct x70_ota_store *store,
                            const struct x70_ota_manifest *a,
                            const struct x70_ota_manifest *b, int running_gen,
                            char *text, int capacity,
                            const struct x70_ota_manifest **selected)
{
    struct x70_ota_state state;
    int result;
    if (!store || !a || !b || !selected) return X70_OTA_ERROR_IO;
    *selected = 0;
    if (running_gen >= 0) {
        if (a->parsed && a->gen == running_gen) *selected = a;
        else if (b->parsed && b->gen == running_gen) *selected = b;
        if (*selected) return 1;
    }
    result = state_read_in(store, &state, text, capacity);
    if (result) return result;
    return x70_ota_manifest_select(release_abandoned(&state.slot[0], a->gen) ? 0 : a,
                                   release_abandoned(&state.slot[1], b->gen) ? 0 : b,
                                   selected);
}

int x70_ota_release_commit(struct x70_ota_store *store,
                           struct x70_ota_manifest *a, struct x70_ota_manifest *b,
                           const char *version, const char *date, const char *commit,
                           const struct x70_ota_file_entry *files, int count,
                           int running_gen, char *text, int capacity,
                           int *gen, int *slot)
{
    ota_system_manifest_t document;
    char path[X70_OTA_PATH_SIZE];
    int result, result_a, result_b, gen_a, gen_b, higher, chosen_gen, chosen_slot,
        index;
    int length;
    if (!store || !a || !b || !text || capacity <= 0 || !gen || !slot || count < 0
            || (count && !files))
        return X70_OTA_ERROR_NAME;
    if ((version && strlen(version) > 127) || (date && strlen(date) > 10) ||
        (commit && strlen(commit) > 40))
        return X70_OTA_ERROR_NAME;
    for (index = 0; index < count; ++index) {
        int prior;
        if (!files[index].path || !*files[index].path || strlen(files[index].path) > 127
                || !x70_ota_hash_valid(files[index].hash))
            return X70_OTA_ERROR_NAME;
        for (prior = 0; prior < index; ++prior)
            if (!strcmp(files[prior].path, files[index].path)) return X70_OTA_ERROR_NAME;
    }
    result_a = x70_ota_manifest_read(store, 0, a);
    result_b = x70_ota_manifest_read(store, 1, b);
    if (result_a == X70_OTA_ERROR_IO || result_b == X70_OTA_ERROR_IO)
        return X70_OTA_ERROR_IO;
    gen_a = result_a == 1 ? a->gen : -1;
    gen_b = result_b == 1 ? b->gen : -1;
    higher = gen_a > gen_b ? gen_a : gen_b;
    if (higher >= 2147483647) return X70_OTA_ERROR_STATE;
    chosen_gen = higher + 1;
    if (gen_a < 0)
        chosen_slot = 0;
    else if (gen_b < 0)
        chosen_slot = 1;
    else {
        chosen_slot = replaced_slot(store, gen_a, gen_b, running_gen, text, capacity);
        if (chosen_slot < 0) return chosen_slot;
    }
    result = manifest_path(store, chosen_slot, path, sizeof path);
    if (result) return result;
    if (count > X70_OTA_MANIFEST_FILES) return X70_OTA_ERROR_SPACE;
    memset(&document, 0, sizeof document);
    document.gen = chosen_gen;
    if (model_folder_length(store->firmware))
        memcpy(document.firmware, store->firmware, strlen(store->firmware) + 1);
    if (version && *version)
        memcpy(document.version, version, strlen(version) + 1);
    if (date && *date)
        memcpy(document.date, date, strlen(date) + 1);
    if (commit && *commit)
        memcpy(document.commit, commit, strlen(commit) + 1);
    document.fs.n = (unsigned int)count;
    for (index = 0; index < count; ++index) {
        memcpy(document.fs.items[index].path, files[index].path,
               strlen(files[index].path) + 1);
        memcpy(document.fs.items[index].value, files[index].hash,
               X70_OTA_HASH_SIZE);
    }
    length = json_write_ota_system_manifest(&document, text, capacity);
    if (length < 0) return X70_OTA_ERROR_SPACE;
    result = x70_ota_replace_buffer(store, path, text, (unsigned int)length);
    if (result < 0) return result;
    *gen = chosen_gen;
    *slot = chosen_slot;
    return 1;
}

int x70_ota_manifest_commit(struct x70_ota_store *store,
                            struct x70_ota_manifest *a, struct x70_ota_manifest *b,
                            const char *version, const char *date, const char *commit,
                            const struct x70_ota_file_entry *files, int count,
                            char *text, int capacity, int *gen, int *slot)
{
    return x70_ota_release_commit(store, a, b, version, date, commit, files, count,
                                  -1, text, capacity, gen, slot);
}

int x70_ota_store_path(struct x70_ota_store *store, const char *hash, char *path,
                       int capacity)
{
    char name[X70_OTA_NAME_SIZE], directory[X70_OTA_PATH_SIZE];
    int result;
    if (!store || !path || capacity <= 0)
        return X70_OTA_ERROR_NAME;
    result = x70_ota_hash_store_name(hash, name);
    if (result) return result;
    result = store_dir(store, directory, sizeof directory);
    if (result) return result;
    return join_path(path, capacity, directory, name);
}

static int hash_file(struct x70_ota_store *store, const char *path, void *buffer,
                     unsigned int capacity, unsigned char digest[32])
{
    const struct x70_ota_file_ops *ops = store->files;
    void *file;
    int result;
    if (!capacity) return X70_OTA_ERROR_IO;
    result = ops->open(ops->context, path, X70_OTA_OPEN_READ, &file);
    if (result < 0) return result;
    if (store->sha256->init(store->sha256->context) < 0) {
        ops->close(ops->context, file);
        return X70_OTA_ERROR_IO;
    }
    for (;;) {
        int count = ops->read(ops->context, file, buffer, capacity);
        if (count < 0) {
            ops->close(ops->context, file);
            return count;
        }
        if (!count) break;
        if (store->sha256->update(store->sha256->context, buffer, (unsigned int)count) < 0) {
            ops->close(ops->context, file);
            return X70_OTA_ERROR_IO;
        }
    }
    result = ops->close(ops->context, file);
    if (result < 0) return result;
    return store->sha256->finish(store->sha256->context, digest) < 0
        ? X70_OTA_ERROR_IO : 0;
}

int x70_ota_download_begin(struct x70_ota_store *store, const unsigned char digest[32],
                           uint32_t size, struct x70_ota_download *download,
                           void *buffer, unsigned int capacity, int *existing)
{
    char final[X70_OTA_PATH_SIZE], partial[X70_OTA_PATH_SIZE];
    uint32_t actual;
    int result, short_target = 0;
    unsigned char computed[32];
    if (!store || !store->files || !store->sha256 || !digest || !download || !buffer
            || !capacity || !existing)
        return X70_OTA_ERROR_IO;
    memset(download, 0, sizeof *download);
    download->store = store;
    x70_ota_store_name(digest, download->name);
    memcpy(download->digest, digest, sizeof download->digest);
    download->size = size;
    download->buffer = buffer;
    download->capacity = capacity;
    {
        char hash[X70_OTA_HASH_SIZE];
        int index;
        for (index = 0; index < 32; ++index) {
            hash[index * 2] = hex_digits[digest[index] >> 4];
            hash[index * 2 + 1] = hex_digits[digest[index] & 15];
        }
        hash[64] = 0;
        result = x70_ota_store_path(store, hash, final, sizeof final);
        if (result) return result;
    }
    result = store->files->size(store->files->context, final, &actual);
    if (result == 0 && actual < size && store->files->publish_blob) {
        short_target = 1;
        result = X70_OTA_ERROR_MISSING;
    }
    if (result == 0) {
        if (actual != size) return X70_OTA_ERROR_EXISTS;
        result = hash_file(store, final, buffer, capacity, computed);
        if (result < 0) return result;
        if (memcmp(computed, digest, sizeof computed)) return X70_OTA_ERROR_EXISTS;
        result = x70_ota_temporary_name(final, partial, sizeof partial);
        if (result) return result;
        result = store->files->remove(store->files->context, partial);
        if (result < 0 && result != X70_OTA_ERROR_MISSING) return result;
        download->offset = download->total = size;
        download->existing = 1;
        *existing = 1;
        return 0;
    }
    if (result != X70_OTA_ERROR_MISSING) return result;
    result = x70_ota_temporary_name(final, partial, sizeof partial);
    if (result) return result;
    result = store->files->size(store->files->context, partial, &actual);
    if (short_target && (result == X70_OTA_ERROR_MISSING || (result == 0 && actual != size)))
        return X70_OTA_ERROR_EXISTS;
    if (result == 0 && actual > size) {
        result = store->files->remove(store->files->context, partial);
        if (result < 0 && result != X70_OTA_ERROR_MISSING) return result;
        actual = 0;
    } else if (result < 0) {
        if (result != X70_OTA_ERROR_MISSING) return result;
        actual = 0;
    }
    result = store->files->open(store->files->context, partial, X70_OTA_OPEN_APPEND,
                                &download->file);
    if (result < 0) return result;
    download->open = 1;
    download->offset = download->total = actual;
    *existing = 0;
    return 0;
}

int x70_ota_download_write(struct x70_ota_download *download, const void *data,
                           unsigned int length)
{
    int result;
    if (!download || !download->open) return X70_OTA_ERROR_STATE;
    if (!length) return 0;
    if (length > download->size - download->total) return X70_OTA_ERROR_SIZE;
    result = download->store->files->write(download->store->files->context,
                                           download->file, data, length);
    if (result < 0) return result;
    download->total += length;
    return 0;
}

int x70_ota_download_finish(struct x70_ota_download *download)
{
    char final[X70_OTA_PATH_SIZE], partial[X70_OTA_PATH_SIZE];
    uint32_t actual;
    unsigned char computed[32];
    int result;
    if (!download) return X70_OTA_ERROR_IO;
    if (download->existing) return 0;
    if (!download->open) return X70_OTA_ERROR_STATE;
    {
        char hash[X70_OTA_HASH_SIZE];
        int index;
        for (index = 0; index < 32; ++index) {
            hash[index * 2] = hex_digits[download->digest[index] >> 4];
            hash[index * 2 + 1] = hex_digits[download->digest[index] & 15];
        }
        hash[64] = 0;
        result = x70_ota_store_path(download->store, hash, final, sizeof final);
        if (result) return result;
    }
    result = x70_ota_temporary_name(final, partial, sizeof partial);
    if (result) return result;
    result = download->store->files->sync(download->store->files->context,
                                          download->file);
    if (result < 0) {
        download->store->files->close(download->store->files->context, download->file);
        download->open = 0;
        download->file = 0;
        return result;
    }
    result = download->store->files->close(download->store->files->context, download->file);
    download->open = 0;
    download->file = 0;
    if (result < 0) return result;
    result = download->store->files->size(download->store->files->context, partial, &actual);
    if (result < 0) return result;
    if (actual != download->size) {
        if (actual > download->size)
            download->store->files->remove(download->store->files->context, partial);
        return X70_OTA_ERROR_INCOMPLETE;
    }
    result = hash_file(download->store, partial, download->buffer, download->capacity, computed);
    if (result < 0) return result;
    if (memcmp(computed, download->digest, sizeof computed)) {
        download->store->files->remove(download->store->files->context, partial);
        return X70_OTA_ERROR_HASH;
    }
    if (download->store->files->publish_blob)
        return download->store->files->publish_blob(download->store->files->context,
                                                     partial, final, download->size,
                                                     download->buffer, download->capacity);
    return download->store->files->rename(download->store->files->context, partial, final);
}

void x70_ota_download_abort(struct x70_ota_download *download, int remove_partial)
{
    char final[X70_OTA_PATH_SIZE], partial[X70_OTA_PATH_SIZE], hash[X70_OTA_HASH_SIZE];
    int index;
    if (!download) return;
    if (download->open) {
        download->store->files->close(download->store->files->context, download->file);
        download->open = 0;
        download->file = 0;
    }
    if (!remove_partial || download->existing) return;
    for (index = 0; index < 32; ++index) {
        hash[index * 2] = hex_digits[download->digest[index] >> 4];
        hash[index * 2 + 1] = hex_digits[download->digest[index] & 15];
    }
    hash[64] = 0;
    if (!x70_ota_store_path(download->store, hash, final, sizeof final)
            && !x70_ota_temporary_name(final, partial, sizeof partial))
        download->store->files->remove(download->store->files->context, partial);
}

static void state_defaults(struct x70_ota_state *state)
{
    memset(state, 0, sizeof *state);
    state->slot[0].gen = -1;
    state->slot[1].gen = -1;
    state->last_boot.slot = -1;
    state->last_boot.gen = -1;
}

static int state_format(struct x70_ota_state *state)
{
    state_defaults(state);
    return X70_OTA_ERROR_FORMAT;
}

int x70_ota_state_read(struct x70_ota_store *store, struct x70_ota_state *state,
                       struct x70_ota_state_workspace *workspace)
{
    char path[X70_OTA_PATH_SIZE];
    ota_state_t document;
    int result, length, index;
    if (!store || !state || !workspace) return X70_OTA_ERROR_IO;
    state_defaults(state);
    result = state_path(store, path, sizeof path);
    if (result) return result;
    result = x70_ota_recover(store, path);
    if (result == X70_OTA_ERROR_MISSING) return 0;
    if (result < 0) return result;
    result = x70_ota_file_read(store, path, workspace->text, sizeof workspace->text,
                               &length);
    if (result < 0) return result;
    if (json_parse_ota_state_with_len(workspace->text, (size_t)length,
                                      &document))
        return state_format(state);
    state->slot[0].gen = document.a.gen;
    state->slot[0].attempts = document.a.attempts;
    state->slot[0].confirmed = document.a.confirmed ? 1 : 0;
    state->slot[1].gen = document.b.gen;
    state->slot[1].attempts = document.b.attempts;
    state->slot[1].confirmed = document.b.confirmed ? 1 : 0;
    for (index = 0; index < 2; ++index)
        if (state->slot[index].confirmed && state->slot[index].gen < 0)
            return state_format(state);
    state->stage2_attempts = document.stage2.attempts;
    state->stage2_confirmed = document.stage2.confirmed ? 1 : 0;
    if (document.last_boot.result != OTA_STATE_LAST_BOOT_RESULT_UNSET) {
        const ota_state_last_boot_t *boot = &document.last_boot;
        struct x70_ota_last_boot *last = &state->last_boot;
        last->present = 1;
        last->slot = !boot->has_slot ? -1
                   : boot->slot == OTA_STATE_LAST_BOOT_SLOT_A ? 0
                   : boot->slot == OTA_STATE_LAST_BOOT_SLOT_B ? 1 : -1;
        last->gen = boot->has_gen ? boot->gen : -1;
        last->attempt = boot->attempt;
        last->stage1 = (enum x70_ota_stage1_source)boot->stage1;
        last->result = (enum x70_ota_boot_result)boot->result;
        if (boot->error.type == OTA_STATE_LAST_BOOT_ERROR_OPTION_OTA_STATE_LAST_BOOT_ERROR_OPTION_0)
            memcpy(last->error, boot->error.option_ota_state_last_boot_error_option_0,
                   sizeof last->error);
        if (boot->cycles_since_stage1.has_stage2) last->time_fields |= X70_OTA_TIME_STAGE2;
        if (boot->cycles_since_stage1.has_stage3) last->time_fields |= X70_OTA_TIME_STAGE3;
        if (boot->cycles_since_stage1.has_patch) last->time_fields |= X70_OTA_TIME_PATCH;
        if (boot->cycles_since_stage1.has_rec) last->time_fields |= X70_OTA_TIME_REC;
        last->stage2_cycles = boot->cycles_since_stage1.stage2;
        last->stage3_cycles = boot->cycles_since_stage1.stage3;
        last->patch_cycles = boot->cycles_since_stage1.patch;
        last->rec_cycles = boot->cycles_since_stage1.rec;
    }
    state->parsed = 1;
    return 1;
}

int x70_ota_state_write(struct x70_ota_store *store, const struct x70_ota_state *state)
{
    ota_state_t document;
    char path[X70_OTA_PATH_SIZE], text[X70_OTA_STATE_SIZE];
    int length, result;
    if (!store || !state) return X70_OTA_ERROR_IO;
    result = state_path(store, path, sizeof path);
    if (result) return result;
    json_defaults_ota_state(&document);
    document.a.gen = state->slot[0].gen;
    document.a.attempts = state->slot[0].attempts;
    document.a.confirmed = state->slot[0].confirmed != 0;
    document.b.gen = state->slot[1].gen;
    document.b.attempts = state->slot[1].attempts;
    document.b.confirmed = state->slot[1].confirmed != 0;
    document.stage2.attempts = state->stage2_attempts;
    document.stage2.confirmed = state->stage2_confirmed != 0;
    if (state->last_boot.present) {
        const struct x70_ota_last_boot *last = &state->last_boot;
        ota_state_last_boot_t *boot = &document.last_boot;
        if (last->slot == 0) boot->slot = OTA_STATE_LAST_BOOT_SLOT_A;
        else if (last->slot == 1) boot->slot = OTA_STATE_LAST_BOOT_SLOT_B;
        boot->has_slot = last->slot == 0 || last->slot == 1;
        boot->has_gen = boot->has_slot;
        boot->has_attempt = boot->has_slot;
        boot->gen = last->gen;
        boot->attempt = last->attempt;
        boot->stage1 = (ota_state_last_boot_stage1_t)last->stage1;
        boot->result = (ota_state_last_boot_result_t)last->result;
        if (last->error[0]) {
            boot->error.type = OTA_STATE_LAST_BOOT_ERROR_OPTION_OTA_STATE_LAST_BOOT_ERROR_OPTION_0;
            memcpy(boot->error.option_ota_state_last_boot_error_option_0,
                   last->error, sizeof last->error);
        } else {
            boot->error.type = OTA_STATE_LAST_BOOT_ERROR_OPTION_BOOL;
        }
        boot->cycles_since_stage1.has_stage2 = (last->time_fields & X70_OTA_TIME_STAGE2) != 0;
        boot->cycles_since_stage1.has_stage3 = (last->time_fields & X70_OTA_TIME_STAGE3) != 0;
        boot->cycles_since_stage1.has_patch = (last->time_fields & X70_OTA_TIME_PATCH) != 0;
        boot->cycles_since_stage1.has_rec = (last->time_fields & X70_OTA_TIME_REC) != 0;
        boot->cycles_since_stage1.stage2 = last->stage2_cycles;
        boot->cycles_since_stage1.stage3 = last->stage3_cycles;
        boot->cycles_since_stage1.patch = last->patch_cycles;
        boot->cycles_since_stage1.rec = last->rec_cycles;
    }
    length = json_write_ota_state(&document, text, sizeof text);
    if (length < 0) return X70_OTA_ERROR_SPACE;
    return x70_ota_replace_buffer(store, path, text, (unsigned int)length);
}

static int boot_already_confirmed(const struct x70_ota_state *state, int slot, int gen)
{
    const struct x70_ota_slot_state *entry = &state->slot[slot];
    const struct x70_ota_last_boot *last = &state->last_boot;
    return entry->gen == gen && entry->confirmed &&
        last->present && last->slot == slot && last->gen == gen &&
        last->attempt == entry->attempts && last->result == X70_OTA_BOOT_CONFIRMED;
}

int x70_ota_confirm(struct x70_ota_store *store, int slot, int gen, int chained,
                    uint64_t rec_cycles, const struct x70_ota_last_boot *boot,
                    struct x70_ota_state_workspace *workspace)
{
    struct x70_ota_state state;
    struct x70_ota_slot_state *entry;
    int result;
    if (!store || !workspace || (slot != 0 && slot != 1) || gen < 0)
        return X70_OTA_ERROR_NAME;
    result = x70_ota_state_read(store, &state, workspace);
    if (result == X70_OTA_ERROR_IO) return result;
    /* A healthy boot of a release already confirmed keeps its stored record.
     * New times alone are not worth the write: over a camera's own storage
     * requests a replace costs seconds of SD card time after every start. A
     * record with times is kept only while it names this boot's stage 1 and
     * carries no note about an earlier boot. */
    if (store->reuse_confirmed_boot && !chained &&
        boot_already_confirmed(&state, slot, gen) &&
        (rec_cycles == X70_OTA_CYCLES_UNMEASURED ||
         (boot && state.last_boot.stage1 == boot->stage1 &&
          !state.last_boot.error[0])))
        return 0;
    entry = &state.slot[slot];
    if (entry->gen != gen) {
        entry->gen = gen;
        if (entry->attempts < 1) entry->attempts = 1;
    }
    entry->confirmed = 1;
    if (chained) state.stage2_confirmed = 1;
    /* The boot stages record a boot as running only for an unconfirmed
     * release; otherwise this is the boot's first record. */
    if (boot && !(state.last_boot.present && state.last_boot.slot == slot &&
                  state.last_boot.gen == gen &&
                  state.last_boot.result == X70_OTA_BOOT_RUNNING)) {
        state.last_boot = *boot;
        state.last_boot.present = 1;
        state.last_boot.slot = slot;
        state.last_boot.gen = gen;
        state.last_boot.attempt = entry->attempts;
        state.last_boot.error[0] = 0;
    }
    if (state.last_boot.present && state.last_boot.slot == slot &&
        state.last_boot.gen == gen) {
        state.last_boot.result = X70_OTA_BOOT_CONFIRMED;
        /* The error stays: only a note that the boot before this one was
         * abandoned can be there, and the next boot replaces it. */
        if (rec_cycles != X70_OTA_CYCLES_UNMEASURED) {
            state.last_boot.rec_cycles = rec_cycles;
            state.last_boot.time_fields |= X70_OTA_TIME_REC;
        }
    }
    return x70_ota_state_write(store, &state);
}

static int extension_name(const char *path, const char *extension, char *out, int capacity)
{
    int length = path ? (int)strlen(path) : 0;
    int base, index;
    if (!path || length < 1 || length + 1 > capacity || !extension || strlen(extension) != 3)
        return X70_OTA_ERROR_NAME;
    for (base = length; base > 0 && path[base - 1] != '/' && path[base - 1] != '.'; --base)
        ;
    if (base > 0 && path[base - 1] == '.') --base;
    else base = length;
    if (base < 1 || base + 4 >= capacity) return X70_OTA_ERROR_SPACE;
    memcpy(out, path, (unsigned int)base);
    out[base] = '.';
    for (index = 0; index < 3; ++index) out[base + 1 + index] = extension[index];
    out[base + 4] = 0;
    return 0;
}

struct copy_source {
    const struct x70_ota_file_ops *ops;
    void *file;
    unsigned char buffer[256];
    uint32_t remaining;
};

static int copy_write(struct x70_ota_output *output, void *context)
{
    struct copy_source *source = context;
    while (source->remaining) {
        unsigned int wanted = source->remaining < sizeof source->buffer
            ? source->remaining : (unsigned int)sizeof source->buffer;
        int count = source->ops->read(source->ops->context, source->file, source->buffer,
                                      wanted);
        if (count <= 0 || (unsigned int)count > wanted) return X70_OTA_ERROR_IO;
        if (x70_ota_output_write(output, source->buffer, (unsigned int)count) < 0)
            return output->error;
        source->remaining -= (uint32_t)count;
    }
    return 0;
}

static int promote_stage2(struct x70_ota_store *store, const char *bin_path,
                          const char *new_path)
{
    struct copy_source source;
    uint32_t size;
    int result;
    result = store->files->size(store->files->context, new_path, &size);
    if (result < 0) return result;
    result = store->files->open(store->files->context, new_path, X70_OTA_OPEN_READ,
                                &source.file);
    if (result < 0) return result;
    source.ops = store->files;
    source.remaining = size;
    result = x70_ota_replace(store, bin_path, copy_write, &source);
    store->files->close(store->files->context, source.file);
    return result;
}

int x70_ota_stage2_plan(struct x70_ota_store *store, const char *bin_path,
                        const char *new_path, int chained,
                        struct x70_ota_state_workspace *workspace,
                        struct x70_ota_boot_plan *plan)
{
    struct x70_ota_state state;
    char derived[X70_OTA_PATH_SIZE];
    uint32_t size;
    int result;
    if (!store || !workspace || !plan) return X70_OTA_ERROR_IO;
    memset(plan, 0, sizeof *plan);
    plan->gen = -1;
    plan->slot = -1;
    result = x70_ota_state_read(store, &state, workspace);
    if (result == X70_OTA_ERROR_IO) return result;
    plan->stage2_attempts = state.stage2_attempts;
    if (chained || !bin_path) return 0;
    if (!new_path) {
        result = extension_name(bin_path, "NEW", derived, sizeof derived);
        if (result) return result;
        new_path = derived;
    }
    result = store->files->size(store->files->context, new_path, &size);
    if (result == X70_OTA_ERROR_MISSING) return 0;
    if (result < 0) return result;
    if (state.stage2_confirmed) {
        result = promote_stage2(store, bin_path, new_path);
        if (result < 0) {
            plan->stage2_error = result;
            return 0;
        }
        state.stage2_attempts = 0;
        state.stage2_confirmed = 0;
        result = x70_ota_state_write(store, &state);
        if (result < 0) {
            plan->stage2_error = result;
            return 0;
        }
        result = store->files->remove(store->files->context, new_path);
        if (result < 0 && result != X70_OTA_ERROR_MISSING) plan->stage2_error = result;
        plan->stage2_attempts = 0;
        return 0;
    }
    if (state.stage2_attempts >= X70_OTA_ATTEMPTS) {
        state.stage2_attempts = 0;
        state.stage2_confirmed = 0;
        result = x70_ota_state_write(store, &state);
        if (result < 0) {
            plan->stage2_error = result;
            return 0;
        }
        result = store->files->remove(store->files->context, new_path);
        if (result < 0 && result != X70_OTA_ERROR_MISSING) plan->stage2_error = result;
        plan->stage2_attempts = 0;
        return 0;
    }
    state.stage2_attempts++;
    state.stage2_confirmed = 0;
    result = x70_ota_state_write(store, &state);
    if (result < 0) {
        plan->stage2_error = result;
        return 0;
    }
    plan->stage2_action = X70_OTA_STAGE2_CHAIN;
    plan->stage2_attempts = state.stage2_attempts;
    return 0;
}

#define LAST_ATTEMPT "\nlast attempt: "

/* The no-release record replaces the record of the attempt that exhausted
 * the release, so it carries that attempt's result, the last boot mark it
 * passed and the first line of its error. An earlier no-release record's
 * line is kept as it is. */
static void describe_last_attempt(struct fm_boot_message *message,
                                  struct x70_ota_last_boot *last)
{
    char *line;
    if (!last->present) return;
    last->error[sizeof last->error - 1] = 0;
    if (last->result == X70_OTA_BOOT_NO_RELEASE) {
        for (line = last->error; *line; ++line)
            if (!strncmp(line, LAST_ATTEMPT, sizeof LAST_ATTEMPT - 1u)) {
                fm_boot_message_text(message, line);
                break;
            }
        return;
    }
    fm_boot_message_text(message, LAST_ATTEMPT);
    fm_boot_message_text(message,
        last->result == X70_OTA_BOOT_RUNNING ? "ended before REC"
        : last->result == X70_OTA_BOOT_PATCH_REFUSED ? "patch refused"
        : last->result == X70_OTA_BOOT_PATCH_INCOMPLETE ? "patch incomplete"
        : "confirmed");
    fm_boot_message_text(message,
        last->time_fields & X70_OTA_TIME_REC ? ", reached REC"
        : last->time_fields & X70_OTA_TIME_PATCH ? ", reached the patch"
        : last->time_fields & X70_OTA_TIME_STAGE3 ? ", reached stage 3"
        : ", reached stage 2");
    line = strchr(last->error, '\n');
    if (line) *line = 0;
    if (last->error[0]) {
        fm_boot_message_text(message, ": ");
        fm_boot_message_text(message, last->error);
    }
}

int x70_ota_boot_plan(struct x70_ota_store *store, struct x70_ota_manifest *a,
                      struct x70_ota_manifest *b,
                      struct x70_ota_state_workspace *workspace,
                      const char *bin_path, const char *new_path, int chained,
                      const struct x70_ota_last_boot *boot,
                      struct x70_ota_boot_plan *plan)
{
    struct x70_ota_state state;
    struct x70_ota_slot_state *entry;
    const struct x70_ota_manifest *selected;
    int result, index, abandoned_boot;
    if (!store || !a || !b || !workspace || !plan) return X70_OTA_ERROR_IO;
    memset(plan, 0, sizeof *plan);
    plan->gen = -1;
    plan->slot = -1;
    if (bin_path && !chained) {
        result = x70_ota_stage2_plan(store, bin_path, new_path, chained, workspace, plan);
        if (result < 0) return result;
        if (plan->stage2_action == X70_OTA_STAGE2_CHAIN) return 0;
    }
    result = x70_ota_manifest_read(store, 0, a);
    if (result < 0) a->parsed = 0;
    result = x70_ota_manifest_read(store, 1, b);
    if (result < 0) b->parsed = 0;
    result = x70_ota_state_read(store, &state, workspace);
    if (result == X70_OTA_ERROR_IO) return result;
    if (!bin_path || chained)
        plan->stage2_attempts = state.stage2_attempts;
    /* A previous boot still marked running never reached REC (the resident
     * part restarted the camera, or power was lost): say so in this boot's
     * record, which replaces it. */
    abandoned_boot = state.last_boot.present
        && state.last_boot.result == X70_OTA_BOOT_RUNNING;
    selected = 0;
    for (index = 0; index < 2; ++index) {
        const struct x70_ota_manifest *candidate = index == 0 ? a : b;
        const struct x70_ota_slot_state *slot = &state.slot[index];
        int abandoned;
        if (!candidate->parsed) continue;
        abandoned = slot->gen == candidate->gen && !slot->confirmed
            && slot->attempts >= X70_OTA_ATTEMPTS;
        if (abandoned) continue;
        if (!selected || candidate->gen > selected->gen)
            selected = candidate;
    }
    if (!selected) {
        if (boot) {
            struct fm_boot_message message;
            int named = 0;
            fm_boot_message_begin(&message, "no release: ");
            for (index = 0; index < 2; ++index) {
                const struct x70_ota_manifest *manifest = index == 0 ? a : b;
                if (!manifest->parsed || manifest->gen < 0) continue;
                if (named) fm_boot_message_text(&message, " and ");
                fm_boot_message_text(&message, index == 0 ? "A gen " : "B gen ");
                fm_boot_message_u32(&message, (uint32_t)manifest->gen);
                fm_boot_message_text(&message, " failed twice");
                named = 1;
            }
            if (!named) fm_boot_message_text(&message, "A.JSN and B.JSN missing or invalid");
            describe_last_attempt(&message, &state.last_boot);
            state.last_boot = *boot;
            state.last_boot.present = 1;
            state.last_boot.slot = -1;
            state.last_boot.gen = -1;
            state.last_boot.result = X70_OTA_BOOT_NO_RELEASE;
            memcpy(state.last_boot.error, message.text, sizeof message.text);
            return x70_ota_state_write(store, &state);
        }
        return 0;
    }
    entry = &state.slot[selected->slot];
    if (store->reuse_confirmed_boot && boot &&
        boot_already_confirmed(&state, selected->slot, selected->gen) &&
        state.last_boot.stage1 == boot->stage1 && !state.last_boot.error[0]) {
        plan->gen = selected->gen;
        plan->slot = selected->slot;
        plan->release_attempts = entry->attempts;
        return 0;
    }
    if (entry->gen == selected->gen) {
        if (!entry->confirmed) {
            entry->attempts++;
        }
    } else {
        entry->gen = selected->gen;
        entry->attempts = 1;
        entry->confirmed = 0;
    }
    plan->gen = selected->gen;
    plan->slot = selected->slot;
    plan->release_attempts = entry->attempts;
    /* A confirmed release counts no attempt, so nothing here needs the card:
     * the boot stays free of writes until REC, where the confirmation writes
     * this boot's record. A record still marked running is replaced now, so
     * its boot is reported as abandoned. */
    if (entry->confirmed && !abandoned_boot) return 0;
    if (boot) {
        state.last_boot = *boot;
        state.last_boot.present = 1;
        state.last_boot.slot = selected->slot;
        state.last_boot.gen = selected->gen;
        state.last_boot.attempt = entry->attempts;
        state.last_boot.result = X70_OTA_BOOT_RUNNING;
        state.last_boot.error[0] = 0;
        if (abandoned_boot)
            copy_text(state.last_boot.error, sizeof state.last_boot.error,
                      "previous boot ended before REC");
    }
    result = x70_ota_state_write(store, &state);
    if (result < 0) {
        plan->gen = plan->slot = -1;
        plan->release_attempts = 0;
    }
    return result;
}

static int root_add(struct x70_ota_sweep *sweep, const char *name)
{
    unsigned int index;
    for (index = 0; index < sweep->root_count; ++index)
        if (same_name(sweep->roots[index].name, name)) return 0;
    if (sweep->root_count >= sweep->root_capacity) return X70_OTA_ERROR_SPACE;
    copy_text(sweep->roots[sweep->root_count].name, X70_OTA_NAME_SIZE, name);
    ++sweep->root_count;
    return 0;
}

struct root_context {
    struct x70_ota_sweep *sweep;
};

static int add_manifest_root(void *context, const char *path, const char *hash)
{
    struct root_context *roots = context;
    char name[X70_OTA_NAME_SIZE];
    (void)path;
    if (x70_ota_hash_store_name(hash, name)) return X70_OTA_ERROR_FORMAT;
    return root_add(roots->sweep, name);
}

static int root_has_exact(const struct x70_ota_sweep *sweep, const char *name)
{
    unsigned int index;
    for (index = 0; index < sweep->root_count; ++index)
        if (same_name(sweep->roots[index].name, name)) return 1;
    return 0;
}

static int root_has_prefix(const struct x70_ota_sweep *sweep, const char *name)
{
    unsigned int index;
    int position;
    for (index = 0; index < sweep->root_count; ++index) {
        int match = 1;
        for (position = 0; position < 11; ++position)
            if (upper(sweep->roots[index].name[position]) != upper(name[position])) {
                match = 0;
                break;
            }
        if (match) return 1;
    }
    return 0;
}

static int collect_firmware(struct x70_ota_sweep *sweep, const char *directory)
{
    char path[X70_OTA_PATH_SIZE];
    struct root_context roots;
    int slot, result;
    roots.sweep = sweep;
    result = join_path(path, sizeof path, directory, "STATE.JSN");
    if (result) return result;
    result = x70_ota_recover(sweep->store, path);
    if (result < 0 && result != X70_OTA_ERROR_MISSING) return result;
    for (slot = 0; slot < 2; ++slot) {
        result = join_path(path, sizeof path, directory, slot == 0 ? "A.JSN" : "B.JSN");
        if (result) return result;
        result = manifest_read_at(sweep->store, path, slot, sweep->scratch);
        if (result == X70_OTA_ERROR_MISSING) continue;
        if (result < 0) return result;
        result = x70_ota_manifest_files(sweep->scratch, add_manifest_root, &roots);
        if (result) return result;
    }
    return 0;
}

static int list_entries(struct x70_ota_sweep *sweep, const char *path, int *count)
{
    int result = sweep->store->files->list(sweep->store->files->context, path,
                                           sweep->entries, sweep->entry_capacity);
    if (result < 0) return result;
    if ((unsigned int)result > sweep->entry_capacity) return X70_OTA_ERROR_SPACE;
    *count = result;
    return 0;
}

int x70_ota_sweep(struct x70_ota_sweep *sweep)
{
    char system[X70_OTA_PATH_SIZE], directory[X70_OTA_PATH_SIZE], store[X70_OTA_PATH_SIZE];
    char path[X70_OTA_PATH_SIZE];
    unsigned int index;
    int count, result;
    if (!sweep || !sweep->store || !sweep->scratch || !sweep->roots || !sweep->root_capacity
            || !sweep->entries || !sweep->entry_capacity
            || (sweep->pending_count && !sweep->pending))
        return X70_OTA_ERROR_IO;
    sweep->root_count = 0;
    sweep->removed = 0;
    sweep->error = 0;
    result = system_dir(sweep->store, system, sizeof system);
    if (result) return result;
    result = list_entries(sweep, system, &count);
    if (result == X70_OTA_ERROR_MISSING) return 0;
    if (result < 0) return result;
    for (index = 0; index < (unsigned int)count; ++index) {
        if (!sweep->entries[index].directory) continue;
        result = join_path(directory, sizeof directory, system, sweep->entries[index].name);
        if (result) return result;
        result = collect_firmware(sweep, directory);
        if (result) return result;
    }
    for (index = 0; index < sweep->pending_count; ++index) {
        char name[X70_OTA_NAME_SIZE];
        if (!sweep->pending[index].hash
                || x70_ota_hash_store_name(sweep->pending[index].hash, name))
            return X70_OTA_ERROR_FORMAT;
        result = root_add(sweep, name);
        if (result) return result;
    }
    result = store_dir(sweep->store, store, sizeof store);
    if (result) return result;
    result = list_entries(sweep, store, &count);
    if (result == X70_OTA_ERROR_MISSING) return 0;
    if (result < 0) return result;
    for (index = 0; index < (unsigned int)count; ++index) {
        const char *name = sweep->entries[index].name;
        int remove = 0;
        int length;
        if (sweep->entries[index].directory) continue;
        if (x70_ota_store_name_valid(name))
            remove = !root_has_exact(sweep, name);
        else if (x70_ota_partial_name_valid(name))
            remove = !root_has_prefix(sweep, name);
        else {
            length = (int)strlen(name);
            remove = length > 0 && name[length - 1] == '~';
        }
        if (!remove) continue;
        result = join_path(path, sizeof path, store, name);
        if (result) return result;
        result = sweep->store->files->remove(sweep->store->files->context, path);
        if (result < 0 && result != X70_OTA_ERROR_MISSING) {
            sweep->error = result;
            return result;
        }
        ++sweep->removed;
    }
    return 0;
}
