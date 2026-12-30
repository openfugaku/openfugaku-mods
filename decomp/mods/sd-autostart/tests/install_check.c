/* Host check of an install's order (sd_autostart.c with sd_autostart_backup.c and the real flash routine): the SD card
 * check, the whole backup, then the first flash write; and no flash write after a backup that failed, was canceled, came
 * up short, could not start, or whose SD card is gone. A removal makes no backup. The battery is asked after the backup
 * and right before the first write; too low, an install, a removal and a restore write nothing. The status file reaches the SD card
 * although another job refuses its start, a write fails, or a slow write still holds the text.
 *
 * The internal-data-backup job, the stock timers, the UI queue and the flash are simulated; the flash block is synthetic. */
#include <stdio.h>
#include <string.h>
#include "x70mod.h"
#include "fm_cardio.h"
#include "x70_checksum.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70_screen_overlay.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_json_choices.h"
#include "../../internal-data-backup/xpp/backup.h"
/* The installer sees a constant image; this check fills it at run time. */
#define SdAutostart_image SdAutostart_constantImage
#include "sd_autostart.h"
#undef SdAutostart_image

#define BLOCK 0x20000u
#define SUB 0x1000u
#define REDIRECT 0x8a0u
#define STUB_AT 0x7000u
#define STOCK_WORD 0xf0007260u
#define PATCHED_WORD 0xf0007000u
#define BLOCKS (FM_INTERNAL_STORAGE_BYTES / FM_BACKUP_BLOCK_BYTES)

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    printf("line %d (%s): %s\n", __LINE__, scenario, #condition); failures++; } } while (0)
extern volatile int SdAutostart_after;
static const char *scenario = "setup";

/* ---- Flash ---- */
int nor_flash_write(unsigned int flashAddress, const void *source, unsigned int bytes, int mode);
void nor_flash_read(void *destination, unsigned int flashAddress, unsigned int bytes, int mode);
volatile unsigned int nor_flash_ready = 0x77666555u;
volatile unsigned int nor_flash_sector_size = SUB;
static unsigned char flash[BLOCK], stock[BLOCK], patched[BLOCK], uninstalled[BLOCK], stub[96];
struct SdAutostart_Image SdAutostart_image;
static unsigned int flashWrites, blocksAtFirstWrite;
static int backupEndedAtFirstWrite;

/* ---- The backup job ---- */
struct FM_InternalBackupStatus FM_InternalBackup_status;
static void (*jobDone)(int);
static int jobRuns, jobStarts, jobEnded, jobEndsAt, jobResult, refusals, refusalCode;

void nor_flash_read(void *destination, unsigned int flashAddress, unsigned int bytes, int mode)
{
    (void)mode;
    memcpy(destination, flash + (flashAddress - 0xf0000000u), bytes);
}

int nor_flash_write(unsigned int flashAddress, const void *source, unsigned int bytes, int mode)
{
    (void)mode;
    if (!flashWrites++) {
        blocksAtFirstWrite = FM_InternalBackup_status.blocks;
        backupEndedAtFirstWrite = jobEnded;
    }
    memcpy(flash + (flashAddress - 0xf0000000u), source, bytes);
    return 0;
}

int FM_InternalBackup_start_notify(void (*complete)(int result))
{
    if (refusals) { if (refusals > 0) refusals--; return refusalCode; }
    jobDone = complete;
    jobStarts++;
    jobRuns = 1;
    FM_InternalBackup_status.blocks = 0;
    return 0;
}

static void run_job(void)
{
    if (!jobRuns) return;
    if ((int)FM_InternalBackup_status.blocks < jobEndsAt) { FM_InternalBackup_status.blocks += 64; return; }
    jobRuns = 0;
    jobEnded = 1;
    jobDone(jobResult);
}

/* ---- Camera services ---- */
static int cardStatus, cardReady, swapsAtBlock, uiBlocked, callbacks;
static FM_CardioMedium mounted = 1;
static char status[128], *shownSetting;
static int batteryLow, jobEndedAtBattery;
static const unsigned char *blockFile;
static int statusRefusals, statusFailures, statusHeld, statusWrites, statusTries;
static struct FM_CardioJob *heldJob;
static char *heldText, heldCopy[128];
static struct x70_timer *timers[4];
static void (*timerCalls[4])(void);
static void (*posts[8])(void);
static unsigned int postCount;
static struct x70_settings_file *settings;

void SdAutostart_cardBegin(void) {}
int SdAutostart_cardStep(void) { return cardStatus; }
int SdAutostart_batteryLow(void) { jobEndedAtBattery = jobEnded; return batteryLow; }
/* The LCD: the message is drawn `drawAfter` ticks after it is due, never when negative; not visible: the caller's page
 * shows the progress. dueTicks and drawnTicks count from there to the first flash write. A page that reports says after
 * `pageAfter` ticks that the message of a phase is on the display, never when negative. */
volatile int SdAutostart_drawnPhase;
extern volatile int SdAutostart_pageReports;
static int visible, drawAfter, dueTicks, drawnTicks, pageAfter, pagePhase, pageTicks, refusalTicks;
int SdAutostart_messageVisible(void) { return visible; }
static void display(void)
{
    if (SdAutostart_pageReports) {
        if (pagePhase != SdAutostart_phase) { pagePhase = SdAutostart_phase; pageTicks = 0; }
        if (pageAfter >= 0 && pageTicks++ >= pageAfter) SdAutostart_drawnPhase = pagePhase;
        refusalTicks += SdAutostart_refused && SdAutostart_drawnPhase == SdAutostart_Phase_REFUSED;
    }
    if (SdAutostart_phase != SdAutostart_Phase_WORKING || flashWrites) return;
    if (SdAutostart_drawnPhase == SdAutostart_Phase_WORKING) drawnTicks++;
    if (visible && drawAfter >= 0 && dueTicks >= drawAfter) SdAutostart_drawnPhase = SdAutostart_Phase_WORKING;
    dueTicks++;
}
void SdAutostart_drawMessage(void) {}
void SdAutostart_redraw(void) {}
int x70_screen_overlay_register_foreground(void (*draw)(void), int (*visible)(void))
{ (void)draw; (void)visible; return 0; }
int FM_Cardio_ready(void) { return cardReady; }
FM_CardioMedium FM_CardioCurrentMedium(void) { return cardReady ? mounted : 0; }
enum FM_CardioMediumStatus FM_CardioCheckMedium(FM_CardioMedium medium)
{
    if (!medium) return FM_CARDIO_NO_MEDIUM;
    if (medium != mounted) return FM_CARDIO_STALE_MEDIUM;
    return cardReady ? FM_CARDIO_MEDIUM_OK : FM_CARDIO_NO_MEDIUM;
}
int FM_Cardio_readAt(struct FM_CardioJob *job, const char *folder, const char *name, char *buffer, int size,
                       unsigned int offset)
{
    (void)folder; (void)name;
    if (!blockFile) return -1;
    memcpy(buffer, blockFile + offset, (unsigned int)size);
    job->length = size;
    job->state = FM_CARDIO_DONE;
    return 0;
}
void FM_Cardio_abandon(struct FM_CardioJob *job) { (void)job; }
int FM_Cardio_write(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                     char *text, int length)
{
    (void)folder; (void)name;
    statusTries++;
    CHECK(job->state != FM_CARDIO_BUSY);
    if (statusRefusals) { if (statusRefusals > 0) statusRefusals--; return -1; }
    if (medium != mounted) return -1;
    if (statusFailures) { statusFailures--; job->state = FM_CARDIO_FAILED; return 0; }
    statusWrites++;
    if (statusHeld) {
        memcpy(heldCopy, text, (unsigned int)length);
        heldCopy[length] = 0;
        heldJob = job; heldText = text;
        job->state = FM_CARDIO_BUSY;
        return 0;
    }
    memcpy(status, text, (unsigned int)length);
    status[length] = 0;
    job->state = FM_CARDIO_DONE;
    return 0;
}
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms, void (*callback)(void))
{
    int index = 0;
    (void)id; (void)ms;
    while (timers[index] && timers[index] != timer) index++;
    timers[index] = timer;
    timerCalls[index] = callback;
    timer->running = 1;
    return 0;
}
int x70_timer_stop(struct x70_timer *timer) { timer->running = 0; return 0; }
void x70_callback_issued(void) { callbacks++; }
void x70_callback_returned(void) { callbacks--; }
int x70_menu_post(void (*callback)(void)) { posts[postCount++ % 8] = callback; return 0; }
int x70_settings_start(struct x70_settings_file *file, int ms) { (void)ms; settings = file; return 0; }
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket)
{
    struct x70_json_writer writer = {0};
    (void)ticket;
    settings = file;
    settings->encode(&writer);
}
void x70_json_text(struct x70_json_writer *writer, const char *text) { (void)writer; shownSetting = (char *)text; }
static const char *parsedText;
int x70_json_parse(struct x70_json *json, const char *text, int length, jsmntok_t *tokens, int count)
{
    (void)json; (void)length;
    if (!tokens || count < 2) return -1;
    parsedText = text;
    tokens[0].type = JSMN_OBJECT;
    tokens[0].size = !strcmp(text, "{}") ? 0 : 1;
    return 1;
}
int x70_json_find(const struct x70_json *json, int object, const char *key)
{
    (void)json; (void)object;
    return parsedText && strstr(parsedText, key) ? 1 : -1;
}
int FM_JsonBoolean(const struct x70_json *json, int token)
{
    (void)json;
    if (token < 0 || !parsedText) return -22;
    return strstr(parsedText, "true") ? 1 : strstr(parsedText, "false") ? 0 : -22;
}

