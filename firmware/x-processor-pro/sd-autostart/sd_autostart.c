#include <stdint.h>

#include "autostart_bindings.generated.h"

#define SECTOR_SIZE 512u
#define CHUNK_SIZE 0x8000u
#define REG(address) (*(volatile uint32_t *)(address))
#define SD_RESET REG(FM_SD_HOST)
#define SD_PRESENT REG(FM_SD_HOST + 0x224u)
#define SD_CLOCK REG(FM_SD_HOST + 0x22cu)
#define SD_BLOCK REG(FM_SD_HOST + 0x204u)
#define SD_DMA REG(FM_SD_HOST + 0x200u)
#define SD_ARGUMENT REG(FM_SD_HOST + 0x208u)
#define SD_COMMAND REG(FM_SD_HOST + 0x20cu)
#define SD_RESPONSE REG(FM_SD_HOST + 0x210u)
#define SD_DATA REG(FM_SD_HOST + 0x220u)
#define SD_POWER REG(FM_SD_HOST + 0x228u)
#define SD_STATUS REG(FM_SD_HOST + 0x230u)
#define SD_STATUS_ENABLE REG(FM_SD_HOST + 0x234u)
#define SD_AUTO_CMD (*(volatile uint16_t *)(FM_SD_HOST + 0x23cu))
#define SD_ERROR 0x8000u
#define SD_R1_ERRORS 0xfff9a008u
#define SD_DMA_BOUNDARY (512u * 1024u)
#define SD_GPIO REG(FM_SD_GPIO)
#define SD_MUX REG(FM_SD_MUX)
#define SD_GATE REG(FM_SD_GATE)

#define SD_INSERTED (1u << 16)
#define SD_STABLE (1u << 17)
#define TICKS(ms) (FM_CPU_HZ / 1000u * (ms))
#define COMMAND_TICKS TICKS(8)
#define READ_DATA_TICKS TICKS(300)
#define HOST_TICKS TICKS(20)
#define SETTLE_TICKS 125000000u /* Agate literal at 0xfff03490. */

enum Phase { PREFLIGHT, ENUMERATE, DIRECTORY, PAYLOAD, VERIFY, CLEANUP, PHASES };
struct Timing {
    uint32_t ticks, polls, fifo_words;
};

static uint32_t ticks(void)
{
    return ((uint32_t (*)(void))FM_PMU_READ)();
}

static int before(uint32_t deadline)
{
    return (int32_t)(deadline - ticks()) > 0;
}

enum Step {
    ABSENT = 1, RESET, PRESENT, CLOCK, MOUNT, MANIFEST_OPEN, MANIFEST_SIZE,
    MANIFEST_READ, MANIFEST_FORMAT, BOOT_OPEN, BOOT_SIZE, BOOT_READ, CRC, HANDOFF, SD_INITIALIZE
};

struct ReadResult {
    uint32_t status, requested, actual;
};

struct Marker {
    uint32_t magic, version, stub_version, step;
    uint32_t detect, gpio_before, mux_before, gate_before;
    uint32_t gpio_after, mux_after, gate_after;
    uint32_t reset_word, present_word, clock_word, clock_before, clock_after;
    uint32_t cleanup_word;
    uint32_t reset_polls, present_polls, clock_polls, cleanup_polls;
    uint32_t mount, manifest_open, manifest_size;
    struct ReadResult manifest_read;
    uint32_t boot_open, boot_size, boot_reads;
    /* All preceding boot reads returned 0 and the full requested count. */
    struct ReadResult last_boot_read;
    uint32_t expected_crc, actual_crc;
    uint32_t command, command_status, command_response, command_polls;
    uint32_t power_before, power_after, status_enable_before, status_enable_after;
    struct Timing timing[PHASES];
    uint32_t crc;
};

struct Trace {
    struct Marker *marker;
    struct Timing *current;
    uint32_t started;
    int dma_pending;
};

static void phase(struct Trace *trace, enum Phase next)
{
    uint32_t now = ticks();
    if (trace->current)
        trace->current->ticks = now - trace->started;
    trace->current = next == PHASES ? 0 : &trace->marker->timing[next];
    trace->started = now;
}

_Static_assert(sizeof(struct Marker) == 248, "FMAS wire size");

