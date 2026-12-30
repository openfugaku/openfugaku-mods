/* Host driver for the boot patch library. Guest RAM addresses are mapped onto
 * two fixed host buffers so the same C code runs without a 32-bit process. */

#include <stdint.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fm_boot_patch.h"
#include "fm_boot_patch_resident.h"
#include "fm_boot_patch_outcome.h"
#include "fm_camera_restart.h"

#define DATA_BASE 0x10000000u
#define DATA_SIZE 0x1000u
#define RESIDENT_BASE 0x1D000000u
#define RESIDENT_SIZE 0x20000u
#define FIRMWARE_ID "x70-110"

static uint8_t *data_region;
static uint8_t *resident_region;

static jmp_buf restart_target;

/* The resident part restarts the camera at once on any failure, so it never
 * returns to the trigger. The host driver has no camera to reset: it models
 * the restart as a non-local exit to the group loop, which then reports that
 * no later trigger ran. */
__attribute__((noreturn)) void fm_camera_restart(void)
{
    longjmp(restart_target, 1);
}

void *fm_boot_patch_host_memory(uint32_t address, uint32_t length)
{
    uint32_t offset;
    if (address >= DATA_BASE) {
        offset = address - DATA_BASE;
        if (offset <= DATA_SIZE && length <= DATA_SIZE - offset)
            return data_region + offset;
    }
    if (address >= RESIDENT_BASE) {
        offset = address - RESIDENT_BASE;
        if (offset <= RESIDENT_SIZE && length <= RESIDENT_SIZE - offset)
            return resident_region + offset;
    }
    return 0;
}

static const char *result_name(int32_t result)
{
    switch (result) {
    case FM_BOOT_PATCH_OK:
        return "OK";
    case FM_BOOT_PATCH_SKIPPED:
        return "SKIPPED";
    case FM_BOOT_PATCH_ERROR_ARGUMENT:
        return "ARGUMENT";
    case FM_BOOT_PATCH_ERROR_MAGIC:
        return "MAGIC";
    case FM_BOOT_PATCH_ERROR_VERSION:
        return "VERSION";
    case FM_BOOT_PATCH_ERROR_SIZE:
        return "SIZE";
    case FM_BOOT_PATCH_ERROR_CRC:
        return "CRC";
    case FM_BOOT_PATCH_ERROR_ISA:
        return "ISA";
    case FM_BOOT_PATCH_ERROR_FLAGS:
        return "FLAGS";
    case FM_BOOT_PATCH_ERROR_FIRMWARE:
        return "FIRMWARE";
    case FM_BOOT_PATCH_ERROR_TABLE:
        return "TABLE";
    case FM_BOOT_PATCH_ERROR_RESIDENT:
        return "RESIDENT";
    case FM_BOOT_PATCH_ERROR_CHECK:
        return "CHECK";
    case FM_BOOT_PATCH_ERROR_MEMORY:
        return "MEMORY";
    default:
        return "UNKNOWN";
    }
}

static uint8_t *read_file(const char *path, uint32_t *size)
{
    FILE *stream = fopen(path, "rb");
    long length;
    uint8_t *bytes;
    if (!stream) {
        perror(path);
        exit(2);
    }
    if (fseek(stream, 0, SEEK_END) != 0 || (length = ftell(stream)) < 0 ||
        fseek(stream, 0, SEEK_SET) != 0) {
        fclose(stream);
        exit(2);
    }
    bytes = (uint8_t *)malloc((size_t)length + 1u);
    if (!bytes || fread(bytes, 1, (size_t)length, stream) != (size_t)length) {
        fclose(stream);
        exit(2);
    }
    fclose(stream);
    *size = (uint32_t)length;
    return bytes;
}

static void load_memory(const char *path)
{
    uint32_t size;
    uint8_t *bytes = read_file(path, &size);
    if (size != DATA_SIZE) {
        fprintf(stderr, "memory image is %u bytes, expected %u\n", size, DATA_SIZE);
        exit(2);
    }
    memcpy(data_region, bytes, DATA_SIZE);
    free(bytes);
}

