/* Whether the autostart stub would start the SD card in the camera. An install asks before it writes flash: with a
 * card the stub refuses, the camera would start stock and the write would do nothing for the user.
 *
 * The tests and the file layout are the stub's own (firmware/x-processor-4/sd-autostart/sd_autostart_card.h), and its
 * limits are read from the stub image the installer is about to write. The stub: ffinit.bin holds at least
 * prefix_bytes and at most 1 MiB; its ffinit_config names RAM 0 and ffboot.bin's size and CRC32; ffboot.bin has
 * exactly that size, that CRC32 and the flash loader's header.
 *
 * One 4 KiB read per call, into the installer's own buffer: the two never run together. */
#include "x70mod.h"
#include "fm_cardio.h"
#include "x70_checksum.h"
#include "sd_autostart.h"
#include "../../../firmware/x-processor-4/sd-autostart/sd_autostart_card.h"

#define PIECE_BYTES ((unsigned int)sizeof SdAutostart_buffer)
/* Starts refused in a row (another SD card job runs) before the check gives up: 10 s at one call each 10 ms. */
#define MAX_REFUSED_STARTS 1000

typedef const struct fm_config StubConfig;
typedef const unsigned int FileWord __attribute__((may_alias));

enum { Stage_INIT, Stage_INIT_END, Stage_BOOT, Stage_BOOT_END };
X70_SHARED static struct FM_CardioJob job;
static unsigned int stage, offset, size, crc, expectedCrc;
static int reading, refusedStarts;

void SdAutostart_cardBegin(void)
{
    StubConfig *stub = (StubConfig *)(SdAutostart_image.stub + SdAutostart_image.stubConfig);
    stage = Stage_INIT;
    offset = stub->config_offset & ~(PIECE_BYTES - 1);
    crc = 0;
    reading = refusedStarts = 0;
}

/* What the finished read of `got` bytes says: 1 when the next one can start, else SdAutostart_cardStep's value. */
static int SdAutostart_cardPiece(StubConfig *stub, unsigned int got)
{
    if (stage == Stage_INIT) {
        FileWord *config = (FileWord *)(SdAutostart_buffer + (stub->config_offset - offset));
        if (offset + got < stub->prefix_bytes) return -2;
        if (config[0] != stub->ram_dest) return -4;
        size = config[1];
        expectedCrc = config[2];
        if (FM_AUTOSTART_SIZE_REFUSED(size, *stub)) return -5;
        offset = FM_AUTOSTART_INIT_MAX_BYTES;
    } else if (stage == Stage_INIT_END) {
        if (got) return -2;
        offset = 0;
    } else if (stage == Stage_BOOT) {
        unsigned int left = size - offset;
        if (got != (left < PIECE_BYTES ? left : PIECE_BYTES)) return -3;
        if (!offset && FM_AUTOSTART_HEADER_REFUSED((FileWord *)(SdAutostart_buffer + FM_AUTOSTART_HEADER_OFFSET), size))
            return -8;
        crc = x70_crc32_update(crc, SdAutostart_buffer, got);
        offset += got;
        if (offset < size) return 1;
        if (crc != expectedCrc) return -7;
    } else {
        return got ? -3 : 0;
    }
    stage++;
    return 1;
}

int SdAutostart_cardStep(void)
{
    if (reading) {
        int status;
        if (job.state == FM_CARDIO_BUSY) return 1;
        reading = 0;
        /* A read that starts at or past the end of the file fails or returns nothing. */
        status = SdAutostart_cardPiece((StubConfig *)(SdAutostart_image.stub + SdAutostart_image.stubConfig),
                                       job.state == FM_CARDIO_DONE ? (unsigned int)job.length : 0);
        if (status != 1) return status;
    }
    if (!FM_Cardio_ready()) return -1;
    if (FM_Cardio_readAt(&job, "", stage < Stage_BOOT ? "FFINIT.BIN" : "FFBOOT.BIN", (char *)SdAutostart_buffer,
                           (int)PIECE_BYTES, offset))
        return ++refusedStarts < MAX_REFUSED_STARTS ? 1 : -1;
    refusedStarts = 0;
    reading = 1;
    return 1;
}
