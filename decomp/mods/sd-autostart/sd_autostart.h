/* The block 0 images the installer checks and writes, and its flash routine.
 * SdAutostart_image is generated at build time by gen_image.py from
 * tools/sd_boot/xp4_sd_autostart.py. */
#ifndef SD_AUTOSTART_H
#define SD_AUTOSTART_H

struct SdAutostart_Legacy {
    unsigned int stubSubCrc, uninstalledCrc, patchedCrc;
    unsigned int stubSecondCrc;     /* 0 means erased second subsector */
};

struct SdAutostart_Image {
    unsigned int blockBytes;
    unsigned int stockCrc;          /* CRC32 of the whole block in each state */
    unsigned int patchedCrc;
    unsigned int uninstalledCrc;
    unsigned int redirectOffset;    /* the one stock word the patch changes */
    unsigned int stockWord;
    unsigned int patchedWord;
    unsigned int stubOffset;        /* where the stub starts; erased in stock */
    unsigned int stubBytes;
    unsigned int subsectorBytes;    /* the flash subsector the writes assume */
    /* CRC32 of the two subsectors this installer rewrites, in each state: subsector 0 holds the
     * redirect literal (stock and uninstalled blocks share one), the stub's subsectors hold
     * the stub (stock without, patched and uninstalled with). A buffer is written only when it
     * matches, so a read the driver did not complete (it reports no error) is never written. */
    unsigned int sub0StockCrc, sub0PatchedCrc;
    unsigned int stubSubStockCrc, stubSubPatchedCrc;
    const unsigned char *stub;
    /* The stub may span two subsectors: the first starts at stubOffset, the
     * second at stubSecondOffset (the next subsector). The second half is
     * written and verified first, so an interrupted install leaves the old
     * stub's first half intact and booting. */
    unsigned int stubSecondOffset;
    unsigned int stubSecondStockCrc, stubSecondPatchedCrc;
    /* CRC32 of the patched block with the stub's first subsector masked to
     * erased bytes: an install stopped while that subsector is erased or
     * partly programmed matches it, with the second half written. */
    unsigned int stubRepairCrc;
#ifdef XPP_TARGET
    struct SdAutostart_Legacy legacy[8]; /* X-T20 stubs v1 through v8; zero entries are unused */
    /* Copy-loop redirect (nonzero on bodies where redirectOffset clears bits only):
     * removal clears stubOffset word 0 to removedEntryWord without touching subsector 0. */
    unsigned int stubEntryWord, removedEntryWord, stubSubRemovedCrc;
    /* Whole-block CRCs with stock subsector 0 over the copy-loop stub (for SdAutostart_restoreStock). */
    unsigned int stock0StubCrc, stock0RemovedStubCrc;
    /* Earlier redirect used by legacy v1..v8 stubs (0 when unused). */
    unsigned int legacyRedirectOffset, legacyStockWord, legacyPatchedWord, sub0LegacyPatchedCrc;
#else
    unsigned int stubConfig;        /* where the stub's struct fm_config lies in `stub` */
#endif
};

extern const struct SdAutostart_Image SdAutostart_image;

enum SdAutostart_State { SdAutostart_State_UNKNOWN, SdAutostart_State_STOCK, SdAutostart_State_PATCHED,
                         SdAutostart_State_UNINSTALLED, SdAutostart_State_UNRECOGNIZED, SdAutostart_State_LEGACY_UNINSTALLED,
                         SdAutostart_State_LEGACY_PATCHED,
                         /* Redirect already patched, second stub subsector written, first erased:
                          * an install interrupted between the two stub subsectors. */
                         SdAutostart_State_INCOMPLETE };