/* ---- One request ---- */
static int completions;
static void completed(void) { completions++; }

static void ticks(int count)
{
    while (count--) {
        for (int index = 0; index < 4; index++)
            if (timers[index] && timers[index]->running) timerCalls[index]();
        if (!uiBlocked)
            while (postCount) { void (*call)(void) = posts[0]; postCount--; memmove(posts, posts + 1, sizeof posts - sizeof posts[0]); call(); }
        run_job();
        display();
        if (swapsAtBlock && (int)FM_InternalBackup_status.blocks >= swapsAtBlock) { mounted++; swapsAtBlock = 0; }
        if (heldJob && !--statusHeld) {
            CHECK(!memcmp(heldText, heldCopy, strlen(heldCopy)));     /* stock still read the text until now */
            strcpy(status, heldCopy);
            heldJob->state = FM_CARDIO_DONE;
            heldJob = 0;
        }
    }
}

static void begin(const char *name, const unsigned char *block)
{
    ticks(200);         /* the last change's outcome goes away */
    scenario = name;
    memcpy(flash, block, BLOCK);
    memset(&FM_InternalBackup_status, 0, sizeof FM_InternalBackup_status);
    flashWrites = 0;
    blocksAtFirstWrite = 0;
    jobRuns = jobStarts = jobEnded = jobResult = refusals = completions = 0;
    backupEndedAtFirstWrite = 0;
    jobEndsAt = BLOCKS;
    refusalCode = FM_BACKUP_BUSY;
    cardStatus = 0;
    cardReady = 1;
    swapsAtBlock = uiBlocked = 0;
    batteryLow = jobEndedAtBattery = 0;
    visible = drawAfter = dueTicks = drawnTicks = 0;
    SdAutostart_pageReports = pageAfter = pagePhase = pageTicks = refusalTicks = 0;
    blockFile = 0;
    status[0] = 0;
    statusRefusals = statusFailures = statusHeld = statusWrites = statusTries = 0;
    CHECK(!SdAutostart_busy);
}

