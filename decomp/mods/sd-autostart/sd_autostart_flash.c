/* The flash side of the SD autostart installer: classify block 0, write it through the stock
 * driver and verify. Nothing here knows settings, the card or the task it runs on.
 *
 * Block 0 is read in 128-byte pieces (the CPU path: a driver call with an aligned buffer and more
 * than 255 bytes would use DMA) and checked by CRC32 against the three images the build
 * generated: stock, patched, and uninstalled (stock redirect literal, stub still present).
 *
 * A subsector is written only after its buffer, read back from flash, matches the CRC32 the build
 * generated for that state, and again after the change matches the target state's: the driver's
 * read returns no status, so a write is tied to verified content, never to one word.
 *
 * Install the stub over erased bytes, or on X-T20 replace the recognized legacy
 * subsector after the stock redirect has been restored. Then rewrite
 * subsector 0 with the redirect to the stub. Uninstall restores the stock
 * redirect and leaves the stub. Every write is read back, and the final
 * block CRC32 must equal the target image's. */
#include "x70mod.h"
#include "x70_checksum.h"
#include "sd_autostart.h"

/* Stock flash driver bindings are supplied by the build target. */
extern int nor_flash_write(unsigned int flashAddress, const void *source, unsigned int bytes, int mode);
extern volatile unsigned int nor_flash_ready;
extern volatile unsigned int nor_flash_sector_size;

#define FLASH_WINDOW 0xf0000000u
#define FLASH_READY 0x77666555u
#define SUBSECTOR_BYTES 0x1000u
#define STALE 0xa5
/* The driver's last argument: nonzero lets an erase wait for its completion on an event flag that a stock software timer
 * sets, which a caller running on the timer task would never see; zero polls the flash status in the caller instead. */
#define FLASH_POLLED 0

/* The XP4 read reports no error. A read it skips leaves this pattern. */
static void SdAutostart_fill(unsigned char *destination, unsigned int bytes)
{
    for (unsigned int index = 0; index < bytes; index++) destination[index] = STALE;
}

#ifdef XPP_TARGET
extern int flash_read_wait(void *destination, unsigned int flashAddress, unsigned int bytes, unsigned int mode);
#define PIECE_BYTES SUBSECTOR_BYTES
#define BUFFER_ALIGNMENT 64u
/* A failed XPP transfer can leave a late owner of its buffer. Keep
 * both static buffers reserved and refuse any subsequent access. */
static int transferFailed;
#ifdef SD_AUTOSTART_TEST
/* A host check models the next boot (a later power-on) in the same process. */
void SdAutostart_test_reset(void) { transferFailed = 0; }
#endif

static int SdAutostart_readPiece(unsigned int offset, unsigned char *destination)
{
    if (transferFailed) return 0;
    SdAutostart_fill(destination, PIECE_BYTES);
    transferFailed = flash_read_wait(destination, FLASH_WINDOW + offset, PIECE_BYTES, FLASH_POLLED) != 0;
    return !transferFailed;
}

static int SdAutostart_writeSubsector(unsigned int offset, const unsigned char *source)
{
    if (transferFailed || (offset != 0 && offset != SUBSECTOR_BYTES && offset != 2u * SUBSECTOR_BYTES)) return 1;
    transferFailed = nor_flash_write(FLASH_WINDOW + offset, source, SUBSECTOR_BYTES, FLASH_POLLED) != 0;
    return transferFailed;
}

#else
extern void nor_flash_read(void *destination, unsigned int flashAddress, unsigned int bytes, int mode);
#define PIECE_BYTES 128u
#define BUFFER_ALIGNMENT 32u

static int SdAutostart_readPiece(unsigned int offset, unsigned char *destination)
{
    SdAutostart_fill(destination, PIECE_BYTES);
    nor_flash_read(destination, FLASH_WINDOW + offset, PIECE_BYTES, FLASH_POLLED);
    return 1;
}

static int SdAutostart_writeSubsector(unsigned int offset, const unsigned char *source)
{
    return nor_flash_write(FLASH_WINDOW + offset, source, SUBSECTOR_BYTES, FLASH_POLLED);
}
#endif

/* The step the installer has reached, for a run that does not return (tests read it from guest memory). */
volatile unsigned int SdAutostart_progress;