static void write_image(const char *path, const int32_t *codes, uint32_t count)
{
    FILE *stream = fopen(path, "wb");
    if (!stream) {
        perror(path);
        exit(2);
    }
    if (count && fwrite(codes, sizeof(*codes), count, stream) != count) {
        fclose(stream);
        exit(2);
    }
    if (fwrite(data_region, 1, DATA_SIZE, stream) != DATA_SIZE ||
        fwrite(resident_region, 1, RESIDENT_SIZE, stream) != RESIDENT_SIZE) {
        fclose(stream);
        exit(2);
    }
    fclose(stream);
}

static int parse_artifact(const char *path, uint8_t **bytes, uint32_t *size,
                          struct fm_boot_patch *patch)
{
    int32_t result;
    *bytes = read_file(path, size);
    result = fm_boot_patch_parse(*bytes, *size, FIRMWARE_ID, 0, patch);
    return result;
}

static int install(int argc, char **argv)
{
    uint8_t *bytes;
    uint32_t size;
    struct fm_boot_patch patch;
    int32_t result;
    if (argc != 5)
        return 2;
    load_memory(argv[3]);
    result = parse_artifact(argv[2], &bytes, &size, &patch);
    if (result != FM_BOOT_PATCH_OK) {
        printf("PARSE %s\n", result_name(result));
        free(bytes);
        return 0;
    }
    result = fm_boot_patch_install(&patch);
    write_image(argv[4], 0, 0);
    printf("%s\n", result == FM_BOOT_PATCH_OK ? "OK" : result_name(result));
    free(bytes);
    return 0;
}

static int verify(int argc, char **argv)
{
    uint8_t *bytes;
    uint32_t size;
    struct fm_boot_patch patch;
    int32_t result;
    if (argc != 4)
        return 2;
    load_memory(argv[3]);
    result = parse_artifact(argv[2], &bytes, &size, &patch);
    if (result == FM_BOOT_PATCH_OK)
        result = fm_boot_patch_verify(&patch);
    printf("VERIFY %s\n", result_name(result));
    free(bytes);
    return 0;
}

static int parse(int argc, char **argv)
{
    uint8_t *bytes;
    uint32_t size;
    struct fm_boot_patch patch;
    int32_t result;
    if (argc != 3)
        return 2;
    result = parse_artifact(argv[2], &bytes, &size, &patch);
    printf("PARSE %s\n", result_name(result));
    free(bytes);
    return 0;
}

/* Feeds the first half of the file to the CRC in parts of argv[3] bytes, as
 * a reader does while the rest still transfers, then parses. */
static int parse_fed(int argc, char **argv)
{
    uint8_t *bytes;
    uint32_t size;
    uint32_t part;
    struct fm_boot_patch_crc crc;
    struct fm_boot_patch patch;
    int32_t result;
    if (argc != 4)
        return 2;
    part = (uint32_t)strtoul(argv[3], 0, 0);
    if (part == 0)
        return 2;
    bytes = read_file(argv[2], &size);
    fm_boot_patch_crc_start(&crc);
    while (crc.length < size / 2u) {
        uint32_t length = size / 2u - crc.length;
        if (length > part)
            length = part;
        fm_boot_patch_crc_feed(&crc, bytes + crc.length, length);
    }
    result = fm_boot_patch_parse(bytes, size, FIRMWARE_ID, &crc, &patch);
    printf("PARSE %s\n", result_name(result));
    free(bytes);
    return 0;
}

