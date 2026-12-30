#include "randomness.h"

#include <string.h>

#include "agent.h"
#include "files.h"
#include "fm_debug_platform.h"
#include "fm_psk_tls.h"
#include "log.h"
#include "x70_checksum.h"

#define SEED_MAGIC 0x44454458u /* "XDED" */

/* Two files take turns, so a write that the power interrupts leaves the other. */
typedef struct Seed {
    uint32_t magic, sequence;
    uint8_t secret[32];
    uint32_t crc32; /* of everything before it */
} Seed;
_Static_assert(sizeof(Seed) == 44, "seed file layout");

static struct {
    int ready, added;
    int file;         /* which file `seed` is in */
    Seed seed;        /* for the next start */
    uint32_t drawn;
    uint8_t pool[32]; /* secret; every draw hashes it with a counter */
    uint8_t start_number[16];
} randomness;

static const char *seed_path(int file)
{
    return file ? FM_DEBUG_FOLDER "XH2SEED1.BIN" : FM_DEBUG_FOLDER "XH2SEED0.BIN";
}

static uint32_t seed_crc(const Seed *seed)
{
    return x70_crc32(seed, sizeof(*seed) - sizeof(seed->crc32));
}

static int read_seed(int file, Seed *seed)
{
    uint8_t data[sizeof(*seed) + 1u];
    uint32_t count = 0;
    const int read = FM_DebugPlatform_fileRead(seed_path(file), 0, data, sizeof(data), &count);

    memcpy(seed, data, sizeof(*seed));
    memset(data, 0, sizeof(data));
    return read == FM_DEBUG_FILE_OK && count == sizeof(*seed) && seed->magic == SEED_MAGIC &&
           seed->crc32 == seed_crc(seed);
}

static void hash_moment(FM_PskTlsSha256 *hash, const char *purpose)
{
    struct {
        uint64_t counter;
        uint32_t clock, ticks;
    } moment = {FM_DebugPlatform_counter(), FM_DebugPlatform_clock(), FM_DebugPlatform_ticks()};
    FM_PskTlsSha256_add(hash, purpose, (uint32_t)strlen(purpose));
    FM_PskTlsSha256_add(hash, &moment, sizeof(moment));
}

static void derive(uint8_t out[32], const uint8_t secret[32], const uint8_t fresh[32], const char *purpose)
{
    FM_PskTlsSha256 hash;
    FM_PskTlsSha256_start(&hash);
    FM_PskTlsSha256_add(&hash, secret, 32);
    FM_PskTlsSha256_add(&hash, fresh, 32);
    hash_moment(&hash, purpose);
    FM_PskTlsSha256_finish(&hash, out);
}

/* Over the older file, and read back. */
static int store_seed(Seed *next)
{
    Seed back;
    const int file = !randomness.file;

    next->magic = SEED_MAGIC;
    next->sequence = randomness.seed.sequence + 1u;
    next->crc32 = seed_crc(next);
    if (FM_DebugFiles_write(seed_path(file), next, sizeof(*next)) != FM_DEBUG_FILE_OK ||
        !read_seed(file, &back) || memcmp(&back, next, sizeof(back)) != 0) {
        FM_DebugLog_text("the random seed could not be replaced");
        return -1;
    }
    randomness.seed = *next;
    randomness.file = file;
    return 0;
}

int FM_DebugRandomness_prepare(void)
{
    Seed seeds[2], next;
    uint8_t fresh[32] = {0}, number[32];
    int valid[2];

    if (randomness.ready)
        return 0;
    for (int file = 0; file < 2; ++file)
        valid[file] = read_seed(file, &seeds[file]);
    if (!valid[0] && !valid[1]) {
        FM_DebugLog_text("no random seed on the SD card: run setup again");
        return -1;
    }
    randomness.file = valid[1] && (!valid[0] || (int32_t)(seeds[1].sequence - seeds[0].sequence) > 0);
    randomness.seed = seeds[randomness.file];
    (void)FM_DebugPlatform_urandom(fresh); /* extra: Linux's own pool starts empty on this family */
    derive(next.secret, randomness.seed.secret, fresh, "next seed");
    derive(randomness.pool, randomness.seed.secret, fresh, "pool");
    if (store_seed(&next))
        return -1;
    derive(number, randomness.pool, fresh, "start number");
    memcpy(randomness.start_number, number, sizeof(randomness.start_number));
    memset(seeds, 0, sizeof(seeds));
    randomness.ready = 1;
    return 0;
}

int FM_DebugRandomness_draw(void *context, uint8_t *out, uint32_t bytes)
{
    (void)context;
    while (randomness.ready && bytes) {
        FM_PskTlsSha256 hash;
        uint8_t block[32];
        const uint32_t part = bytes < sizeof(block) ? bytes : (uint32_t)sizeof(block);
        FM_PskTlsSha256_start(&hash);
        FM_PskTlsSha256_add(&hash, randomness.pool, sizeof(randomness.pool));
        FM_PskTlsSha256_add(&hash, &randomness.drawn, sizeof(randomness.drawn));
        hash_moment(&hash, "draw");
        FM_PskTlsSha256_finish(&hash, block);
        ++randomness.drawn;
        memcpy(out, block, part);
        memset(block, 0, sizeof(block));
        out += part;
        bytes -= part;
    }
    return bytes != 0;
}

int FM_DebugRandomness_add(const uint8_t bytes[32])
{
    Seed next;

    if (randomness.added)
        return 0;
    derive(randomness.pool, randomness.pool, bytes, "client pool");
    derive(next.secret, randomness.seed.secret, bytes, "client seed");
    if (store_seed(&next))
        return -1;
    randomness.added = 1;
    return 0;
}

int FM_DebugRandomness_added(void)
{
    return randomness.added;
}

const uint8_t *FM_DebugRandomness_startNumber(void)
{
    return randomness.start_number;
}