enum SdAutostart_Error { SdAutostart_Error_NONE, SdAutostart_Error_DRIVER_NOT_READY = -1,
                         SdAutostart_Error_ERASE_UNIT = -2, SdAutostart_Error_UNRECOGNIZED_BLOCK = -3,
                         SdAutostart_Error_STUB_WRITE = -4, SdAutostart_Error_STUB_VERIFY = -5,
                         SdAutostart_Error_LITERAL_WRITE = -6, SdAutostart_Error_LITERAL_VERIFY = -7,
                         SdAutostart_Error_WOULD_ERASE_STUB = -8, SdAutostart_Error_FINAL_CRC = -9,
                         SdAutostart_Error_SUBSECTOR_MISMATCH = -10,
                         /* Restore: FUJIMOD/BLOCK0.BIN missing, unreadable or short; its CRC32 is not the
                          * stock block's; a subsector write failed; a written subsector reads back different. */
                         SdAutostart_Error_RESTORE_FILE = -11, SdAutostart_Error_RESTORE_IMAGE = -12,
                         SdAutostart_Error_RESTORE_WRITE = -13, SdAutostart_Error_RESTORE_VERIFY = -14,
                         SdAutostart_Error_READ = -15,
                         /* An install refused before any write: the stub would not start this SD card. */
                         SdAutostart_Error_CARD = -16,
                         /* An install refused before any write: no complete backup of internal storage. */
                         SdAutostart_Error_BACKUP = -17,
                         /* A change refused before any write: the battery is too low (sd_autostart_battery.c). */
                         SdAutostart_Error_BATTERY = -18,
                         /* A change refused before any write: the caller's page did not show the message. */
                         SdAutostart_Error_MESSAGE = -19 };

/* What the screen message shows (sd_autostart_message.c): set by sd_autostart.c. The phase is
 * Phase_NONE until a write is pending; the action is one of SdAutostart_Action. */
enum SdAutostart_Phase { SdAutostart_Phase_NONE, SdAutostart_Phase_WORKING, SdAutostart_Phase_DONE,
                         SdAutostart_Phase_FAILED, SdAutostart_Phase_REFUSED,
                         SdAutostart_Phase_BACKUP };
enum SdAutostart_Action { SdAutostart_Action_REMOVE, SdAutostart_Action_INSTALL, SdAutostart_Action_RESTORE };
extern volatile int SdAutostart_phase, SdAutostart_action, SdAutostart_result;
extern volatile int SdAutostart_installedState;
/* 1 from a request until its change is finished. */
extern volatile int SdAutostart_busy;
/* 1 while a refusal is shown (SdAutostart_result says why); SdAutostart_busy is still 1 then. */
extern volatile int SdAutostart_refused;
/* 1 while the request's caller shows its own progress: SdAutostart_messageVisible is 0. */
extern volatile int SdAutostart_quiet;
/* Set to 1, after its request, by a page that shows its own progress and stores the phase whose message is on the display
 * in SdAutostart_drawnPhase: nothing is written before that. 0 again when the change has finished. */
extern volatile int SdAutostart_pageReports;
/* Install (1) or remove (0) from the BOOT SETUP row; 0, or -1 while a change is showing its message.
 * onCompleted: not null when the caller draws its own message, so the screen message stays down;
 * it runs on the timer task when the change is finished (written, failed or already settled; SdAutostart_busy is 0),
 * and once before that when the change is refused (SdAutostart_refused is 1). */
int SdAutostart_request(int install, void (*onCompleted)(void));
/* The two lines a page shows during the backup and a refusal; 0 for the page's own text. */
const char *SdAutostart_pageText(unsigned int line);
void SdAutostart_drawMessage(void);
int SdAutostart_messageVisible(void);
/* The phase of the message drawn last. The installer clears it before a message it waits for. */
extern volatile int SdAutostart_drawnPhase;
/* Ask the stock display for a present, so the message is drawn (redraw_present.c; redraw_none.c elsewhere). */
void SdAutostart_redraw(void);

/* 1 when the redirect literal already has the value the request leaves it with (patched for install,
 * stock for uninstall), read as one 128-byte piece instead of the whole block; *state is PATCHED or STOCK
 * then. Nothing needs writing, and the full classification is skipped: it is 3 x 1024 stock flash reads.
 * 0 when the literal differs or the driver is not ready; the caller then classifies the block. */