static int groups(int argc, char **argv)
{
    uint8_t *bytes;
    uint32_t size;
    struct fm_boot_patch patch;
    struct fm_boot_patch_resident *head;
    int32_t *codes;
    uint32_t count;
    uint32_t offset;
    uint32_t index;
    int32_t result;
    if (argc < 6)
        return 2;
    load_memory(argv[3]);
    result = parse_artifact(argv[2], &bytes, &size, &patch);
    if (result != FM_BOOT_PATCH_OK) {
        printf("PARSE %s\n", result_name(result));
        free(bytes);
        return 0;
    }
    offset = patch.resident_address - RESIDENT_BASE;
    if (patch.resident_address < RESIDENT_BASE || offset > RESIDENT_SIZE ||
        patch.resident_size > RESIDENT_SIZE - offset) {
        printf("RESIDENT_LAYOUT\n");
        free(bytes);
        return 0;
    }
    memcpy(resident_region + offset, bytes + patch.resident_offset,
           patch.resident_size);
    head = (struct fm_boot_patch_resident *)(void *)(resident_region + offset);
    count = (uint32_t)(argc - 5);
    codes = (int32_t *)calloc(count, sizeof(*codes));
    if (!codes) {
        free(bytes);
        return 2;
    }
    if (setjmp(restart_target) == 0) {
        printf("RET");
        for (index = 0; index < count; index++) {
            char *end;
            uint32_t group = (uint32_t)strtoul(argv[5 + index], &end, 0);
            uint32_t base = 0, length = 0xffffffffu, access = 0;
            if (*end == ':') {
                base = (uint32_t)strtoul(end + 1, &end, 0);
                if (*end != ':') return 2;
                length = (uint32_t)strtoul(end + 1, &end, 0);
                if (*end == ':')
                    access = (uint32_t)strtoul(end + 1, &end, 0);
            }
            if (*end != '\0') return 2;
            codes[index] = fm_boot_patch_apply_group_at(head, group, base, length, access);
            printf(" %s", result_name(codes[index]));
        }
        printf("\n");
    } else {
        printf(" RESTART\n");
    }
    write_image(argv[4], codes, count);
    free(codes);
    free(bytes);
    return 0;
}

/* Installs a patch staged inside the resident range at argv[5] bytes from its
 * start ("top": as high as it fits on a 512-byte boundary, as EXR II stage 3
 * stages it), so a packed resident part decodes over its own file. */
static int install_staged(int argc, char **argv)
{
    uint8_t *bytes;
    uint8_t *staged;
    uint32_t size;
    uint32_t offset;
    struct fm_boot_patch patch;
    int32_t result;
    if (argc != 6)
        return 2;
    load_memory(argv[3]);
    bytes = read_file(argv[2], &size);
    if (size > RESIDENT_SIZE)
        return 2;
    offset = strcmp(argv[5], "top") == 0 ? (RESIDENT_SIZE - size) & ~511u
                                          : (uint32_t)strtoul(argv[5], 0, 0);
    if (offset > RESIDENT_SIZE - size)
        return 2;
    staged = resident_region + offset;
    memcpy(staged, bytes, size);
    free(bytes);
    result = fm_boot_patch_parse(staged, size, FIRMWARE_ID, 0, &patch);
    if (result != FM_BOOT_PATCH_OK) {
        printf("PARSE %s\n", result_name(result));
        return 0;
    }
    result = fm_boot_patch_install(&patch);
    write_image(argv[4], 0, 0);
    printf("%s\n", result == FM_BOOT_PATCH_OK ? "OK" : result_name(result));
    return 0;
}

/* Prints the ABI the Python writer and the runtime mod must agree on. */
static int layout(void)
{
    printf("LAYOUT %u %u %u %u\n",
           (unsigned)sizeof(struct fm_boot_patch_resident),
           (unsigned)FM_BOOT_PATCH_OUTCOME_OFFSET,
           (unsigned)sizeof(struct fm_boot_patch_outcome),
           (unsigned)FM_BOOT_PATCH_OUTCOME_GROUPS);
    return 0;
}

int main(int argc, char **argv)
{
    int status;
    if (argc < 2) {
        fprintf(stderr, "usage: %s parse|verify|install|install-staged|groups|layout ...\n", argv[0]);
        return 2;
    }
    if (strcmp(argv[1], "layout") == 0)
        return layout();
    data_region = (uint8_t *)calloc(DATA_SIZE, 1);
    resident_region = (uint8_t *)calloc(RESIDENT_SIZE, 1);
    if (!data_region || !resident_region)
        return 2;
    if (strcmp(argv[1], "parse-fed") == 0)
        return parse_fed(argc, argv);
    if (strcmp(argv[1], "parse") == 0)
        status = parse(argc, argv);
    else if (strcmp(argv[1], "verify") == 0)
        status = verify(argc, argv);
    else if (strcmp(argv[1], "install") == 0)
        status = install(argc, argv);
    else if (strcmp(argv[1], "install-staged") == 0)
        status = install_staged(argc, argv);
    else if (strcmp(argv[1], "groups") == 0)
        status = groups(argc, argv);
    else
        status = 2;
    free(data_region);
    free(resident_region);
    return status;
}