static int same(const char *line, unsigned int index)
{
    const char *text = SdAutostart_pageText(index);
    return line ? text && !strcmp(text, line) : !text;
}

/* Nothing was written to `block`, and the page, the status file, the setting and the row say so. */
static void refused_on(const unsigned char *block, int error, const char *line, const char *text)
{
    int installed = block == patched;
    for (int count = 0; count < 400 && !SdAutostart_refused; count++) ticks(1);
    CHECK(SdAutostart_refused && SdAutostart_busy && SdAutostart_phase == SdAutostart_Phase_REFUSED);
    CHECK(same(line, 0) && same("NOTHING WAS CHANGED", 1));
    CHECK(completions == 1);
    ticks(200);
    CHECK(!flashWrites && !memcmp(flash, block, BLOCK));
    CHECK(SdAutostart_result == error);
    CHECK(SdAutostart_after == (installed ? SdAutostart_State_PATCHED : SdAutostart_State_STOCK));
    CHECK(!strcmp(status, text));
    CHECK(!strcmp(shownSetting, "{}") && SdAutostart_installedState == installed);
    CHECK(!SdAutostart_busy && !SdAutostart_refused && same(0, 0) && completions == 2);
    CHECK(callbacks == uiBlocked);
}

static void refused(int error, const char *line, const char *text) { refused_on(stock, error, line, text); }

