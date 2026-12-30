/* Host check for opt-in exFAT and FAT32 read-only boot FatFs behavior. */
#include "x70_fatfs.h"

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XFVS_MAGIC 0x53564658u

struct explicit_sector {
    uint32_t lba;
    uint8_t data[512];
};

struct computed_run {
    uint32_t start_lba;
    uint32_t sector_count;
    uint64_t logical_offset;
    uint32_t seed;
};

struct virtual_disk {
    uint32_t total_sectors;
    uint32_t fail_lba;
    uint32_t explicit_count;
    struct explicit_sector *explicit_sectors;
    uint32_t run_count;
    struct computed_run *runs;
};

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0]
        | ((uint32_t)p[1] << 8)
        | ((uint32_t)p[2] << 16)
        | ((uint32_t)p[3] << 24);
}

static uint64_t read_le64(const uint8_t *p)
{
    return (uint64_t)read_le32(p) | ((uint64_t)read_le32(p + 4) << 32);
}

static uint32_t pattern_word(uint64_t word_index, uint32_t seed)
{
    return (uint32_t)(word_index * 2654435761u) ^ seed;
}

static void fill_pattern(uint8_t *dst, uint64_t logical_offset, uint32_t length,
                         uint32_t seed)
{
    uint32_t i = 0;
    while (i < length) {
        uint64_t pos = logical_offset + i;
        uint32_t word = pattern_word(pos >> 2, seed);
        unsigned shift = (unsigned)((pos & 3u) * 8u);
        dst[i++] = (uint8_t)(word >> shift);
    }
}

static uint32_t crc32_table[256];

static void crc32_init(void)
{
    for (uint32_t i = 0; i < 256u; ++i) {
        uint32_t c = i;
        for (unsigned bit = 0; bit < 8u; ++bit)
            c = (c & 1u) ? (c >> 1) ^ 0xedb88320u : (c >> 1);
        crc32_table[i] = c;
    }
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t length)
{
    uint32_t c = ~crc;
    for (size_t i = 0; i < length; ++i)
        c = crc32_table[(c ^ data[i]) & 0xffu] ^ (c >> 8);
    return ~c;
}

static const struct explicit_sector *find_explicit(const struct virtual_disk *disk,
                                                   uint32_t lba)
{
    uint32_t lo = 0, hi = disk->explicit_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        if (disk->explicit_sectors[mid].lba < lba)
            lo = mid + 1u;
        else if (disk->explicit_sectors[mid].lba > lba)
            hi = mid;
        else
            return &disk->explicit_sectors[mid];
    }
    return 0;
}

static int vdisk_read(void *context, uint32_t lba, uint32_t sectors, void *data)
{
    const struct virtual_disk *disk = context;
    uint8_t *out = data;
    if (lba > disk->total_sectors || sectors > disk->total_sectors - lba)
        return -1;
    for (uint32_t i = 0; i < sectors; ++i) {
        uint32_t s = lba + i;
        uint8_t *dst = out + (size_t)i * 512u;
        if (disk->fail_lba != 0xffffffffu && s == disk->fail_lba)
            return -1;
        const struct explicit_sector *exp = find_explicit(disk, s);
        if (exp) {
            memcpy(dst, exp->data, 512u);
            continue;
        }
        int matched = 0;
        for (uint32_t r = 0; r < disk->run_count; ++r) {
            const struct computed_run *run = &disk->runs[r];
            if (s >= run->start_lba && s - run->start_lba < run->sector_count) {
                uint64_t logical = run->logical_offset
                    + (uint64_t)(s - run->start_lba) * 512ull;
                uint32_t *words = (uint32_t *)dst;
                uint64_t wbase = logical >> 2;
                for (uint32_t w = 0; w < 128u; ++w) {
                    uint32_t v = pattern_word(wbase + w, run->seed);
                    dst[w * 4u + 0u] = (uint8_t)(v & 0xffu);
                    dst[w * 4u + 1u] = (uint8_t)((v >> 8) & 0xffu);
                    dst[w * 4u + 2u] = (uint8_t)((v >> 16) & 0xffu);
                    dst[w * 4u + 3u] = (uint8_t)((v >> 24) & 0xffu);
                }
                (void)words;
                matched = 1;
                break;
            }
        }
        if (!matched)
            memset(dst, 0, 512u);
    }
    return 0;
}