static uint32_t crc32(const uint8_t *bytes, uint32_t length)
{
    /* The table stays in SRAM throughout the loop. */
    extern const uint32_t fm_crc_nibbles[16];
    uint32_t table[16];
    for (uint32_t i = 0; i < 16; ++i)
        table[i] = fm_crc_nibbles[i];

    uint32_t crc = UINT32_MAX;
    for (uint32_t i = 0; i < length; ++i) {
        crc ^= bytes[i];
        crc = (crc >> 4) ^ table[crc & 15u];
        crc = (crc >> 4) ^ table[crc & 15u];
    }
    return ~crc;
}

static void clean_range(uint32_t base, uint32_t length)
{
    /* Clean every intersecting line to the point of coherency, then wait
     * for the writes before stock copy or the ROM disables the caches. */
    uint32_t ctr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 1" : "=r"(ctr));
    uint32_t line = 4u << ((ctr >> 16) & 15u);
    for (uint32_t address = base & ~(line - 1u);
         address < base + length; address += line)
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(address) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}

static uint32_t payload_crc(uint32_t length)
{
    extern const uint32_t fm_payload_crc_start[], fm_payload_crc_end[];
    uint32_t bytes = (uintptr_t)fm_payload_crc_end - (uintptr_t)fm_payload_crc_start;
    volatile uint32_t *scratch = (volatile uint32_t *)FM_BOUNCE;
    for (uint32_t i = 0; i < bytes / sizeof(uint32_t); ++i)
        scratch[i] = fm_payload_crc_start[i];
    clean_range(FM_BOUNCE, bytes);
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 0\n"
                     "dsb sy\n"
                     "isb" :: "r"(0u) : "memory");
    return ((uint32_t (*)(uint32_t, uint32_t))FM_BOUNCE)(FM_RAM_DEST, length);
}

static void publish(struct Marker *marker)
{
    marker->gpio_after = SD_GPIO;
    marker->mux_after = SD_MUX;
    marker->gate_after = SD_GATE;
    marker->crc = crc32((const uint8_t *)marker, sizeof(*marker) - sizeof(uint32_t));
    volatile uint32_t *destination = (volatile uint32_t *)FM_MARKER_ADDRESS;
    const uint8_t *source = (const uint8_t *)marker;
    for (uint32_t i = 0; i < sizeof(*marker); i += sizeof(uint32_t)) {
        uint32_t word;
        __builtin_memcpy(&word, source + i, sizeof(word));
        destination[i / sizeof(word)] = word;
    }
    clean_range(FM_MARKER_ADDRESS, sizeof(*marker));
}

static int poll(volatile uint32_t *reg, uint32_t mask, uint32_t expected,
                uint32_t deadline, uint32_t *count, uint32_t *word)
{
    *count = 0;
    do {
        ++*count;
        *word = *reg;
        if ((*word & mask) == expected)
            return 1;
    } while (before(deadline));
    return 0;
}

/* SD0 command and PIO ordering follow Agate 0xfff02ba8..0xfff030c8
 * and 0xfff0323c. A completion or error must arrive within each budget. */
static int wait_status(struct Trace *trace, uint32_t event, uint32_t deadline)
{
    struct Marker *marker = trace->marker;
    marker->command_polls = 0;
    do {
        ++marker->command_polls;
        ++trace->current->polls;
        marker->command_status = SD_STATUS;
        if (marker->command_status & (SD_ERROR | event)) {
            SD_STATUS = marker->command_status & (0xffff8000u | event);
            return !(marker->command_status & SD_ERROR);
        }
    } while (before(deadline));
    return 0;
}

static int command(struct Trace *trace, uint32_t word, uint32_t argument,
                   uint32_t deadline)
{
    struct Marker *marker = trace->marker;
    uint32_t count, present;
    marker->command = word >> 24;
    marker->command_status = 0;
    marker->command_response = UINT32_MAX;
    int ready = poll(&SD_PRESENT, ((word & 0x00200000u) || marker->command == 7) ? 3 : 1,
                     0, deadline, &count, &present);
    trace->current->polls += count;
    if (!ready || !before(deadline)) {
        marker->command_polls = count;
        return 0;
    }
    SD_STATUS = UINT32_MAX;
    SD_ARGUMENT = argument;
    SD_COMMAND = word;
    if (!wait_status(trace, 1, deadline))
        return 0;
    marker->command_response = SD_RESPONSE;
    return 1;
}

static uint32_t command_deadline(uint32_t overall)
{
    uint32_t now = ticks();
    int32_t remaining = (int32_t)(overall - now);
    return remaining < (int32_t)COMMAND_TICKS ? overall : now + COMMAND_TICKS;
}