static unsigned char piece[PIECE_BYTES] __attribute__((aligned(BUFFER_ALIGNMENT)));
#ifdef XPP_TARGET
static unsigned char subsector[SUBSECTOR_BYTES] __attribute__((aligned(BUFFER_ALIGNMENT)));
#else
/* The stock driver only reads the source with the CPU: it compares it with, and copies it to, its own buffer and programs
 * from there. So a cached address the driver never saw before is fine. First used 5 s after the settings start. */
unsigned char SdAutostart_buffer[SUBSECTOR_BYTES] __attribute__((aligned(64))) X70_DATA_REGION_LATE(sd_autostart_buffer);
#define subsector SdAutostart_buffer
#endif

static int SdAutostart_readFlash(unsigned int offset, unsigned char *destination, unsigned int bytes)
{
    for (unsigned int done = 0; done < bytes; done += PIECE_BYTES)
        if (!SdAutostart_readPiece(offset + done, destination + done)) return 0;
    return 1;
}

static int SdAutostart_blockCrc(const struct SdAutostart_Image *image, unsigned int *crc)
{
    *crc = 0;
    for (unsigned int offset = 0; offset < image->blockBytes; offset += PIECE_BYTES) {
        if (!SdAutostart_readPiece(offset, piece)) return 0;
        *crc = x70_crc32_update(*crc, piece, PIECE_BYTES);
    }
    return 1;
}

static unsigned int SdAutostart_readWord(const unsigned char *bytes);

static void SdAutostart_writeWord(unsigned char *bytes, unsigned int value);

/* Whole-block CRC with the stub's first subsector treated as erased and the
 * redirect literal as patched: the state an interrupted first-half write
 * leaves on a fresh install (stock literal) and on an upgrade (patched). */
static int SdAutostart_repairCrc(const struct SdAutostart_Image *image, unsigned int *crc)
{
    unsigned int base = image->stubOffset & ~(SUBSECTOR_BYTES - 1);
    *crc = 0;
    for (unsigned int offset = 0; offset < image->blockBytes; offset += PIECE_BYTES) {
        if (offset == base) {
            for (unsigned int index = 0; index < PIECE_BYTES; index++)
                subsector[index] = 0xff;
            *crc = x70_crc32_update(*crc, subsector, PIECE_BYTES);
            continue;
        }
        if (!SdAutostart_readPiece(offset, piece)) return 0;
        if (offset == 0 && image->redirectOffset < PIECE_BYTES)
            SdAutostart_writeWord(piece + image->redirectOffset, image->patchedWord);
        *crc = x70_crc32_update(*crc, piece, PIECE_BYTES);
    }
    return 1;
}

static int SdAutostart_classify(const struct SdAutostart_Image *image, unsigned int crc,
                                const struct SdAutostart_Legacy **legacy)
{
    *legacy = 0;
    if (crc == image->stockCrc) return SdAutostart_State_STOCK;
    if (crc == image->patchedCrc) return SdAutostart_State_PATCHED;
    if (crc == image->uninstalledCrc) return SdAutostart_State_UNINSTALLED;
#ifdef XPP_TARGET
    for (unsigned int i = 0; i < sizeof(image->legacy) / sizeof(image->legacy[0]); ++i) {
        const struct SdAutostart_Legacy *candidate = &image->legacy[i];
        if (!candidate->stubSubCrc) continue;
        if (crc == candidate->uninstalledCrc) {
            *legacy = candidate;
            return SdAutostart_State_LEGACY_UNINSTALLED;
        }
        if (crc == candidate->patchedCrc) {
            *legacy = candidate;
            return SdAutostart_State_LEGACY_PATCHED;
        }
    }
#endif
    return SdAutostart_State_UNRECOGNIZED;
}

static int SdAutostart_spansSubsectors(const struct SdAutostart_Image *image)
{
    const unsigned int start = image->stubOffset & (SUBSECTOR_BYTES - 1);
    return image->stubBytes > SUBSECTOR_BYTES - start;
}

