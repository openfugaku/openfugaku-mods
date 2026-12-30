/* Publish a flat, verified artifact tree. The Ninja workspace owns the lease. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#else
#define _GNU_SOURCE  /* copy_file_range */
#endif
#define _POSIX_C_SOURCE 200809L

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __APPLE__
#include <sys/clonefile.h>
#else
#include <sys/ioctl.h>
#include <linux/fs.h>
#endif

static bool safe_member(const char *name)
{
    if (!*name || !strcmp(name, ".") || !strcmp(name, ".."))
        return false;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p)
        if (*p == '/' || *p < 0x20 || *p == 0x7f)
            return false;
    return true;
}

static bool absolute_path(const char *path)
{
    return path[0] == '/' && path[strlen(path) - 1] != '/';
}

static char *join(const char *directory, const char *name)
{
    size_t length = strlen(directory) + strlen(name) + 2;
    char *path = malloc(length);
    if (path)
        snprintf(path, length, "%s/%s", directory, name);
    return path;
}

static const char *basename_of(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static int compare_names(const void *left, const void *right)
{
    return strcmp(*(char *const *)left, *(char *const *)right);
}

static bool owned_file(const struct stat *info)
{
    return S_ISREG(info->st_mode) && info->st_nlink == 1 && info->st_uid == geteuid();
}

static bool directory_matches(int source, char *const *members, size_t count)
{
    int fd = dup(source);
    if (fd < 0)
        return false;
    DIR *dir = fdopendir(fd);
    if (!dir) {
        close(fd);
        return false;
    }
    size_t found = 0;
    bool ok = true;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            ok = !errno && found == count;
            break;
        }
        char *name = entry->d_name;
        if (!strcmp(name, ".") || !strcmp(name, ".."))
            continue;
        struct stat info;
        if (!bsearch(&name, members, count, sizeof *members, compare_names) ||
            fstatat(source, name, &info, AT_SYMLINK_NOFOLLOW) || !owned_file(&info)) {
            ok = false;
            break;
        }
        ++found;
    }
    closedir(dir);
    if (!ok)
        errno = EINVAL;
    return ok;
}

static bool replaceable(int directory, const char *name, bool alias)
{
    struct stat info;
    if (fstatat(directory, name, &info, AT_SYMLINK_NOFOLLOW))
        return errno == ENOENT;
    if (S_ISREG(info.st_mode) || (alias && S_ISLNK(info.st_mode)))
        return true;
    errno = EINVAL;
    return false;
}

#ifndef __APPLE__
/* Share the source's blocks where the filesystem can (btrfs, XFS: a reflink,
 * as APFS's clone on macOS), so publishing a member costs no space. Elsewhere
 * copy_file_range copies in the kernel, and plain reads and writes remain the
 * fallback where it is refused. */
static bool copy_file(int source, int output)
{
    if (!ioctl(output, FICLONE, source))
        return true;
    for (bool first = true;; first = false) {
        ssize_t n = copy_file_range(source, NULL, output, NULL, 1 << 30, 0);
        if (n < 0 && errno == EINTR)
            continue;
        if (!n)
            return true;
        if (n > 0)
            continue;
        if (!first || (errno != EXDEV && errno != EINVAL && errno != ENOSYS && errno != EOPNOTSUPP))
            return false;
        break;
    }
    char buffer[64 * 1024];
    for (;;) {
        ssize_t n = read(source, buffer, sizeof buffer);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return n == 0;
        for (ssize_t offset = 0; offset < n;) {
            ssize_t written = write(output, buffer + offset, (size_t)(n - offset));
            if (written < 0 && errno == EINTR)
                continue;
            if (written <= 0) {
                if (!written)
                    errno = EIO;
                return false;
            }
            offset += written;
        }
    }
}
#endif