static int load_virtual_disk(const char *path, struct virtual_disk *disk)
{
    uint8_t hdr[24];
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return -1;
    }
    if (fread(hdr, 1, sizeof hdr, f) != sizeof hdr) {
        fprintf(stderr, "short header in %s\n", path);
        fclose(f);
        return -1;
    }
    if (read_le32(hdr) != XFVS_MAGIC) {
        fprintf(stderr, "bad virtual disk magic in %s\n", path);
        fclose(f);
        return -1;
    }
    disk->total_sectors = read_le32(hdr + 4);
    disk->explicit_count = read_le32(hdr + 8);
    disk->run_count = read_le32(hdr + 12);
    disk->fail_lba = read_le32(hdr + 16);
    disk->explicit_sectors = 0;
    disk->runs = 0;

    if (disk->explicit_count) {
        disk->explicit_sectors = calloc(disk->explicit_count,
                                        sizeof *disk->explicit_sectors);
        if (!disk->explicit_sectors) {
            fclose(f);
            return -1;
        }
        for (uint32_t i = 0; i < disk->explicit_count; ++i) {
            uint8_t lba_buf[4];
            if (fread(lba_buf, 1, 4, f) != 4
                    || fread(disk->explicit_sectors[i].data, 1, 512, f) != 512) {
                fprintf(stderr, "truncated explicit sector %u\n", i);
                fclose(f);
                return -1;
            }
            disk->explicit_sectors[i].lba = read_le32(lba_buf);
            if (i > 0 && disk->explicit_sectors[i].lba <= disk->explicit_sectors[i - 1].lba) {
                fprintf(stderr, "explicit sectors not strictly sorted at %u\n", i);
                fclose(f);
                return -1;
            }
        }
    }
    if (disk->run_count) {
        disk->runs = calloc(disk->run_count, sizeof *disk->runs);
        if (!disk->runs) {
            fclose(f);
            return -1;
        }
        for (uint32_t i = 0; i < disk->run_count; ++i) {
            uint8_t rec[24];
            if (fread(rec, 1, sizeof rec, f) != sizeof rec) {
                fprintf(stderr, "truncated run record %u\n", i);
                fclose(f);
                return -1;
            }
            disk->runs[i].start_lba = read_le32(rec + 0);
            disk->runs[i].sector_count = read_le32(rec + 4);
            disk->runs[i].logical_offset = read_le64(rec + 8);
            disk->runs[i].seed = read_le32(rec + 16);
        }
    }
    fclose(f);
    return 0;
}