static int SdAutostart_state(const struct SdAutostart_Image *image,
                            const struct SdAutostart_Legacy **legacy)
{
    unsigned int crc;
    *legacy = 0;
    if (!SdAutostart_blockCrc(image, &crc)) return SdAutostart_State_UNKNOWN;
    int state = SdAutostart_classify(image, crc, legacy);
#ifdef XPP_TARGET
    /* If installation stopped after the second half, validate the whole
     * block outside the first half before attempting to repair it. */
    if (state != SdAutostart_State_UNRECOGNIZED || !SdAutostart_spansSubsectors(image))
        return state;
    if (!SdAutostart_readFlash(image->stubSecondOffset, subsector, SUBSECTOR_BYTES))
        return SdAutostart_State_UNKNOWN;
    if (x70_crc32(subsector, SUBSECTOR_BYTES) != image->stubSecondPatchedCrc)
        return state;
    if (!SdAutostart_readFlash(0, subsector, SUBSECTOR_BYTES))
        return SdAutostart_State_UNKNOWN;
    unsigned int word = SdAutostart_readWord(subsector + image->redirectOffset);
    if (word != (unsigned int)image->patchedWord && word != (unsigned int)image->stockWord)
        return state;
    unsigned int repair;
    if (!SdAutostart_repairCrc(image, &repair)) return SdAutostart_State_UNKNOWN;
    if (repair != image->stubRepairCrc) return state;
    if (word == (unsigned int)image->patchedWord) {
        unsigned int base = image->stubOffset & ~(SUBSECTOR_BYTES - 1);
        if (!SdAutostart_readFlash(base, subsector, SUBSECTOR_BYTES))
            return SdAutostart_State_UNKNOWN;
        unsigned int first = x70_crc32(subsector, SUBSECTOR_BYTES);
        for (unsigned int i = 0; i < sizeof(image->legacy) / sizeof(image->legacy[0]); ++i) {
            const struct SdAutostart_Legacy *candidate = &image->legacy[i];
            if (candidate->stubSubCrc && first == candidate->stubSubCrc) {
                *legacy = candidate;
                return SdAutostart_State_LEGACY_PATCHED;
            }
        }
    }
    return SdAutostart_State_INCOMPLETE;
#else
    return state;
#endif
}

/* Whether the flash at `offset` equals `expected` over `bytes`. */
static int SdAutostart_matches(unsigned int offset, const unsigned char *expected, unsigned int bytes)
{
    for (unsigned int done = 0; done < bytes; done += PIECE_BYTES) {
        if (!SdAutostart_readPiece(offset + done, piece)) return 0;
        for (unsigned int index = 0; index < PIECE_BYTES; index++)
            if (piece[index] != expected[done + index]) return 0;
    }
    return 1;
}

static unsigned int SdAutostart_readWord(const unsigned char *bytes)
{
    return bytes[0] | (unsigned int)bytes[1] << 8 | (unsigned int)bytes[2] << 16 | (unsigned int)bytes[3] << 24;
}

static void SdAutostart_writeWord(unsigned char *bytes, unsigned int value)
{
    for (int index = 0; index < 4; index++) bytes[index] = (unsigned char)(value >> 8 * index);
}

/* Replace a verified stub subsector (or two) over erased bytes, a copy-loop
 * removed stub, or a known older stub. The second subsector is written and
 * verified first: an interrupted install leaves the old stub's first subsector
 * (where its entry and code start) intact, and an old stub never reads past
 * that subsector. */