static int initialize_sd(struct Trace *trace, uint32_t *sector_addressed, uint32_t *relative_address)
{
    struct Marker *marker = trace->marker;
    marker->step = SD_INITIALIZE;
    SD_CLOCK = 0xe103u;
    SD_CLOCK = 0xe107u;
    SD_POWER = 0xe00u;
    SD_POWER = 0xf00u;

    /* Match Agate's undivided PMCCNTR settling duration. */
    uint32_t settle = ticks() + SETTLE_TICKS;
    while (before(settle))
        ;
    SD_CLOCK = 0xee107u;
    SD_STATUS_ENABLE = UINT32_MAX;

    if (!command(trace, 0, 0, ticks() + COMMAND_TICKS))
        return 0;
    uint32_t ocr = 0x00100000u;
    if (command(trace, 0x081a0000u, 0x1aau, ticks() + COMMAND_TICKS)) {
        if ((marker->command_response & 0xfffu) != 0x1aau)
            return 0;
        ocr |= 1u << 30;
    } else if ((marker->command_status & 0xffff0000u) != 0x00010000u) {
        return 0;
    }

    /* A legacy SD card can time out on CMD8. CMD55/ACMD41 must answer. */
    uint32_t ready = ticks() + TICKS(1000);
    do {
        if (!command(trace, 0x371a0000u, 0, command_deadline(ready)) ||
            !command(trace, 0x29020000u, ocr, command_deadline(ready)))
            return 0;
        if (marker->command_response & (1u << 31))
            break;
        if (!before(ready))
            return 0;
    } while (1);

    *sector_addressed = (marker->command_response >> 30) & 1;
    if (!command(trace, 0x02090000u, 0, ticks() + COMMAND_TICKS) || !command(trace, 0x031a0000u, 0, ticks() + COMMAND_TICKS))
        return 0;
    uint32_t rca = marker->command_response & 0xffff0000u;
    uint32_t select = ticks() + COMMAND_TICKS;
    if (!rca || !command(trace, 0x071b0000u, rca, select) || !wait_status(trace, 2, select))
        return 0;
    if (!command(trace, 0x101a0000u, SECTOR_SIZE, ticks() + COMMAND_TICKS) ||
        !command(trace, 0x371a0000u, rca, ticks() + COMMAND_TICKS) || !command(trace, 0x061a0000u, 2, ticks() + COMMAND_TICKS))
        return 0;
    *relative_address = rca;
    /* Agate ends enumeration at divide-by-ten, with the SD card in 4-bit mode. */
    SD_POWER = 0xf02u;
    SD_CLOCK &= ~4u;
    SD_CLOCK = 0xe0503u;
    SD_CLOCK = 0xe0507u;
    return 1;
}

static int preflight(struct Marker *marker)
{
    /* Agate SD0 initialization at 0xfff031dc and reset at 0xfff02ab4. */
    SD_MUX = marker->mux_before | FM_SD_MUX_MASK;
    SD_GATE = marker->gate_before | FM_SD_GATE_MASK;
    SD_GPIO = (FM_SD_GPIO_MASK << 16) | FM_SD_GPIO_MASK;

    marker->step = RESET;
    marker->clock_before = SD_CLOCK;
    marker->power_before = SD_POWER;
    marker->status_enable_before = SD_STATUS_ENABLE;
    SD_RESET = 1;
    if (!poll(&SD_RESET, 1, 0, ticks() + HOST_TICKS, &marker->reset_polls, &marker->reset_word))
        return 0;
    marker->step = PRESENT;
    if (!poll(&SD_PRESENT, SD_STABLE, SD_STABLE, ticks() + HOST_TICKS,
              &marker->present_polls, &marker->present_word) || !(marker->present_word & SD_INSERTED))
        return 0;
    marker->step = CLOCK;
    SD_CLOCK = 1;
    return poll(&SD_CLOCK, 2, 2, ticks() + HOST_TICKS, &marker->clock_polls, &marker->clock_word);
}

struct Volume {
    struct Trace *trace;
    uint32_t *sector, *fat_sector;
    uint32_t sector_addressed, cached, cached_fat;
    uint32_t fat, root, root_sectors, data, clusters;
    uint32_t sectors_per_cluster;
    uint8_t fat_bits, exfat;
};

struct File {
    uint32_t cluster, bytes;
    uint8_t contiguous;
};