#define NO_BACKUP SdAutostart_Error_BACKUP, "THE BACKUP DID NOT FINISH", \
    "BEFORE STOCK\r\nAFTER STOCK\r\nRESULT -17\r\nTHE BACKUP DID NOT FINISH. NOTHING WAS CHANGED.\r\n"

static void put(unsigned char *at, unsigned int value)
{
    for (int index = 0; index < 4; index++) at[index] = (unsigned char)(value >> 8 * index);
}

static void setup(void)
{
    unsigned int index;
    memset(stock, 0xff, BLOCK);
    for (index = 0; index < STUB_AT; index++) stock[index] = (unsigned char)(index * 7 + 3);
    put(stock + REDIRECT, STOCK_WORD);
    for (index = 0; index < sizeof stub; index++) stub[index] = (unsigned char)(0x20 + index);
    memcpy(patched, stock, BLOCK);
    put(patched + REDIRECT, PATCHED_WORD);
    memcpy(patched + STUB_AT, stub, sizeof stub);
    memcpy(uninstalled, patched, BLOCK);
    put(uninstalled + REDIRECT, STOCK_WORD);
    SdAutostart_image = (struct SdAutostart_Image){
        BLOCK, x70_crc32(stock, BLOCK), x70_crc32(patched, BLOCK), x70_crc32(uninstalled, BLOCK), REDIRECT, STOCK_WORD,
        PATCHED_WORD, STUB_AT, sizeof stub, SUB, x70_crc32(stock, SUB), x70_crc32(patched, SUB),
        x70_crc32(stock + STUB_AT, SUB), x70_crc32(patched + STUB_AT, SUB), stub, 0, 0, 0, 0, 0};
}

int main(void)
{
    setup();

    begin("install", stock);
    CHECK(SdAutostart_request(1, completed) == 0);
    ticks(5);
    CHECK(jobStarts == 1 && jobRuns && !flashWrites);
    CHECK(SdAutostart_phase == SdAutostart_Phase_BACKUP && same("BACKING UP INTERNAL DATA", 0) && !same("00%", 1));
    CHECK(SdAutostart_request(0, 0) == -1);         /* no other change meanwhile */
    ticks(100);
    CHECK(flashWrites && backupEndedAtFirstWrite && blocksAtFirstWrite == BLOCKS);
    CHECK(SdAutostart_result == 0 && !memcmp(flash, patched, BLOCK) && SdAutostart_installedState == 1);
    CHECK(completions == 1 && !strcmp(shownSetting, "{}"));      /* an install is never saved */

    begin("removal", patched);
    CHECK(SdAutostart_request(0, completed) == 0);
    ticks(100);
    CHECK(!jobStarts && SdAutostart_result == 0 && !memcmp(flash, uninstalled, BLOCK));
    CHECK(!strcmp(shownSetting, "{\"enabled\":false}"));

    /* The write waits for its message, which has then been drawn for a whole tick; at most 8 ticks for a display that
     * draws nothing. A page of the caller's that does not report always gets those. The message of the change before does not count. */
#define ANNOUNCED(name, block, install, after, due, drawn) do { begin(name, block); visible = 1; drawAfter = after; \
        SdAutostart_drawnPhase = SdAutostart_Phase_WORKING; CHECK(SdAutostart_request(install, completed) == 0); ticks(100); \
        CHECK(flashWrites && SdAutostart_result == 0 && dueTicks == due && drawnTicks == drawn); } while (0)
    ANNOUNCED("message drawn at once", patched, 0, 0, 2, 1);
    ANNOUNCED("message drawn late", patched, 0, 3, 5, 1);
    ANNOUNCED("message drawn late, install", stock, 1, 3, 5, 1);
#if !FM_SD_AUTOSTART_MESSAGE_REQUIRED
    ANNOUNCED("display off", patched, 0, -1, 8, 0);