static int SdAutostart_installStub(const struct SdAutostart_Image *image,
                                 const struct SdAutostart_Legacy *upgrade,
                                 int fromRemoved)
{
    unsigned int base = image->stubOffset & ~(SUBSECTOR_BYTES - 1), at = image->stubOffset - base;
    unsigned int first = image->stubBytes;
    if (first > SUBSECTOR_BYTES - at) first = SUBSECTOR_BYTES - at;
    unsigned int second = image->stubBytes - first;
    if (second > SUBSECTOR_BYTES) return SdAutostart_Error_WOULD_ERASE_STUB;
    /* The second subsector goes first: erase it only if it holds neither the
     * erased bytes a stock block has nor this image's own second half (or an
     * upgraded two-subsector legacy stub's second half). */
    if (second) {
#ifndef XPP_TARGET
        return SdAutostart_Error_WOULD_ERASE_STUB;
#else
        if (image->stubSecondOffset != base + SUBSECTOR_BYTES ||
                image->stubSecondOffset > image->blockBytes - SUBSECTOR_BYTES)
            return SdAutostart_Error_WOULD_ERASE_STUB;
        if (!SdAutostart_readFlash(image->stubSecondOffset, subsector, SUBSECTOR_BYTES))
            return SdAutostart_Error_READ;
        unsigned int current = x70_crc32(subsector, SUBSECTOR_BYTES);
        unsigned int legacySecond = upgrade ? upgrade->stubSecondCrc : 0u;
        if (current != image->stubSecondStockCrc && current != image->stubSecondPatchedCrc &&
                (!legacySecond || current != legacySecond))
            return SdAutostart_Error_SUBSECTOR_MISMATCH;
        if (current != image->stubSecondPatchedCrc) {
            for (unsigned int index = 0; index < SUBSECTOR_BYTES; index++)
                subsector[index] = 0xff;
            for (unsigned int index = 0; index < second; index++)
                subsector[index] = image->stub[first + index];
            if (x70_crc32(subsector, SUBSECTOR_BYTES) != image->stubSecondPatchedCrc)
                return SdAutostart_Error_SUBSECTOR_MISMATCH;
            SdAutostart_progress = 1;
            if (SdAutostart_writeSubsector(image->stubSecondOffset, subsector))
                return SdAutostart_Error_STUB_WRITE;
            SdAutostart_progress = 2;
            if (!SdAutostart_matches(image->stubSecondOffset, subsector, SUBSECTOR_BYTES))
                return SdAutostart_Error_STUB_VERIFY;
        }
#endif
    }
    if (!SdAutostart_readFlash(base, subsector, SUBSECTOR_BYTES)) return SdAutostart_Error_READ;
    unsigned int sourceCrc = upgrade ? upgrade->stubSubCrc : image->stubSubStockCrc;
#ifdef XPP_TARGET
    if (fromRemoved) sourceCrc = image->stubSubRemovedCrc;
#else
    (void)fromRemoved;
#endif
    if (x70_crc32(subsector, SUBSECTOR_BYTES) != sourceCrc) return SdAutostart_Error_SUBSECTOR_MISMATCH;
    for (unsigned int index = 0; index < first; index++) {
        if (!upgrade && !fromRemoved && subsector[at + index] != 0xff)
            return SdAutostart_Error_WOULD_ERASE_STUB;
        subsector[at + index] = image->stub[index];
    }
    if (upgrade || fromRemoved)
        for (unsigned int index = at + first; index < SUBSECTOR_BYTES; ++index)
            subsector[index] = 0xff;
    if (x70_crc32(subsector, SUBSECTOR_BYTES) != image->stubSubPatchedCrc) return SdAutostart_Error_SUBSECTOR_MISMATCH;
    SdAutostart_progress = 3;
    if (SdAutostart_writeSubsector(base, subsector)) return SdAutostart_Error_STUB_WRITE;
    SdAutostart_progress = 4;
    return SdAutostart_matches(base, subsector, SUBSECTOR_BYTES) ? 0 : SdAutostart_Error_STUB_VERIFY;
}

/* An INCOMPLETE install: the second half and the rest of the block are the
 * patched image, the redirect is patched, and the first half is erased or
 * partly programmed. Rewrite it over the driver's erase and verify. */
static int SdAutostart_rewriteLiteral(const struct SdAutostart_Image *image,
                                     unsigned int from, unsigned int to);

static int SdAutostart_repairStub(const struct SdAutostart_Image *image)
{
    unsigned int base = image->stubOffset & ~(SUBSECTOR_BYTES - 1), at = image->stubOffset - base;
    unsigned int first = image->stubBytes;
    unsigned int repair;
    if (first > SUBSECTOR_BYTES - at) first = SUBSECTOR_BYTES - at;
    if (!SdAutostart_readFlash(image->stubSecondOffset, subsector, SUBSECTOR_BYTES))
        return SdAutostart_Error_READ;
    if (x70_crc32(subsector, SUBSECTOR_BYTES) != image->stubSecondPatchedCrc)
        return SdAutostart_Error_SUBSECTOR_MISMATCH;
    if (!SdAutostart_repairCrc(image, &repair)) return SdAutostart_Error_READ;
    if (repair != image->stubRepairCrc) return SdAutostart_Error_SUBSECTOR_MISMATCH;
    for (unsigned int index = 0; index < SUBSECTOR_BYTES; index++)
        subsector[index] = 0xff;
    for (unsigned int index = 0; index < first; index++)
        subsector[at + index] = image->stub[index];
    if (x70_crc32(subsector, SUBSECTOR_BYTES) != image->stubSubPatchedCrc)
        return SdAutostart_Error_SUBSECTOR_MISMATCH;
    SdAutostart_progress = 3;
    if (SdAutostart_writeSubsector(base, subsector)) return SdAutostart_Error_STUB_WRITE;
    SdAutostart_progress = 4;
    if (!SdAutostart_matches(base, subsector, SUBSECTOR_BYTES)) return SdAutostart_Error_STUB_VERIFY;
    /* A fresh install stopped during the first half still has the stock
     * literal; finish the literal rewrite as the normal install would. */
    if (!SdAutostart_readFlash(0, subsector, SUBSECTOR_BYTES)) return SdAutostart_Error_READ;
    if (SdAutostart_readWord(subsector + image->redirectOffset) == (unsigned int)image->stockWord)
        return SdAutostart_rewriteLiteral(image, image->stockWord, image->patchedWord);
    return 0;
}