static void free_virtual_disk(struct virtual_disk *disk)
{
    free(disk->explicit_sectors);
    free(disk->runs);
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr,
                "usage: %s IMAGE PATH [--expect-mount N] [--expect-open N] "
                "[--expect-read N] [--expect-fs-type FAT32|EXFAT] "
                "[--expect-size N] [--expect-crc32 HEX] "
                "[--verify-pattern SEED] [--expect-extents N]\n",
                argv[0]);
        return 2;
    }

    const char *image_path = argv[1];
    const char *file_path = argv[2];
    int expect_mount = FR_OK;
    int expect_open = FR_OK;
    int expect_read = FR_OK;
    int expect_fs_type = 0;
    int check_size = 0;
    uint64_t expect_size = 0;
    int check_crc = 0;
    uint32_t expect_crc = 0;
    int verify_pattern = 0;
    uint32_t pattern_seed = 0;
    int check_extents = 0;
    uint32_t expect_extents = 0;

    for (int i = 3; i < argc; ++i) {
        if (!strcmp(argv[i], "--expect-mount") && i + 1 < argc) {
            expect_mount = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--expect-open") && i + 1 < argc) {
            expect_open = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--expect-read") && i + 1 < argc) {
            expect_read = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--expect-fs-type") && i + 1 < argc) {
            const char *t = argv[++i];
            if (!strcmp(t, "FAT32")) expect_fs_type = FS_FAT32;
            else if (!strcmp(t, "EXFAT")) expect_fs_type = FS_EXFAT;
            else {
                fprintf(stderr, "unknown fs type: %s\n", t);
                return 2;
            }
        } else if (!strcmp(argv[i], "--expect-size") && i + 1 < argc) {
            check_size = 1;
            expect_size = strtoull(argv[++i], 0, 0);
        } else if (!strcmp(argv[i], "--expect-crc32") && i + 1 < argc) {
            check_crc = 1;
            expect_crc = (uint32_t)strtoul(argv[++i], 0, 16);
        } else if (!strcmp(argv[i], "--verify-pattern") && i + 1 < argc) {
            verify_pattern = 1;
            pattern_seed = (uint32_t)strtoul(argv[++i], 0, 0);
        } else if (!strcmp(argv[i], "--expect-extents") && i + 1 < argc) {
            check_extents = 1;
            expect_extents = (uint32_t)strtoul(argv[++i], 0, 0);
        } else {
            fprintf(stderr, "unexpected argument: %s\n", argv[i]);
            return 2;
        }
    }

    crc32_init();

    struct virtual_disk disk;
    if (load_virtual_disk(image_path, &disk)) {
        free_virtual_disk(&disk);
        return 2;
    }

    struct x70_fatfs_block_device device = {
        &disk, disk.total_sectors, 0, 0, vdisk_read, 0, 0
    };
    struct x70_fatfs volume;
    int result = x70_fatfs_mount(&volume, &device);
    if (result != expect_mount) {
        fprintf(stderr, "FAIL mount: got %d expected %d\n", result, expect_mount);
        free_virtual_disk(&disk);
        return 1;
    }
    if (expect_mount != FR_OK) {
        printf("PASS mount_refused=%d\n", result);
        free_virtual_disk(&disk);
        return 0;
    }
    if (expect_fs_type && volume.volume.fs_type != expect_fs_type) {
        fprintf(stderr, "FAIL fs_type: got %u expected %d\n",
                (unsigned)volume.volume.fs_type, expect_fs_type);
        x70_fatfs_unmount(&volume);
        free_virtual_disk(&disk);
        return 1;
    }

    FIL file;
    result = f_open(&file, file_path, FA_READ);
    if (result != expect_open) {
        fprintf(stderr, "FAIL open(%s): got %d expected %d\n",
                file_path, result, expect_open);
        x70_fatfs_unmount(&volume);
        free_virtual_disk(&disk);
        return 1;
    }
    if (expect_open != FR_OK) {
        printf("PASS open_refused=%d\n", result);
        x70_fatfs_unmount(&volume);
        free_virtual_disk(&disk);
        return 0;
    }

    uint64_t size = (uint64_t)f_size(&file);
    if (check_size && size != expect_size) {
        fprintf(stderr, "FAIL size: got %" PRIu64 " expected %" PRIu64 "\n",
                size, expect_size);
        x70_fatfs_unmount(&volume);
        free_virtual_disk(&disk);
        return 1;
    }

    /* Stream sequentially in 4 KiB chunks, matching loader.c's bounce loop. */
    uint8_t bounce[4096];
    uint8_t expected[4096];
    uint64_t loaded = 0;
    uint32_t crc = 0;
    int read_error = FR_OK;
    while (loaded < size) {
        UINT received = 0;
        UINT wanted = (uint64_t)sizeof bounce < size - loaded
            ? (UINT)sizeof bounce
            : (UINT)(size - loaded);
        result = f_read(&file, bounce, wanted, &received);
        if (result != FR_OK) {
            read_error = result;
            break;
        }
        if (received == 0) {
            fprintf(stderr, "FAIL unexpected EOF at %" PRIu64 " / %" PRIu64 "\n",
                    loaded, size);
            x70_fatfs_unmount(&volume);
            free_virtual_disk(&disk);
            return 1;
        }
        if (verify_pattern) {
            fill_pattern(expected, loaded, received, pattern_seed);
            if (memcmp(bounce, expected, received) != 0) {
                fprintf(stderr, "FAIL data mismatch at offset %" PRIu64 "\n",
                        loaded);
                x70_fatfs_unmount(&volume);
                free_virtual_disk(&disk);
                return 1;
            }
        }
        if (check_crc)
            crc = crc32_update(crc, bounce, received);
        loaded += received;
    }

    if (read_error != expect_read) {
        fprintf(stderr, "FAIL read: got %d expected %d\n",
                read_error, expect_read);
        x70_fatfs_unmount(&volume);
        free_virtual_disk(&disk);
        return 1;
    }
    if (expect_read != FR_OK) {
        printf("PASS read_refused=%d\n", read_error);
        x70_fatfs_unmount(&volume);
        free_virtual_disk(&disk);
        return 0;
    }
    if (loaded != size) {
        fprintf(stderr, "FAIL loaded %" PRIu64 " != size %" PRIu64 "\n",
                loaded, size);
        x70_fatfs_unmount(&volume);
        free_virtual_disk(&disk);
        return 1;
    }
    if (check_crc && crc != expect_crc) {
        fprintf(stderr, "FAIL crc32: got 0x%08x expected 0x%08x\n",
                crc, expect_crc);
        x70_fatfs_unmount(&volume);
        free_virtual_disk(&disk);
        return 1;
    }

    if (check_extents) {
        FIL ext_file;
        result = f_open(&ext_file, file_path, FA_READ);
        if (result != FR_OK) {
            fprintf(stderr, "FAIL reopen for extents: %d\n", result);
            x70_fatfs_unmount(&volume);
            free_virtual_disk(&disk);
            return 1;
        }
        uint32_t extents = 0;
        uint64_t total_sectors = 0;
        for (;;) {
            uint32_t lba = 0, sectors = 0;
            result = x70_fatfs_next_extent(&ext_file, 0xffffu, &lba, &sectors);
            if (result != FR_OK) {
                fprintf(stderr, "FAIL next_extent: %d\n", result);
                x70_fatfs_unmount(&volume);
                free_virtual_disk(&disk);
                return 1;
            }
            if (sectors == 0) break;
            ++extents;
            total_sectors += sectors;
        }
        uint64_t expected_sectors = (size + 511ull) / 512ull;
        if (extents != expect_extents || total_sectors != expected_sectors) {
            fprintf(stderr,
                    "FAIL extents: got %u (%" PRIu64 " sectors), expected %u (%" PRIu64 " sectors)\n",
                    extents, total_sectors, expect_extents, expected_sectors);
            x70_fatfs_unmount(&volume);
            free_virtual_disk(&disk);
            return 1;
        }
    }

    printf("PASS fs_type=%u bytes=%" PRIu64 " crc32=0x%08x\n",
           (unsigned)volume.volume.fs_type, loaded, crc);
    x70_fatfs_unmount(&volume);
    free_virtual_disk(&disk);
    return 0;
}
