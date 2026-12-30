/* Host check of the installer's SD card test (sd_autostart_card.c) against a simulated SD card, for each file the
 * stub would refuse and for the reads around it. */
#include <stdio.h>
#include <string.h>
#include "fm_cardio.h"
#include "x70_checksum.h"
#include "sd_autostart.h"
#include "../../../../firmware/x-processor-4/sd-autostart/sd_autostart_card.h"

#define PREFIX 0x4800u
#define CONFIG 0x4580u
#define LIMIT 0x10000u

unsigned char SdAutostart_buffer[0x1000] __attribute__((aligned(4)));
/* The body's limits, 32 bytes into the stub image as the block builder puts them. */
static const struct { unsigned int code[8]; struct fm_config config; } stub = {
    .config = {.prefix_bytes = PREFIX, .config_offset = CONFIG, .max_boot_bytes = LIMIT},
};
const struct SdAutostart_Image SdAutostart_image = {.stub = (const unsigned char *)&stub, .stubConfig = 32};
static unsigned char init[FM_AUTOSTART_INIT_MAX_BYTES + 1], boot[LIMIT + 8];
static unsigned int initBytes, bootBytes;
static int cardReady, refuseStarts, failAt, reads, polls, failures;
static struct FM_CardioJob *running;

int FM_Cardio_ready(void) { return cardReady; }

int FM_Cardio_readAt(struct FM_CardioJob *job, const char *folder, const char *name, char *buffer, int length,
                       unsigned int offset)
{
    const int isInit = !strcmp(name, "FFINIT.BIN");
    const unsigned int bytes = isInit ? initBytes : bootBytes;
    if (refuseStarts) { if (refuseStarts > 0) refuseStarts--; return -1; }
    if (folder[0] || (!isInit && strcmp(name, "FFBOOT.BIN")) || length != 0x1000) failures++;
    job->length = offset < bytes ? (bytes - offset < 0x1000u ? (int)(bytes - offset) : 0x1000) : 0;
    memset(buffer, 0xee, 0x1000);
    if (job->length) memcpy(buffer, (isInit ? init : boot) + offset, (unsigned int)job->length);
    job->state = FM_CARDIO_BUSY;
    running = job;
    if (++reads == failAt) job->length = -1;
    return 0;
}

static void header(unsigned int magic, unsigned int version, unsigned int bytes)
{
    unsigned int words[4] = {magic, version, 0, bytes};
    memcpy(boot + FM_AUTOSTART_HEADER_OFFSET, words, sizeof words);
}

static void config(unsigned int destination, unsigned int bytes)
{
    unsigned int words[3] = {destination, bytes, x70_crc32(boot, bytes <= sizeof boot ? bytes : sizeof boot)};
    memcpy(init + CONFIG, words, sizeof words);
}

static void good(unsigned int bytes)
{
    unsigned int index;
    for (index = 0; index < sizeof boot; index++) boot[index] = (unsigned char)(index * 13 + index / 256);
    memset(init, 0x5a, sizeof init);
    initBytes = PREFIX;
    bootBytes = bytes;
    header(FM_AUTOSTART_HEADER_MAGIC, FM_AUTOSTART_HEADER_VERSION, bytes);
    config(0, bytes);
    cardReady = 1;
    refuseStarts = failAt = reads = 0;
}

static int check(void)
{
    int status;
    SdAutostart_cardBegin();
    for (polls = 0; polls < 5000; polls++) {
        status = SdAutostart_cardStep();
        if (status != 1) return status;
        /* A read takes one more call to finish. */
        if (running && polls % 2) {
            running->state = running->length < 0 ? FM_CARDIO_FAILED : FM_CARDIO_DONE;
            running = 0;
        }
    }
    return 2;
}

#define EXPECT(want) do { int got = check(); if (got != (want)) { \
    printf("line %d: %d, expected %d\n", __LINE__, got, (want)); failures++; } running = 0; } while (0)

int main(void)
{
    good(0x3004); EXPECT(0);
    good(0x3000); EXPECT(0);
    good(FM_AUTOSTART_HEADER_OFFSET + 0x20); EXPECT(0);
    good(LIMIT); EXPECT(0);
    good(0x3004); initBytes = FM_AUTOSTART_INIT_MAX_BYTES; EXPECT(0);

    /* ffinit.bin. */
    good(0x3004); initBytes = 0; EXPECT(-2);
    good(0x3004); initBytes = PREFIX - 1; EXPECT(-2);
    good(0x3004); initBytes = FM_AUTOSTART_INIT_MAX_BYTES + 1; EXPECT(-2);
    good(0x3004); config(0x100, 0x3004); EXPECT(-4);
    /* The size it names: the full SD card is above the limit, and ffboot.bin is then not read. */
    good(0x3004); config(0, LIMIT + 4); EXPECT(-5);
    if (reads != 1) failures++;
    good(0x3004); config(0, 0x3002); EXPECT(-5);
    good(0x3004); config(0, FM_AUTOSTART_HEADER_OFFSET + 0x1c); EXPECT(-5);

    /* ffboot.bin. */
    good(0x3004); bootBytes = 0; EXPECT(-3);
    good(0x3004); bootBytes = 0x3000; EXPECT(-3);
    good(0x3004); bootBytes = 0x3005; EXPECT(-3);
    good(0x3000); bootBytes = 0x3001; EXPECT(-3);
    good(0x3004); boot[0x2fff] ^= 1; EXPECT(-7);
    good(0x3004); header(0, 1, 0x3004); config(0, 0x3004); EXPECT(-8);
    good(0x3004); header(FM_AUTOSTART_HEADER_MAGIC, 2, 0x3004); config(0, 0x3004); EXPECT(-8);
    good(0x3004); header(FM_AUTOSTART_HEADER_MAGIC, 1, 0x3000); config(0, 0x3004); EXPECT(-8);

    /* The SD card: gone, a failed read, another job in the way for a while and for good. */
    good(0x3004); cardReady = 0; EXPECT(-1);
    good(0x3004); failAt = 4; EXPECT(-3);
    good(0x3004); refuseStarts = 20; EXPECT(0);
    good(0x3004); refuseStarts = -1; EXPECT(-1);

    if (failures) printf("%d failures\n", failures);
    return failures != 0;
}