/* Subsector 0 with one checked word changed from `from` to `to`. When
 * `noErase` is nonzero, refuses any transition that sets a NOR bit (0 -> 1). */
static int SdAutostart_rewriteSub0Word(unsigned int offset, unsigned int from, unsigned int to,
                                       unsigned int sourceCrc, unsigned int targetCrc, int noErase)
{
    unsigned char *word = subsector + offset;
    if (offset > SUBSECTOR_BYTES - 4u) return SdAutostart_Error_SUBSECTOR_MISMATCH;
    if (noErase && (to & ~from)) return SdAutostart_Error_WOULD_ERASE_STUB;
    if (!SdAutostart_readFlash(0, subsector, SUBSECTOR_BYTES)) return SdAutostart_Error_READ;
    if (SdAutostart_readWord(word) != from || x70_crc32(subsector, SUBSECTOR_BYTES) != sourceCrc)
        return SdAutostart_Error_SUBSECTOR_MISMATCH;
    SdAutostart_writeWord(word, to);
    if (x70_crc32(subsector, SUBSECTOR_BYTES) != targetCrc) return SdAutostart_Error_SUBSECTOR_MISMATCH;
    SdAutostart_progress = 5;
    if (SdAutostart_writeSubsector(0, subsector)) return SdAutostart_Error_LITERAL_WRITE;
    SdAutostart_progress = 6;
    return SdAutostart_matches(0, subsector, SUBSECTOR_BYTES) ? 0 : SdAutostart_Error_LITERAL_VERIFY;
}

static int SdAutostart_rewriteLiteral(const struct SdAutostart_Image *image, unsigned int from, unsigned int to)
{
    unsigned int sourceCrc = from == image->stockWord ? image->sub0StockCrc : image->sub0PatchedCrc;
    unsigned int targetCrc = from == image->stockWord ? image->sub0PatchedCrc : image->sub0StockCrc;
    int noErase = 0;
#ifdef XPP_TARGET
    noErase = image->removedEntryWord != 0;
#endif
    return SdAutostart_rewriteSub0Word(image->redirectOffset, from, to, sourceCrc, targetCrc, noErase);
}

#ifdef XPP_TARGET
/* Copy-loop removal: clear word 0 of the stub subsector so it branches directly
 * to fm_stock_copy. Only clears bits (1 -> 0); subsector 0 is never touched. */
static int SdAutostart_disableStubEntry(const struct SdAutostart_Image *image)
{
    unsigned int base = image->stubOffset;
    if ((base & (SUBSECTOR_BYTES - 1u)) || (image->removedEntryWord & ~image->stubEntryWord))
        return SdAutostart_Error_WOULD_ERASE_STUB;
    if (!SdAutostart_readFlash(base, subsector, SUBSECTOR_BYTES)) return SdAutostart_Error_READ;
    if (SdAutostart_readWord(subsector) != image->stubEntryWord ||
            x70_crc32(subsector, SUBSECTOR_BYTES) != image->stubSubPatchedCrc)
        return SdAutostart_Error_SUBSECTOR_MISMATCH;
    SdAutostart_writeWord(subsector, image->removedEntryWord);
    if (x70_crc32(subsector, SUBSECTOR_BYTES) != image->stubSubRemovedCrc)
        return SdAutostart_Error_SUBSECTOR_MISMATCH;
    SdAutostart_progress = 5;
    if (SdAutostart_writeSubsector(base, subsector)) return SdAutostart_Error_LITERAL_WRITE;
    SdAutostart_progress = 6;
    return SdAutostart_matches(base, subsector, SUBSECTOR_BYTES) ? 0 : SdAutostart_Error_LITERAL_VERIFY;
}
#endif