#endif
    begin("the caller's page", patched);
    CHECK(SdAutostart_request(0, completed) == 0);
    ticks(100);
    CHECK(flashWrites && dueTicks == 8);

    /* A page that reports: no write before its message is on the display, and none at all when it never gets there. */
#define PAGE(name, block, install, after) do { begin(name, block); pageAfter = after; SdAutostart_drawnPhase = SdAutostart_Phase_WORKING; \
        CHECK(SdAutostart_request(install, completed) == 0); SdAutostart_pageReports = 1; } while (0)
#define NO_MESSAGE(state) SdAutostart_Error_MESSAGE, "NO MESSAGE ON THE SCREEN", \
        "BEFORE " state "\r\nAFTER " state "\r\nRESULT -19\r\nTHE MESSAGE DID NOT REACH THE SCREEN. NOTHING WAS CHANGED.\r\n"
    PAGE("page shows the message at once", patched, 0, 0);
    ticks(100);
    CHECK(flashWrites && drawnTicks >= 1 && dueTicks <= 3);
    PAGE("page shows the message late", stock, 1, 12);
    ticks(120);
    CHECK(flashWrites && drawnTicks >= 1 && dueTicks >= 13 && SdAutostart_result == 0);
    PAGE("page never shows the message", stock, 1, -1);
    refused(NO_MESSAGE("STOCK"));
    CHECK(backupEndedAtFirstWrite == 0 && jobEnded);
    PAGE("page never shows the message of a removal", patched, 0, -1);
    refused_on(patched, NO_MESSAGE("INSTALLED"));
    PAGE("a refusal stays 5 s on the display", stock, 1, 6);
    cardStatus = -5;
    ticks(100);
    CHECK(!flashWrites && refusalTicks >= 19 && refusalTicks <= 21);
#if FM_SD_AUTOSTART_MESSAGE_REQUIRED
    /* The mod's own message where the target requires it, a change from SETTINGS.JSN: the same rule. */
#define OWN(name, block, install, after) do { begin(name, block); visible = 1; drawAfter = after; \
        SdAutostart_drawnPhase = SdAutostart_Phase_WORKING; CHECK(SdAutostart_request(install, completed) == 0); } while (0)
    OWN("own message drawn at once", patched, 0, 0);
    ticks(100);
    CHECK(flashWrites && dueTicks == 2 && drawnTicks == 1 && SdAutostart_result == 0);
    OWN("own message drawn after 3 s", stock, 1, 12);
    ticks(120);
    CHECK(flashWrites && dueTicks == 14 && drawnTicks == 1 && SdAutostart_result == 0);
    OWN("the display draws nothing, install", stock, 1, -1);
    refused(NO_MESSAGE("STOCK"));
    OWN("the display draws nothing, removal", patched, 0, -1);
    refused_on(patched, NO_MESSAGE("INSTALLED"));
#endif

    /* The page closes 3 s into the wait: the installer's own message has to be drawn too, however late it is. */
    PAGE("the page closes, the installer's own message is drawn", patched, 0, -1);
    drawAfter = 15;
    ticks(13);
    CHECK(!flashWrites && dueTicks >= 11);
    visible = 1;
    ticks(100);
    CHECK(flashWrites && dueTicks >= 16 && drawnTicks >= 1 && SdAutostart_result == 0 && !SdAutostart_pageReports);
    PAGE("the page closes, no message is drawn", patched, 0, -1);
    drawAfter = -1;
    ticks(13);
    visible = 1;
    refused_on(patched, NO_MESSAGE("INSTALLED"));

    /* The camera goes off during the backup: whatever was saved by then asks for nothing at the next power-on. */
    begin("off during the backup", stock);
    CHECK(SdAutostart_request(1, completed) == 0);
    ticks(5);
    CHECK(jobRuns && !flashWrites);
    FM_NativeSettingsRequestSave(settings, 0);      /* the file as a save at this moment would write it */
    CHECK(!strcmp(shownSetting, "{}"));

    begin("already installed", patched);
    CHECK(SdAutostart_request(1, completed) == 0);
    ticks(100);
    CHECK(!jobStarts && !flashWrites && SdAutostart_result == 0);

    /* The status file: one try is not enough. */