int SdAutostart_settled(const struct SdAutostart_Image *image, int install, int *state);

/* 1 when SdAutostart_apply would write flash for this request (install from stock or uninstalled,
 * uninstall from patched), else 0, also for an unrecognized block or a driver that is not ready.
 * *state is the block's SdAutostart_State (UNKNOWN when the driver is not ready). Reads only; the same calling rules as SdAutostart_apply. */
int SdAutostart_needsWrite(const struct SdAutostart_Image *image, int install, int *state);

/* Bring block 0 to the installed (1) or uninstalled (0) state, or leave it when it already is.
 * Returns 0 or an SdAutostart_Error; *before and *after are SdAutostart_State values. A block
 * that is not exactly stock, patched or uninstalled is refused and nothing is written. Blocks
 * the calling task until the flash driver finishes; never call it from an interrupt or the UI thread. */
/* Classify block 0 by the CRC32 of the whole block, writing nothing: 0 and *state set, or
 * SdAutostart_Error_DRIVER_NOT_READY with *state UNKNOWN. The same calling rules as SdAutostart_apply. */
int SdAutostart_check(const struct SdAutostart_Image *image, int *state);
int SdAutostart_apply(const struct SdAutostart_Image *image, int install, int *before, int *after);

#ifdef XPP_TARGET
extern const unsigned char SdAutostart_stockSector[0x1000];
/* For an explicit restore from the independent resident card. The caller
 * supplies the checked stock 4 KiB sector, and leaves the stub untouched. */
int SdAutostart_restoreStock(const struct SdAutostart_Image *image,
                            const unsigned char *stockSector);
#else
/* Restore (the rescue SD card): block 0 is brought back to the stock image from FUJIMOD/BLOCK0.BIN,
 * which the card builder writes from the owner's own update. sd_autostart.c reads the file one
 * subsector at a time into SdAutostart_buffer (one 4 KiB buffer, also the installer's: the two never
 * run together; 64-byte aligned, as SD card DMA reads require). The first pass scans every subsector:
 * SdAutostart_restoreScan adds the buffer to the file's running CRC32, returns the buffer's own CRC32
 * and sets *differs when flash holds something else there. Nothing is written unless the whole file's
 * CRC32 is the stock block's (image->stockCrc). The second pass reads each differing subsector again
 * and SdAutostart_restoreWrite writes it: the buffer must still have the CRC32 the scan recorded, and
 * the subsector must read back equal. The same calling rules as SdAutostart_apply. */
extern unsigned char SdAutostart_buffer[0x1000];
/* The SD card check before an install (sd_autostart_card.c). Step returns 1 while it runs, 0 when the stub would start
 * the card, else a negative reason. Call it on the timer task until it is not 1; it writes nothing. */
void SdAutostart_cardBegin(void);
int SdAutostart_cardStep(void);
/* The backup of internal storage before an install (sd_autostart_backup.c; backup_none.c on a body without one). Step
 * returns 1 while it runs, 0 when it is complete and its SD card is still in the camera, else a negative reason. Call it
 * on the timer task until it is not 1, and once more right before the write; it writes no flash. */
void SdAutostart_backupBegin(void);
int SdAutostart_backupStep(void);
const char *SdAutostart_backupProgress(void);
/* 1 when the battery has too little charge for a flash write (sd_autostart_battery.c; battery_none.c, always 0, on a body
 * whose battery state is not located). Asked right before the first write, after the backup, which uses charge too. */
int SdAutostart_batteryLow(void);
unsigned int SdAutostart_restoreScan(const struct SdAutostart_Image *image, unsigned int index,
                                     unsigned int *blockCrc, int *differs);
int SdAutostart_restoreWrite(const struct SdAutostart_Image *image, unsigned int index, unsigned int expectedCrc);
#endif

#endif