static int SdAutostart_change(const struct SdAutostart_Image *image, int install, int before,
                             const struct SdAutostart_Legacy *legacy)
{
    int status = 0;
    unsigned int crc;
    if (before == SdAutostart_State_UNKNOWN) return SdAutostart_Error_READ;
    if (before == SdAutostart_State_UNRECOGNIZED) return SdAutostart_Error_UNRECOGNIZED_BLOCK;
#ifdef XPP_TARGET
    if (image->removedEntryWord) {
        if (install) {
            if (before == SdAutostart_State_PATCHED) return 0;
            if (before == SdAutostart_State_INCOMPLETE) {
                if ((status = SdAutostart_repairStub(image))) return status;
                goto settled;
            }
            if (before == SdAutostart_State_UNINSTALLED) {
                if ((status = SdAutostart_installStub(image, 0, 1))) return status;
                goto settled;
            }
            if (before == SdAutostart_State_LEGACY_PATCHED) {
                if (!image->legacyPatchedWord) return SdAutostart_Error_UNRECOGNIZED_BLOCK;
                if ((status = SdAutostart_rewriteSub0Word(image->legacyRedirectOffset,
                                                          image->legacyPatchedWord, image->legacyStockWord,
                                                          image->sub0LegacyPatchedCrc, image->sub0StockCrc, 1)))
                    return status;
            }
            if ((status = SdAutostart_installStub(image, legacy, 0))) return status;
            if ((status = SdAutostart_rewriteLiteral(image, image->stockWord, image->patchedWord))) return status;
        } else {
            if (before == SdAutostart_State_PATCHED) {
                if ((status = SdAutostart_disableStubEntry(image))) return status;
            } else if (before == SdAutostart_State_LEGACY_PATCHED) {
                if (!image->legacyPatchedWord) return SdAutostart_Error_UNRECOGNIZED_BLOCK;
                if ((status = SdAutostart_rewriteSub0Word(image->legacyRedirectOffset,
                                                          image->legacyPatchedWord, image->legacyStockWord,
                                                          image->sub0LegacyPatchedCrc, image->sub0StockCrc, 1)))
                    return status;
            } else {
                return 0;
            }
        }
        goto settled;
    }
#endif
    if (install) {
        if (before == SdAutostart_State_PATCHED) return 0;
        if (before == SdAutostart_State_LEGACY_PATCHED && !SdAutostart_spansSubsectors(image))
            return SdAutostart_Error_UNRECOGNIZED_BLOCK;
        if (before == SdAutostart_State_INCOMPLETE) {
            if ((status = SdAutostart_repairStub(image))) return status;
            goto settled;
        }
        if (before == SdAutostart_State_STOCK || legacy) {
            if ((status = SdAutostart_installStub(image, legacy, 0))) return status;
            /* A legacy patched block already redirects to the stub; only its
             * subsectors were upgraded. */
            if (before == SdAutostart_State_LEGACY_PATCHED) goto settled;
        }
        if ((status = SdAutostart_rewriteLiteral(image, image->stockWord, image->patchedWord))) return status;
    } else {
        if (before != SdAutostart_State_PATCHED && before != SdAutostart_State_LEGACY_PATCHED) return 0;
        if ((status = SdAutostart_rewriteLiteral(image, image->patchedWord, image->stockWord))) return status;
    }
settled:
    if (!SdAutostart_blockCrc(image, &crc)) return SdAutostart_Error_READ;
    unsigned int targetCrc = install ? image->patchedCrc : image->uninstalledCrc;
    if (!install && before == SdAutostart_State_LEGACY_PATCHED) targetCrc = legacy->uninstalledCrc;
    return crc == targetCrc ? 0 : SdAutostart_Error_FINAL_CRC;
}