static int transfer_sectors(struct Volume *volume, uint32_t lba, uint32_t *destination,
                            uint32_t count)
{
    struct Trace *trace = volume->trace;
    if (!volume->sector_addressed && lba > UINT32_MAX / SECTOR_SIZE - (count - 1))
        return 0;
    uint32_t dma = count > 1;
    uint32_t saved_dma = 0;
    if (dma) {
        saved_dma = SD_DMA;
        SD_DMA = (uintptr_t)destination;
        trace->dma_pending = 1;
    }
    SD_BLOCK = (count << 16) | (dma ? 0x7200u : SECTOR_SIZE);
    if (!command(trace, dma ? 0x123a0037u : 0x113a0010u,
                 volume->sector_addressed ? lba : lba * SECTOR_SIZE,
                 ticks() + COMMAND_TICKS))
        return 0;
    /* A card can acknowledge the command well before the data arrives. */
    uint32_t deadline = ticks() + READ_DATA_TICKS;
    if (dma) {
        if (trace->marker->command_response & SD_R1_ERRORS ||
            !wait_status(trace, 2 | 8, deadline) || !(trace->marker->command_status & 2) ||
            SD_AUTO_CMD)
            return 0;
        __asm__ volatile("dsb sy" ::: "memory");
        SD_DMA = saved_dma;
        trace->dma_pending = 0;
        return 1;
    }
    if (!wait_status(trace, 32, deadline))
        return 0;
    for (uint32_t i = 0; i < SECTOR_SIZE / 4; ++i)
        destination[i] = SD_DATA;
    trace->current->fifo_words += SECTOR_SIZE / 4;
    return wait_status(trace, 2, deadline);
}

static int read_sector(struct Volume *volume, uint32_t lba, uint32_t *cached, uint32_t *buffer)
{
    if (lba == *cached)
        return 1;
    if (!transfer_sectors(volume, lba, buffer, 1))
        return 0;
    *cached = lba;
    return 1;
}

static uint32_t little(const uint8_t *bytes, uint32_t size)
{
    uint32_t result = 0;
    while (size)
        result = (result << 8) | bytes[--size];
    return result;
}

static int mount(struct Volume *volume)
{
    uint8_t *b = (uint8_t *)volume->sector;
    uint32_t base = 0, partition_size = UINT32_MAX;
    volume->exfat = 0;
    if (!read_sector(volume, 0, &volume->cached, volume->sector))
        return 0;
    /* An exFAT boot sector has zeros where the FAT BPB would be and no 0xaa55
     * signature; test its name before the MBR branch can mistake it for one. */
    int exfat_boot = b[3] == 'E' && b[4] == 'X' && b[5] == 'F' && b[6] == 'A' && b[7] == 'T';
    if (!exfat_boot && little(b + 510, 2) != 0xaa55u)
        return 0;
    if (!exfat_boot && (little(b + 11, 2) != SECTOR_SIZE || !b[13])) {
        base = little(b + 454, 4);
        partition_size = little(b + 458, 4);
        if (!b[450] || !base || base == UINT32_MAX ||
            !read_sector(volume, base, &volume->cached, volume->sector))
            return 0;
        exfat_boot = b[3] == 'E' && b[4] == 'X' && b[5] == 'F' && b[6] == 'A' && b[7] == 'T';
        if (!exfat_boot && little(b + 510, 2) != 0xaa55u)
            return 0;
    }

    /* exFAT: the boot sector names its FAT and cluster heap; the root is a
     * cluster whose directory entries are entry sets. */
    if (exfat_boot) {
        uint32_t fat = little(b + 80, 4);
        uint32_t heap = little(b + 88, 4);
        uint32_t clusters = little(b + 92, 4);
        uint32_t root_cluster = little(b + 96, 4);
        uint32_t shift = b[109];
        if (b[108] != 9 || shift > 25 || !fat || !heap || heap <= fat ||
            !clusters || root_cluster < 2 || root_cluster - 2 >= clusters ||
            heap >= partition_size || fat >= partition_size)
            return 0;
        volume->fat = base + fat;
        volume->root = root_cluster;
        volume->root_sectors = 0;
        volume->data = base + heap;
        volume->clusters = clusters;
        volume->sectors_per_cluster = 1u << shift;
        volume->fat_bits = 32;
        volume->exfat = 1;
        return 1;
    }

    uint32_t cluster_size = b[13];
    uint32_t reserved = little(b + 14, 2);
    uint32_t fat_count = b[16];
    uint32_t roots = (little(b + 17, 2) + 15) / 16;
    uint32_t total = little(b + 19, 2);
    uint32_t fat_size = little(b + 22, 2);
    if (!total)
        total = little(b + 32, 4);
    if (!fat_size)
        fat_size = little(b + 36, 4);
    if (little(b + 11, 2) != SECTOR_SIZE || !cluster_size || cluster_size > 128 ||
        (cluster_size & (cluster_size - 1)) || !reserved || !fat_count || fat_count > 2 ||
        !fat_size || total > partition_size || total > UINT32_MAX - base ||
        total <= reserved + roots || fat_size > (total - reserved - roots) / fat_count)
        return 0;

    uint32_t root = reserved + fat_count * fat_size;
    uint32_t clusters = (total - root - roots) / cluster_size;
    uint32_t bits = clusters < 4085 ? 12 : clusters < 65525 ? 16 : 32;
    uint32_t last_fat_sector = bits == 32 ? (clusters + 1) / 128 :
                               ((clusters + 2) * bits - 1) / 4096;
    if (!clusters || clusters > 0x0fffffeeu || ((bits == 32) == (roots != 0)) ||
        last_fat_sector >= fat_size)
        return 0;
    volume->fat = base + reserved;
    volume->root = roots ? base + root : little(b + 44, 4) & 0x0fffffffu;
    volume->root_sectors = roots;
    volume->data = base + root + roots;
    volume->clusters = clusters;
    volume->sectors_per_cluster = cluster_size;
    volume->fat_bits = bits;
    return 1;
}