#define SETTLED "BEFORE INSTALLED\r\nAFTER INSTALLED\r\nRESULT 0\r\n"
#define REPORTED(name, ...) do { begin(name, patched); __VA_ARGS__; CHECK(SdAutostart_request(1, completed) == 0); \
                                 ticks(100); CHECK(!strcmp(status, SETTLED) && statusWrites == 1); } while (0)
    REPORTED("status file written once", (void)0);
    REPORTED("another SD card job runs", statusRefusals = 20);
    REPORTED("status write fails", statusFailures = 3);
    begin("SD card never free", patched);
    statusRefusals = -1;
    CHECK(SdAutostart_request(1, completed) == 0);
    ticks(400);
    CHECK(!statusWrites && statusTries == 120);
    begin("SD card swapped before the status file is written", patched);
    statusRefusals = 20;
    CHECK(SdAutostart_request(1, completed) == 0);
    ticks(10);
    CHECK(statusTries && statusRefusals);
    mounted++;
    ticks(400);
    CHECK(!statusRefusals && !statusWrites && !status[0]);
    begin("both status files refused at first", stock);
    statusRefusals = 40;
    CHECK(SdAutostart_request(1, completed) == 0);
    ticks(200);
    CHECK(!strcmp(status, "BEFORE STOCK\r\nAFTER INSTALLED\r\nRESULT 0\r\n") && !memcmp(flash, patched, BLOCK));
    begin("a new change while the last status file is written", patched);
    statusHeld = 30;
    CHECK(SdAutostart_request(1, completed) == 0);
    ticks(5);
    CHECK(heldJob && SdAutostart_request(0, completed) == 0);
    ticks(100);
    CHECK(!strcmp(status, "BEFORE INSTALLED\r\nAFTER REMOVED\r\nRESULT 0\r\n"));

    begin("SD card that cannot start", stock);
    cardStatus = -5;
    CHECK(SdAutostart_request(1, completed) == 0);
    ticks(1);
    CHECK(!jobStarts);
    refused(SdAutostart_Error_CARD, "THIS SD CARD CANNOT START BY ITSELF",
            "BEFORE STOCK\r\nAFTER STOCK\r\nRESULT -16\r\nSD CARD CANNOT START BY ITSELF. NOTHING WAS CHANGED.\r\n");

    begin("busy start", stock);
    refusals = 10;
    CHECK(SdAutostart_request(1, completed) == 0);
    ticks(100);
    CHECK(jobStarts == 1 && flashWrites && backupEndedAtFirstWrite && !memcmp(flash, patched, BLOCK));

    /* Each way to end up without a backup. */