int SdAutostart_settled(const struct SdAutostart_Image *image, int install, int *state)
{
    unsigned int base = image->redirectOffset & ~(PIECE_BYTES - 1);
    unsigned int word;
    *state = SdAutostart_State_UNKNOWN;
    if (nor_flash_ready != FLASH_READY || nor_flash_sector_size != SUBSECTOR_BYTES ||
        image->subsectorBytes != SUBSECTOR_BYTES) return 0;
    if (!SdAutostart_readPiece(base, piece)) return 0;
#ifdef XPP_TARGET
    if (image->removedEntryWord) {
        if (image->legacyPatchedWord && image->legacyRedirectOffset < PIECE_BYTES &&
                SdAutostart_readWord(piece + image->legacyRedirectOffset) == image->legacyPatchedWord) {
            if (!install) return 0;
            *state = SdAutostart_State_LEGACY_PATCHED;
            return 1;
        }
        word = SdAutostart_readWord(piece + (image->redirectOffset - base));
        if (word == image->stockWord) {
            if (install) return 0;
            *state = SdAutostart_State_STOCK;
            return 1;
        }
        if (word != image->patchedWord) return 0;
        if (!SdAutostart_readPiece(image->stubOffset, piece)) return 0;
        unsigned int entry = SdAutostart_readWord(piece);
        if (entry == image->stubEntryWord) {
            if (!install) return 0;
            *state = SdAutostart_State_PATCHED;
            return 1;
        }
        if (entry == image->removedEntryWord) {
            if (install) return 0;
            *state = SdAutostart_State_UNINSTALLED;
            return 1;
        }
        return 0;
    }
#endif
    word = SdAutostart_readWord(piece + (image->redirectOffset - base));
    if (word != (install ? image->patchedWord : image->stockWord)) return 0;
    *state = install ? SdAutostart_State_PATCHED : SdAutostart_State_STOCK;
    return 1;
}

int SdAutostart_needsWrite(const struct SdAutostart_Image *image, int install, int *state)
{
    *state = SdAutostart_State_UNKNOWN;
    if (nor_flash_ready != FLASH_READY || nor_flash_sector_size != SUBSECTOR_BYTES ||
        image->subsectorBytes != SUBSECTOR_BYTES) return 0;
    const struct SdAutostart_Legacy *legacy;
    *state = SdAutostart_state(image, &legacy);
    return install ? *state == SdAutostart_State_STOCK || *state == SdAutostart_State_UNINSTALLED ||
                         *state == SdAutostart_State_LEGACY_UNINSTALLED
                   : *state == SdAutostart_State_PATCHED || *state == SdAutostart_State_LEGACY_PATCHED;
}

int SdAutostart_check(const struct SdAutostart_Image *image, int *state)
{
    *state = SdAutostart_State_UNKNOWN;
    if (nor_flash_ready != FLASH_READY || nor_flash_sector_size != SUBSECTOR_BYTES ||
        image->subsectorBytes != SUBSECTOR_BYTES) return SdAutostart_Error_DRIVER_NOT_READY;
    const struct SdAutostart_Legacy *legacy;
    *state = SdAutostart_state(image, &legacy);
    return *state == SdAutostart_State_UNKNOWN ? SdAutostart_Error_READ : 0;
}

#ifndef XPP_TARGET
static int SdAutostart_driverReady(const struct SdAutostart_Image *image)
{
    return nor_flash_ready == FLASH_READY && nor_flash_sector_size == SUBSECTOR_BYTES &&
           image->subsectorBytes == SUBSECTOR_BYTES;
}

unsigned int SdAutostart_restoreScan(const struct SdAutostart_Image *image, unsigned int index,
                                     unsigned int *blockCrc, int *differs)
{
    *blockCrc = x70_crc32_update(*blockCrc, subsector, SUBSECTOR_BYTES);
    *differs = index * SUBSECTOR_BYTES >= image->blockBytes || !SdAutostart_driverReady(image) ||
               !SdAutostart_matches(index * SUBSECTOR_BYTES, subsector, SUBSECTOR_BYTES);
    return x70_crc32(subsector, SUBSECTOR_BYTES);
}

int SdAutostart_restoreWrite(const struct SdAutostart_Image *image, unsigned int index, unsigned int expectedCrc)
{
    unsigned int offset = index * SUBSECTOR_BYTES;
    if (!SdAutostart_driverReady(image)) return SdAutostart_Error_DRIVER_NOT_READY;
    if (offset >= image->blockBytes || x70_crc32(subsector, SUBSECTOR_BYTES) != expectedCrc)
        return SdAutostart_Error_RESTORE_IMAGE;
    SdAutostart_progress = 10 + index;
    if (nor_flash_write(FLASH_WINDOW + offset, subsector, SUBSECTOR_BYTES, FLASH_POLLED))
        return SdAutostart_Error_RESTORE_WRITE;
    return SdAutostart_matches(offset, subsector, SUBSECTOR_BYTES) ? 0 : SdAutostart_Error_RESTORE_VERIFY;
}