static int valid_cluster(const struct Volume *volume, uint32_t cluster)
{
    return cluster >= 2 && cluster - 2 < volume->clusters;
}

static uint32_t cluster_sector(const struct Volume *volume, uint32_t cluster)
{
    return volume->data + (cluster - 2) * volume->sectors_per_cluster;
}

static uint32_t next_cluster(struct Volume *volume, uint32_t cluster)
{
    uint32_t bits = volume->fat_bits;
    uint32_t offset = cluster * bits / 8;
    uint32_t lba = volume->fat + offset / SECTOR_SIZE;
    offset %= SECTOR_SIZE;
    if (!read_sector(volume, lba, &volume->cached_fat, volume->fat_sector))
        return 0;
    const uint8_t *b = (const uint8_t *)volume->fat_sector;
    if (bits == 32)
        return volume->exfat ? little(b + offset, 4) : (little(b + offset, 4) & 0x0fffffffu);
    uint32_t value = b[offset];
    if (offset == SECTOR_SIZE - 1) {
        if (!read_sector(volume, lba + 1, &volume->cached_fat, volume->fat_sector))
            return 0;
        value |= (uint32_t)b[0] << 8;
    } else {
        value |= (uint32_t)b[offset + 1] << 8;
    }
    if (bits == 12)
        value = (value >> ((cluster & 1) * 4)) & 0xfffu;
    return value;
}

/* Keep the 8.3 names as words so this never reads pathname bytes from
 * serial-flash XIP or relies on a terminator. All directory slots are aligned. */