static bool clone_member(int source, int stage, const char *name)
{
    int in = openat(source, name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (in < 0)
        return false;
    int out = -1;
    struct stat info;
    bool ok = false;
    if (fstat(in, &info))
        goto end;
    if (!owned_file(&info)) {
        errno = EINVAL;
        goto end;
    }
#ifdef __APPLE__
    /* APFS clone only; the validated descriptor cannot name a symlink. */
    if (fclonefileat(in, stage, name, 0))
        goto end;
    out = openat(stage, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
#else
    out = openat(stage, name, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (out >= 0 && !copy_file(in, out))
        goto end;
#endif
    /* A clone inherits its source mtime. Stamp the new Ninja output. */
    if (out >= 0 && !futimens(out, NULL) && !fchmod(out, info.st_mode & 0555))
        ok = true;
end:
    {
        int error = errno;
        if (out >= 0 && close(out) && ok) {
            ok = false;
            error = errno;
        }
        close(in);
        errno = error;
        return ok;
    }
}

static size_t utf8_length(const unsigned char *p)
{
    if (p[0] >= 0xc2 && p[0] <= 0xdf && p[1] >= 0x80 && p[1] <= 0xbf)
        return 2;
    if (p[0] >= 0xe0 && p[0] <= 0xef &&
        p[1] >= (p[0] == 0xe0 ? 0xa0 : 0x80) && p[1] <= (p[0] == 0xed ? 0x9f : 0xbf) &&
        p[2] >= 0x80 && p[2] <= 0xbf)
        return 3;
    if (p[0] >= 0xf0 && p[0] <= 0xf4 &&
        p[1] >= (p[0] == 0xf0 ? 0x90 : 0x80) && p[1] <= (p[0] == 0xf4 ? 0x8f : 0xbf) &&
        p[2] >= 0x80 && p[2] <= 0xbf && p[3] >= 0x80 && p[3] <= 0xbf)
        return 4;
    return 0;
}

struct sha256 {
    uint32_t state[8];
    uint64_t size;
    unsigned char block[64];
    size_t used;
};

static uint32_t rotate_right(uint32_t value, unsigned bits)
{
    return (value >> bits) | (value << (32 - bits));
}

static void sha256_block(struct sha256 *hash, const unsigned char *block)
{
    static const uint32_t constants[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
    };
    uint32_t words[64];
    for (size_t i = 0; i < 16; ++i)
        words[i] = (uint32_t)block[4 * i] << 24 | (uint32_t)block[4 * i + 1] << 16 |
                   (uint32_t)block[4 * i + 2] << 8 | block[4 * i + 3];
    for (size_t i = 16; i < 64; ++i) {
        uint32_t s0 = rotate_right(words[i - 15], 7) ^ rotate_right(words[i - 15], 18) ^ (words[i - 15] >> 3);
        uint32_t s1 = rotate_right(words[i - 2], 17) ^ rotate_right(words[i - 2], 19) ^ (words[i - 2] >> 10);
        words[i] = words[i - 16] + s0 + words[i - 7] + s1;
    }
    uint32_t a = hash->state[0], b = hash->state[1], c = hash->state[2], d = hash->state[3];
    uint32_t e = hash->state[4], f = hash->state[5], g = hash->state[6], h = hash->state[7];
    for (size_t i = 0; i < 64; ++i) {
        uint32_t choose = (e & f) ^ (~e & g);
        uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        uint32_t first = h + (rotate_right(e, 6) ^ rotate_right(e, 11) ^ rotate_right(e, 25)) +
                         choose + constants[i] + words[i];
        uint32_t second = (rotate_right(a, 2) ^ rotate_right(a, 13) ^ rotate_right(a, 22)) + majority;
        h = g; g = f; f = e; e = d + first; d = c; c = b; b = a; a = first + second;
    }
    hash->state[0] += a; hash->state[1] += b; hash->state[2] += c; hash->state[3] += d;
    hash->state[4] += e; hash->state[5] += f; hash->state[6] += g; hash->state[7] += h;
}

static void sha256_init(struct sha256 *hash)
{
    static const uint32_t initial[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    };
    memcpy(hash->state, initial, sizeof initial);
    hash->size = 0;
    hash->used = 0;
}

static void sha256_update(struct sha256 *hash, const void *data, size_t length)
{
    const unsigned char *bytes = data;
    hash->size += length;
    while (length) {
        size_t room = sizeof hash->block - hash->used;
        size_t take = length < room ? length : room;
        memcpy(hash->block + hash->used, bytes, take);
        hash->used += take;
        bytes += take;
        length -= take;
        if (hash->used == sizeof hash->block) {
            sha256_block(hash, hash->block);
            hash->used = 0;
        }
    }
}

static void sha256_final(struct sha256 *hash, unsigned char out[32])
{
    uint64_t bits = hash->size * 8;
    unsigned char padding[72] = {0x80};
    sha256_update(hash, padding, hash->used < 56 ? 56 - hash->used : 120 - hash->used);
    for (size_t i = 0; i < 8; ++i)
        padding[i] = (unsigned char)(bits >> (56 - 8 * i));
    sha256_update(hash, padding, 8);
    for (size_t i = 0; i < 8; ++i) {
        out[4 * i] = (unsigned char)(hash->state[i] >> 24);
        out[4 * i + 1] = (unsigned char)(hash->state[i] >> 16);
        out[4 * i + 2] = (unsigned char)(hash->state[i] >> 8);
        out[4 * i + 3] = (unsigned char)hash->state[i];
    }
}

/* Name a generation by what it publishes: sorted member names and contents. */
static bool member_digest(int source, char *const *members, size_t count, char name[33])
{
    struct sha256 hash;
    sha256_init(&hash);
    for (size_t i = 0; i < count; ++i) {
        sha256_update(&hash, members[i], strlen(members[i]));
        static const unsigned char separator = 0;
        sha256_update(&hash, &separator, 1);
        int file = openat(source, members[i], O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        if (file < 0)
            return false;
        char buffer[64 * 1024];
        for (;;) {
            ssize_t n = read(file, buffer, sizeof buffer);
            if (n < 0 && errno == EINTR)
                continue;
            if (n < 0) {
                close(file);
                return false;
            }
            if (!n)
                break;
            sha256_update(&hash, buffer, (size_t)n);
        }
        if (close(file))
            return false;
    }
    unsigned char out[32];
    sha256_final(&hash, out);
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < 16; ++i) {
        name[2 * i] = digits[out[i] >> 4];
        name[2 * i + 1] = digits[out[i] & 15];
    }
    name[32] = '\0';
    return true;
}

static char *relative_path(const char *from, const char *to)
{
    char *base = realpath(from, NULL);
    char *target = realpath(to, NULL);
    if (!base || !target) {
        free(base);
        free(target);
        return NULL;
    }
    size_t common = 0;
    while (base[common] && base[common] == target[common])
        ++common;
    size_t slash;
    if (base[common] == '\0' && (target[common] == '\0' || target[common] == '/')) {
        /* The base is a whole prefix; its end is the component boundary. */
        slash = common;
    } else {
        slash = common;
        while (slash > 0 && base[slash] != '/')
            --slash;
    }
    /* Each component base still names after the boundary is one parent. */
    size_t ups = base[slash] == '/' && base[slash + 1] != '\0';
    if (ups)
        for (const char *at = base + slash + 1; *at; ++at)
            ups += *at == '/';
    const char *suffix = target + slash + (target[slash] == '/');
    if (!*suffix)
        suffix = ".";
    char *result = malloc(ups * 3 + strlen(suffix) + 1);
    if (result) {
        char *at = result;
        for (size_t index = 0; index < ups; ++index) {
            memcpy(at, "../", 3);
            at += 3;
        }
        strcpy(at, suffix);
    }
    free(base);
    free(target);
    return result;
}

static bool write_pointer(int fd, const char *generation)
{
    FILE *stream = fdopen(fd, "w");
    if (!stream) {
        close(fd);
        return false;
    }
    fputs("{\"generation\": \"", stream);
    const unsigned char *p = (const unsigned char *)generation;
    while (*p) {
        if (*p < 0x20 || *p == 0x7f) {
            fprintf(stream, "\\u%04x", (unsigned)*p++);
        } else if (*p < 0x80) {
            if (*p == '"' || *p == '\\')
                fputc('\\', stream);
            fputc(*p++, stream);
        } else {
            size_t length = utf8_length(p);
            if (length) {
                fwrite(p, 1, length, stream);
                p += length;
            } else {
                /* Python's filesystem decoder round-trips non-UTF-8 names. */
                fprintf(stream, "\\udc%02x", (unsigned)*p++);
            }
        }
    }
    fputs("\"}\n", stream);
    bool ok = !ferror(stream);
    return fclose(stream) == 0 && ok;
}

static void remove_stage(const char *path, int fd, char *const *members, size_t count)
{
    if (fd >= 0) {
        /* Failed publication can leave a sealed private directory. */
        fchmod(fd, 0700);
        for (size_t i = 0; i < count; ++i)
            unlinkat(fd, members[i], 0);
    }
    rmdir(path);
}

static bool publish(const char *result, const char *generations, const char *current, const char *verified,
                    char *const *members, size_t count)
{
    const char *result_name = basename_of(result);
    size_t parent_length = (size_t)(result_name - result - 1);
    char *result_parent = strndup(result, parent_length ? parent_length : 1);
    char *stage = NULL, *generation = NULL, *aliases = NULL, *pointer = NULL;
    bool own_stage = false, own_aliases = false, own_pointer = false;
    int stage_fd = -1, aliases_fd = -1;
    enum { SOURCE, GENERATIONS, CURRENT, RESULT, DIRS };
    int dirs[DIRS] = {-1, -1, -1, -1};
    struct stat stat_dirs[DIRS];
    const char *paths[DIRS] = {verified, generations, current, result_parent};
    const char *phase = "allocate publication paths";
    bool ok = false;
    if (!result_parent)
        goto end;
    for (size_t i = 0; i < DIRS; ++i) {
        phase = paths[i];
        dirs[i] = open(paths[i], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (dirs[i] < 0 || fstat(dirs[i], &stat_dirs[i]))
            goto end;
        for (size_t j = 0; j < i; ++j) {
            if (stat_dirs[i].st_dev == stat_dirs[j].st_dev && stat_dirs[i].st_ino == stat_dirs[j].st_ino) {
                phase = "publication directories must be distinct";
                errno = EINVAL;
                goto end;
            }
        }
    }
    phase = "verified directory does not match declared members";
    if (stat_dirs[SOURCE].st_uid != geteuid()) {
        errno = EINVAL;
        goto end;
    }
    if (!directory_matches(dirs[SOURCE], members, count))
        goto end;
    phase = result;
    if (!replaceable(dirs[RESULT], result_name, false))
        goto end;
    for (size_t i = 0; i < count; ++i) {
        phase = members[i];
        if (!replaceable(dirs[CURRENT], members[i], true))
            goto end;
    }

    phase = "hash verified members";
    char digest_name[33];
    if (!member_digest(dirs[SOURCE], members, count, digest_name))
        goto end;
    /* A damaged earlier generation keeps its name and readers; publish the
     * same content under the next free name instead of replacing it. */
    char generation_name[64];
    bool reuse = false;
    for (unsigned suffix = 0;; ++suffix) {
        if (suffix)
            snprintf(generation_name, sizeof generation_name, "%s-%u", digest_name, suffix);
        else
            snprintf(generation_name, sizeof generation_name, "%s", digest_name);
        struct stat existing;
        if (fstatat(dirs[GENERATIONS], generation_name, &existing, AT_SYMLINK_NOFOLLOW)) {
            if (errno != ENOENT)
                goto end;
            break;
        }
        int existing_fd = -1;
        if (S_ISDIR(existing.st_mode) && !(existing.st_mode & 0222))
            existing_fd = openat(dirs[GENERATIONS], generation_name,
                                 O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        bool matches = existing_fd >= 0 && directory_matches(existing_fd, members, count);
        if (existing_fd >= 0)
            close(existing_fd);
        if (matches) {
            reuse = true;
            break;
        }
        if (suffix >= 64) {
            errno = EEXIST;
            goto end;
        }
    }
    generation = join(generations, generation_name);
    if (!generation)
        goto end;

    phase = "create private publication staging";
    aliases = join(current, ".aliases-XXXXXX");
    pointer = join(result_parent, ".ninja-result-XXXXXX");
    if (!aliases || !pointer || !mkdtemp(aliases))
        goto end;
    own_aliases = true;
    aliases_fd = open(aliases, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (aliases_fd < 0)
        goto end;
    const char *stage_name = NULL;
    if (!reuse) {
        stage = join(generations, ".staged-XXXXXX");
        if (!stage || !mkdtemp(stage))
            goto end;
        own_stage = true;
        stage_fd = open(stage, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (stage_fd < 0)
            goto end;
        stage_name = basename_of(stage);
        for (size_t i = 0; i < count; ++i) {
            phase = members[i];
            if (!clone_member(dirs[SOURCE], stage_fd, members[i]))
                goto end;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        phase = members[i];
        char *target = join(generation, members[i]);
        if (!target)
            goto end;
        int status = symlinkat(target, aliases_fd, members[i]);
        free(target);
        if (status)
            goto end;
    }
    phase = "prepare generation pointer";
    int fd = mkstemp(pointer);
    if (fd < 0)
        goto end;
    own_pointer = true;
    /* The pointer is relative to its own directory, so the same result reads
     * from any checkout without recording that checkout's path. */
    char *relative = relative_path(result_parent, generations);
    char *recorded = relative ? join(relative, generation_name) : NULL;
    free(relative);
    bool pointer_written = recorded && write_pointer(fd, recorded);
    free(recorded);
    if (!pointer_written)
        goto end;

    if (!reuse) {
        phase = "publish immutable generation";
        if (renameat(dirs[GENERATIONS], stage_name, dirs[GENERATIONS], generation_name))
            goto end;
        own_stage = false;
        /* macOS needs write permission on a directory to rename it, so seal
         * it only after it has its generation name. */
        phase = "seal immutable generation";
        if (fchmod(stage_fd, 0500))
            goto end;
    }
    /* Each alias is atomic. Keep the old public pointer until every member
     * is in place; an interrupted publication leaves old generations valid. */
    for (size_t i = 0; i < count; ++i) {
        phase = members[i];
        if (renameat(aliases_fd, members[i], dirs[CURRENT], members[i]))
            goto end;
    }
    phase = result;
    if (renameat(dirs[RESULT], basename_of(pointer), dirs[RESULT], result_name))
        goto end;
    own_pointer = false;
    ok = true;
end:
    if (!ok)
        fprintf(stderr, "Ninja publication: %s: %s\n", phase, strerror(errno));
    if (own_pointer)
        unlink(pointer);
    if (own_aliases)
        remove_stage(aliases, aliases_fd, members, count);
    if (own_stage)
        remove_stage(stage, stage_fd, members, count);
    if (stage_fd >= 0)
        close(stage_fd);
    if (aliases_fd >= 0)
        close(aliases_fd);
    for (size_t i = 0; i < DIRS; ++i)
        if (dirs[i] >= 0)
            close(dirs[i]);
    free(pointer);
    free(aliases);
    free(generation);
    free(stage);
    free(result_parent);
    return ok;
}

int main(int argc, char **argv)
{
    if (argc < 6 || !absolute_path(argv[1]) || !absolute_path(argv[2]) ||
        !absolute_path(argv[3]) || !absolute_path(argv[4]) || !safe_member(basename_of(argv[1]))) {
        fprintf(stderr, "Usage: %s RESULT GENERATIONS CURRENT VERIFIED MEMBER...\n", argv[0]);
        return EXIT_FAILURE;
    }
    char **members = argv + 5;
    size_t count = (size_t)(argc - 5);
    char **loaded = NULL;
    char *buf = NULL;
    if (argc == 6 && argv[5][0] == '@') {
        FILE *fp = fopen(argv[5] + 1, "rb");
        if (!fp) {
            fprintf(stderr, "Ninja publication: %s: %s\n", argv[5] + 1, strerror(errno));
            return EXIT_FAILURE;
        }
        if (fseek(fp, 0, SEEK_END) != 0) {
            fclose(fp);
            return EXIT_FAILURE;
        }
        long len = ftell(fp);
        if (len < 0 || fseek(fp, 0, SEEK_SET) != 0) {
            fclose(fp);
            return EXIT_FAILURE;
        }
        buf = malloc((size_t)len + 1);
        if (!buf || (len > 0 && fread(buf, 1, (size_t)len, fp) != (size_t)len)) {
            free(buf);
            fclose(fp);
            return EXIT_FAILURE;
        }
        fclose(fp);
        buf[len] = '\0';
        size_t cap = 16;
        loaded = malloc(cap * sizeof *loaded);
        if (!loaded) {
            free(buf);
            return EXIT_FAILURE;
        }
        count = 0;
        char *cur = buf;
        while (*cur) {
            char *nl = strchr(cur, '\n');
            if (nl) *nl = '\0';
            size_t slen = strlen(cur);
            if (slen > 0 && cur[slen - 1] == '\r') cur[slen - 1] = '\0';
            if (*cur) {
                if (count == cap) {
                    cap *= 2;
                    char **tmp = realloc(loaded, cap * sizeof *loaded);
                    if (!tmp) {
                        free(loaded);
                        free(buf);
                        return EXIT_FAILURE;
                    }
                    loaded = tmp;
                }
                loaded[count++] = cur;
            }
            if (!nl) break;
            cur = nl + 1;
        }
        if (count == 0) {
            free(loaded);
            free(buf);
            fprintf(stderr, "Ninja publication: empty response file\n");
            return EXIT_FAILURE;
        }
        members = loaded;
    }
    qsort(members, count, sizeof *members, compare_names);
    for (size_t i = 0; i < count; ++i) {
        if (!safe_member(members[i]) || (i && !strcmp(members[i - 1], members[i]))) {
            fprintf(stderr, "Ninja publication: expected unique flat member names\n");
            return EXIT_FAILURE;
        }
    }
    return publish(argv[1], argv[2], argv[3], argv[4], members, count) ? EXIT_SUCCESS : EXIT_FAILURE;
}