#define REFUSAL(name, ...) do { begin(name, stock); __VA_ARGS__; CHECK(SdAutostart_request(1, completed) == 0); \
                                refused(NO_BACKUP); } while (0)
    REFUSAL("write error, as on a full SD card", jobEndsAt = 256, jobResult = -5);
    REFUSAL("canceled", jobEndsAt = 128, jobResult = FM_BACKUP_CANCELED);
    REFUSAL("wrapped reads", jobResult = FM_BACKUP_WRAP);
    REFUSAL("blocks missing without an error", jobEndsAt = BLOCKS - 64);
    REFUSAL("positive error", jobResult = 5);
    REFUSAL("no memory", refusals = -1, refusalCode = FM_BACKUP_MEMORY);
    REFUSAL("never ready to start", refusals = -1);
    REFUSAL("UI task never answers", uiBlocked = 1);
    uiBlocked = 0;
    ticks(5);
    CHECK(!jobStarts && !callbacks);        /* and an answer that comes too late starts no backup */
    REFUSAL("SD card swapped during the backup", swapsAtBlock = 256);

    /* The SD card goes between the finished backup and the write. */
    begin("SD card out before the write", stock);
    CHECK(SdAutostart_request(1, completed) == 0);
    while (SdAutostart_phase != SdAutostart_Phase_WORKING && !flashWrites) ticks(1);
    CHECK(jobEnded && !flashWrites);
    cardReady = 0;
    ticks(10);
    CHECK(!flashWrites && SdAutostart_result == SdAutostart_Error_BACKUP && !memcmp(flash, stock, BLOCK));

    /* Check-only and restore-when-already-stock must still publish SdAutostart_installedState so
     * BOOT SETUP never stays locked at -1 after running them. */
    begin("check on stock publishes installedState 0", stock);
    SdAutostart_installedState = -1;
    CHECK(settings->decode("{\"check\":true}", 14) == 1);
    settings->applied(1);
    ticks(25);
    CHECK(!flashWrites && SdAutostart_result == 0 && SdAutostart_after == SdAutostart_State_STOCK);
    CHECK(SdAutostart_installedState == 0);
    CHECK(!strcmp(status, "BEFORE STOCK\r\nAFTER STOCK\r\nRESULT 0\r\n"));

    begin("restore on already-stock publishes installedState 0", stock);
    SdAutostart_installedState = -1;
    CHECK(settings->decode("{\"restore\":true}", 16) == 1);
    settings->applied(1);
    ticks(25);
    CHECK(!flashWrites && SdAutostart_result == 0 && SdAutostart_after == SdAutostart_State_STOCK);
    CHECK(SdAutostart_installedState == 0);
    CHECK(!strcmp(status, "BEFORE STOCK\r\nAFTER STOCK\r\nRESULT 0\r\n"));

    begin("check on patched publishes installedState 1", patched);
    SdAutostart_installedState = -1;
    CHECK(settings->decode("{\"check\":true}", 14) == 1);
    settings->applied(1);
    ticks(25);
    CHECK(!flashWrites && SdAutostart_result == 0 && SdAutostart_after == SdAutostart_State_PATCHED);
    CHECK(SdAutostart_installedState == 1);
    CHECK(!strcmp(status, "BEFORE INSTALLED\r\nAFTER INSTALLED\r\nRESULT 0\r\n"));

    /* Clear handled via removal, then verify check on uninstalled publishes installedState 0. */
    begin("remove before uninstalled check", patched);
    CHECK(SdAutostart_request(0, completed) == 0);
    ticks(100);
    CHECK(SdAutostart_result == 0 && SdAutostart_installedState == 0);

    begin("check on uninstalled publishes installedState 0", uninstalled);
    SdAutostart_installedState = -1;
    CHECK(settings->decode("{\"check\":true}", 14) == 1);
    settings->applied(1);
    ticks(25);
    CHECK(!flashWrites && SdAutostart_result == 0 && SdAutostart_after == SdAutostart_State_UNINSTALLED);
    CHECK(SdAutostart_installedState == 0);
    CHECK(!strcmp(status, "BEFORE REMOVED\r\nAFTER REMOVED\r\nRESULT 0\r\n"));

    /* The battery went low during the backup: the next choice, with a charged one, installs. */
#define BATTERY(state) SdAutostart_Error_BATTERY, "CHARGE THE BATTERY FIRST", \
    "BEFORE " state "\r\nAFTER " state "\r\nRESULT -18\r\nCHARGE THE BATTERY FIRST. NOTHING WAS CHANGED.\r\n"
    begin("low battery after the backup", stock);
    CHECK(SdAutostart_request(1, completed) == 0);
    ticks(5);
    CHECK(jobRuns);
    batteryLow = 1;
    refused(BATTERY("STOCK"));
    CHECK(jobEnded && jobEndedAtBattery);
    begin("charged again", stock);
    CHECK(SdAutostart_request(1, completed) == 0);
    ticks(100);
    CHECK(jobEndedAtBattery && SdAutostart_result == 0 && !memcmp(flash, patched, BLOCK));

    begin("low battery, removal", patched);
    batteryLow = 1;
    CHECK(SdAutostart_request(0, completed) == 0);
    refused_on(patched, BATTERY("INSTALLED"));

    /* The rescue SD card keeps its setting, so it tries again at the next start. */
    begin("low battery, restore", patched);
    batteryLow = 1;
    blockFile = stock;
    CHECK(settings->decode("{\"restore\":true}", 16) == 1);
    settings->applied(1);
    for (int count = 0; count < 400 && SdAutostart_phase != SdAutostart_Phase_REFUSED; count++) ticks(1);
    CHECK(SdAutostart_phase == SdAutostart_Phase_REFUSED && SdAutostart_result == SdAutostart_Error_BATTERY);
    CHECK(!flashWrites && !memcmp(flash, patched, BLOCK));
    FM_NativeSettingsRequestSave(settings, 0);
    CHECK(!strcmp(shownSetting, "{\"restore\":true}"));

    if (failures) printf("%d failures\n", failures);
    return failures != 0;
}