#define FAT_WORD(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | \
                             (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

/* exFAT directory entry sets: 0x85 file, 0xC0 stream extension (name length,
 * stream flags, first cluster, data length), 0xC1 name entries of 15 UTF-16
 * units. The two names are compared as words, never as pathname bytes from
 * serial-flash XIP, like the FAT scan below. */
#define FFA_W0 FAT_WORD('F', 'F', 'A', 'U')
#define FFA_W1 FAT_WORD('T', 'O', '.', 'B')
#define FFA_W2 FAT_WORD('I', 'N', 0, 0)
#define FFB_W0 FAT_WORD('F', 'F', 'B', 'O')
#define FFB_W1 FAT_WORD('O', 'T', '.', 'B')
#define FFB_W2 FAT_WORD('I', 'N', 0, 0)

static uint32_t name_char(uint32_t w0, uint32_t w1, uint32_t w2, uint32_t index)
{
    uint32_t word = index < 4 ? w0 : index < 8 ? w1 : w2;
    return (word >> ((index & 3u) * 8u)) & 0xffu;
}

static int same_char(uint32_t unit, uint32_t wanted)
{
    if (unit >= 'a' && unit <= 'z') unit -= 0x20u;
    return unit == wanted;
}

static void open_root_exfat(struct Volume *volume, struct File files[2], uint32_t status[2])
{
    uint32_t cluster = volume->root;
    uint32_t span = volume->sectors_per_cluster;
    uint32_t lba = cluster_sector(volume, cluster);
    uint32_t first = 0, bytes = 0, flags = 0, name_length = 0, position = 0;
    int match[2] = {0, 0};
    for (uint32_t visited = 0; visited < 4096; ++visited) {
        if (!read_sector(volume, lba, &volume->cached, volume->sector)) {
            for (uint32_t i = 0; i < 2; ++i)
                if (status[i]) status[i] = 1;
            return;
        }
        const uint8_t *entry = (const uint8_t *)volume->sector;
        for (uint32_t i = 0; i < 16; ++i, entry += 32) {
            if (!entry[0])
                return;
            if (entry[0] == 0xe5)
                continue;
            if (entry[0] == 0x85) {
                match[0] = match[1] = 0;
                position = 0;
                continue;
            }
            if (entry[0] == 0xc0) {
                flags = entry[1];
                name_length = entry[3];
                first = little(entry + 20, 4);
                bytes = little(entry + 24, 4);
                position = 0;
                match[0] = match[1] = name_length == 10 && first >= 2 && bytes != 0;
                continue;
            }
            if (entry[0] != 0xc1 || !name_length)
                continue;
            for (uint32_t j = 0; j < 15 && position < name_length; ++j, ++position) {
                uint32_t unit = entry[2 + j * 2] | (uint32_t)entry[3 + j * 2] << 8;
                if (match[0] && !same_char(unit, name_char(FFA_W0, FFA_W1, FFA_W2, position)))
                    match[0] = 0;
                if (match[1] && !same_char(unit, name_char(FFB_W0, FFB_W1, FFB_W2, position)))
                    match[1] = 0;
            }
            if (position != name_length)
                continue;
            for (uint32_t index = 0; index < 2; ++index) {
                if (!match[index] || !status[index])
                    continue;
                status[index] = 0;
                files[index].bytes = bytes;
                files[index].cluster = first;
                files[index].contiguous = (flags & 2u) != 0;
            }
            name_length = 0;
            if (!(status[0] | status[1]))
                return;
        }
        if (--span)
            { ++lba; continue; }
        cluster = next_cluster(volume, cluster);
        if (!valid_cluster(volume, cluster))
            break;
        span = volume->sectors_per_cluster;
        lba = cluster_sector(volume, cluster);
    }
}

static void open_root(struct Volume *volume, struct File files[2], uint32_t status[2])
{
    if (volume->exfat) {
        open_root_exfat(volume, files, status);
        return;
    }
    uint32_t cluster = volume->root;
    uint32_t span = volume->root_sectors;
    uint32_t lba = cluster;
    if (!span) {
        if (!valid_cluster(volume, cluster))
            return;
        span = volume->sectors_per_cluster;
        lba = cluster_sector(volume, cluster);
    }
    /* A malformed FAT chain cannot keep scanning forever. */
    for (uint32_t visited = 0; visited < 4096; ++visited) {
        if (!read_sector(volume, lba++, &volume->cached, volume->sector)) {
            for (uint32_t i = 0; i < 2; ++i)
                if (status[i])
                    status[i] = 1;
            return;
        }
        const uint8_t *entry = (const uint8_t *)volume->sector;
        for (uint32_t i = 0; i < 16; ++i, entry += 32) {
            if (!entry[0])
                return;
            if (entry[0] == 0xe5 || entry[11] & 0x18)
                continue;
            const uint32_t *words = volume->sector + i * 8;
            if ((words[2] & 0x00ffffffu) != FAT_WORD('B', 'I', 'N', 0))
                continue;
            uint32_t index;
            if (words[0] == FAT_WORD('F', 'F', 'A', 'U') &&
                words[1] == FAT_WORD('T', 'O', ' ', ' '))
                index = 0;
            else if (words[0] == FAT_WORD('F', 'F', 'B', 'O') &&
                     words[1] == FAT_WORD('O', 'T', ' ', ' '))
                index = 1;
            else
                continue;
            if (!status[index])
                continue;
            status[index] = 0;
            files[index].bytes = little(entry + 28, 4);
            files[index].contiguous = 0;
            files[index].cluster = little(entry + 26, 2);
            if (volume->fat_bits == 32)
                files[index].cluster |= (little(entry + 20, 2) & 0xfffu) << 16;
            if (!(status[0] | status[1]))
                return;
        }
        if (--span)
            continue;
        if (volume->root_sectors)
            break;
        cluster = next_cluster(volume, cluster);
        if (!valid_cluster(volume, cluster))
            break;
        span = volume->sectors_per_cluster;
        lba = cluster_sector(volume, cluster);
    }
}

static int read_file(struct Volume *volume, struct File file, uint32_t *destination,
                     struct ReadResult *result, uint32_t *reads)
{
    /* Each requested chunk begins on a chunk boundary in the DDR image.
     * Limiting the burst by that chunk also keeps it in one SDMA window. */
    _Static_assert(FM_RAM_DEST % SD_DMA_BOUNDARY == 0 &&
                   SD_DMA_BOUNDARY % CHUNK_SIZE == 0, "SDMA chunk geometry");
    uint32_t length = file.bytes;
    result->actual = 0;
    result->status = 1;
    while (file.bytes && valid_cluster(volume, file.cluster)) {
        uint32_t lba = cluster_sector(volume, file.cluster);
        for (uint32_t i = 0; file.bytes && i < volume->sectors_per_cluster;) {
            if (!result->actual || result->actual == result->requested) {
                result->requested = file.bytes > CHUNK_SIZE ? CHUNK_SIZE : file.bytes;
                result->actual = 0;
                ++*reads;
            }
            uint32_t sectors = (result->requested - result->actual) / SECTOR_SIZE;
            uint32_t cluster_left = volume->sectors_per_cluster - i;
            if (sectors > cluster_left)
                sectors = cluster_left;
            uint32_t bytes = file.bytes;
            if (sectors) {
                if (!transfer_sectors(volume, lba + i, destination, sectors))
                    return 0;
                bytes = sectors * SECTOR_SIZE;
            } else {
                if (!read_sector(volume, lba + i, &volume->cached, volume->sector))
                    return 0;
                for (uint32_t j = 0; j < bytes / 4; ++j)
                    destination[j] = volume->sector[j];
            }
            i += sectors;
            destination += bytes / 4;
            file.bytes -= bytes;
            result->actual += bytes;
        }
        if (file.bytes)
            file.cluster = file.contiguous ? file.cluster + 1u : next_cluster(volume, file.cluster);
    }
    result->status = file.bytes != 0;
    return length != 0 && result->status == 0;
}

static int load(struct Trace *trace, uint32_t *written)
{
    struct Marker *marker = trace->marker;
    struct Volume volume;
    volume.trace = trace;
    volume.sector = (uint32_t *)FM_BOUNCE;
    volume.fat_sector = volume.sector + SECTOR_SIZE / 4;
    volume.cached = volume.cached_fat = UINT32_MAX;
    uint32_t rca;
    phase(trace, ENUMERATE);
    if (!initialize_sd(trace, &volume.sector_addressed, &rca))
        return 0;

    phase(trace, DIRECTORY);
    marker->step = MOUNT;
    int mounted = mount(&volume);
    marker->mount = mounted ? (volume.exfat ? 1u : 0u) : 7u;
    if (!mounted)
        return 0;
    struct File files[2];
    uint32_t status[2] = {4, 4};
    marker->step = MANIFEST_OPEN;
    open_root(&volume, files, status);
    if ((marker->manifest_open = status[0]))
        return 0;
    struct File file = files[0];
    marker->step = MANIFEST_SIZE;
    if ((marker->manifest_size = file.bytes) != 16)
        return 0;
    marker->step = MANIFEST_READ;
    uint32_t manifest[4], manifest_reads = 0;
    if (!read_file(&volume, file, manifest, &marker->manifest_read, &manifest_reads))
        return 0;

    marker->step = MANIFEST_FORMAT;
    uint32_t length = manifest[2];
    if (manifest[0] != 0x53414d46u || manifest[1] != 1u ||
        length < 0x120u || length > FM_MAX_LENGTH || length % 4u != 0)
        return 0;
    marker->step = BOOT_OPEN;
    if ((marker->boot_open = status[1]))
        return 0;
    file = files[1];
    marker->step = BOOT_SIZE;
    if ((marker->boot_size = file.bytes) != length)
        return 0;
    phase(trace, PAYLOAD);
    marker->step = BOOT_READ;
    *written = length;
    if (!read_file(&volume, file, (uint32_t *)FM_RAM_DEST, &marker->last_boot_read, &marker->boot_reads))
        return 0;

    phase(trace, VERIFY);
    marker->step = CRC;
    __asm__ volatile("dsb sy" ::: "memory");
    marker->expected_crc = manifest[3];
    marker->actual_crc = payload_crc(length);
    if (marker->actual_crc != marker->expected_crc)
        return 0;

    /* Hand the compact loader the same initialized SD0 workspace as Agate.
     * The release-store path reads the addressing bit at workspace + 0x0c. */
    volatile uint32_t *state = (volatile uint32_t *)FM_SD_STATE;
    state[0] = rca;
    state[1] = 0;
    state[2] = volume.sector_addressed << 30;
    state[3] = volume.sector_addressed;
    state[4] = 1;
    state[5] = 0;
    clean_range(FM_SD_STATE, 6 * sizeof(uint32_t));
    clean_range(FM_RAM_DEST, length);
    return 1;
}

int fm_autostart(void)
{
    uint32_t detect = REG(FM_SD_DETECT);
    struct Marker marker;
    /* Keep this freestanding: the startup image does not link libc. */
    for (volatile uint8_t *byte = (volatile uint8_t *)&marker;
         byte < (volatile uint8_t *)(&marker + 1); ++byte)
        *byte = 0xff;
    marker.magic = 0x53414d46u;
    marker.version = 4;
    marker.stub_version = 8;
    marker.step = ABSENT;
    marker.detect = detect;
    marker.gpio_before = SD_GPIO;
    marker.mux_before = SD_MUX;
    marker.gate_before = SD_GATE;
    marker.reset_polls = marker.present_polls = marker.clock_polls = marker.cleanup_polls = 0;
    marker.boot_reads = 0;
    for (uint32_t i = 0; i < PHASES; ++i) {
        marker.timing[i].ticks = 0;
        marker.timing[i].polls = 0;
        marker.timing[i].fifo_words = 0;
    }

    if ((detect & FM_SD_DETECT_MASK) == FM_SD_DETECT_ABSENT) {
        publish(&marker);
        return 0;
    }

    uint32_t written = 0;
    ((void (*)(void))FM_PMU_START)();
    struct Trace trace = {.marker = &marker};
    phase(&trace, PREFLIGHT);
    int present = preflight(&marker);
    marker.timing[PREFLIGHT].polls = marker.reset_polls + marker.present_polls + marker.clock_polls;
    if (present && load(&trace, &written)) {
        marker.step = HANDOFF;
        marker.clock_after = SD_CLOCK;
        marker.power_after = SD_POWER;
        marker.status_enable_after = SD_STATUS_ENABLE;
        phase(&trace, PHASES);
        ((void (*)(void))FM_PMU_STOP)();
        publish(&marker);
        return 1;
    }

    /* Reset while the peripheral has its clock, then restore the saved
     * controls. Reset is a self-clearing command, not a configuration word. */
    phase(&trace, CLEANUP);
    SD_RESET = 1;
    if (poll(&SD_RESET, 1, 0, ticks() + HOST_TICKS, &marker.cleanup_polls, &marker.cleanup_word)) {
        trace.dma_pending = 0;
        SD_CLOCK = marker.clock_before & ~2u;
        SD_POWER = marker.power_before;
        SD_STATUS_ENABLE = marker.status_enable_before;
        marker.clock_after = SD_CLOCK;
        marker.power_after = SD_POWER;
        marker.status_enable_after = SD_STATUS_ENABLE;
    }
    SD_GPIO = (FM_SD_GPIO_MASK << 16) | (marker.gpio_before & FM_SD_GPIO_MASK);
    SD_GATE = marker.gate_before;
    SD_MUX = marker.mux_before;
    if (trace.dma_pending) {
        phase(&trace, PHASES);
        publish(&marker);
        /* An unacknowledged reset may leave DMA writing the stock load
         * range. Wait for a power cycle instead of handing off that RAM. */
        for (;;)
            __asm__ volatile("wfi");
    }

    volatile uint32_t *destination = (volatile uint32_t *)FM_RAM_DEST;
    for (uint32_t i = 0; i < written / 4u; ++i)
        destination[i] = 0;
    if (written)
        clean_range(FM_RAM_DEST, written);
    marker.timing[CLEANUP].polls = marker.cleanup_polls;
    phase(&trace, PHASES);
    ((void (*)(void))FM_PMU_STOP)();
    publish(&marker);
    return 0;
}