#endif

int SdAutostart_apply(const struct SdAutostart_Image *image, int install, int *before, int *after)
{
    int status;
    *before = *after = SdAutostart_State_UNKNOWN;
    if (nor_flash_ready != FLASH_READY) return SdAutostart_Error_DRIVER_NOT_READY;
    if (nor_flash_sector_size != SUBSECTOR_BYTES || image->subsectorBytes != SUBSECTOR_BYTES)
        return SdAutostart_Error_ERASE_UNIT;
    SdAutostart_progress = 1;
    const struct SdAutostart_Legacy *legacy;
    *before = SdAutostart_state(image, &legacy);
    SdAutostart_progress = 2;
    status = SdAutostart_change(image, install, *before, legacy);
    SdAutostart_progress = 7;
    *after = SdAutostart_state(image, &legacy);
    SdAutostart_progress = 8;
    return status;
}

#ifdef XPP_TARGET
int SdAutostart_restoreStock(const struct SdAutostart_Image *image,
                            const unsigned char *stockSector)
{
    if (nor_flash_ready != FLASH_READY) return SdAutostart_Error_DRIVER_NOT_READY;
    if (nor_flash_sector_size != SUBSECTOR_BYTES || image->subsectorBytes != SUBSECTOR_BYTES)
        return SdAutostart_Error_ERASE_UNIT;
    if (x70_crc32(stockSector, SUBSECTOR_BYTES) != image->sub0StockCrc)
        return SdAutostart_Error_SUBSECTOR_MISMATCH;

    const struct SdAutostart_Legacy *legacy;
    /* A block the installer recognizes needs no erase of subsector 0: a removed or absent stub already
     * boots stock, and an installed one is removed by clearing bits. Only a damaged subsector 0 goes on. */
    if (image->removedEntryWord) {
        int healthy = SdAutostart_state(image, &legacy);
        if (healthy == SdAutostart_State_UNKNOWN) return SdAutostart_Error_READ;
        if (healthy != SdAutostart_State_UNRECOGNIZED && healthy != SdAutostart_State_INCOMPLETE)
            return SdAutostart_change(image, 0, healthy, legacy);
    }

    /* Verify the whole block with the supplied first sector substituted.
     * This admits interrupted sector-0 erases/programs only when the rest
     * of block 0 is the registered stock or installed image. */
    unsigned int crc = image->sub0StockCrc;
    for (unsigned int offset = SUBSECTOR_BYTES; offset < image->blockBytes;
         offset += SUBSECTOR_BYTES) {
        if (!SdAutostart_readPiece(offset, piece)) return SdAutostart_Error_READ;
        crc = x70_crc32_update(crc, piece, SUBSECTOR_BYTES);
    }
    int state = SdAutostart_classify(image, crc, &legacy);
    int copyLoopMatch = image->removedEntryWord &&
        ((image->stock0StubCrc && crc == image->stock0StubCrc) ||
         (image->stock0RemovedStubCrc && crc == image->stock0RemovedStubCrc));
    if (state != SdAutostart_State_STOCK && state != SdAutostart_State_UNINSTALLED &&
        state != SdAutostart_State_LEGACY_UNINSTALLED && !copyLoopMatch)
        return SdAutostart_Error_UNRECOGNIZED_BLOCK;
    if (!SdAutostart_readPiece(0, piece)) return SdAutostart_Error_READ;
    unsigned int index;
    for (index = 0; index < SUBSECTOR_BYTES; ++index)
        if (piece[index] != stockSector[index]) break;
    if (index == SUBSECTOR_BYTES) return 0;
    for (index = 0; index < SUBSECTOR_BYTES; ++index)
        subsector[index] = stockSector[index];
    if (SdAutostart_writeSubsector(0, subsector)) return SdAutostart_Error_LITERAL_WRITE;
    return SdAutostart_matches(0, subsector, SUBSECTOR_BYTES) ? 0 : SdAutostart_Error_LITERAL_VERIFY;
}
#endif
