/* SD autostart installer for the X-Processor 4.
 *
 * FUJIMOD/SETTINGS.JSN section "sd_autostart" {"enabled": true | false} installs or removes the
 * SD autostart patch of internal flash block 0 (firmware/x-processor-4/sd-autostart/README.md).
 * {"restore": true} is the rescue SD card's: it writes the stock block 0 back from
 * FUJIMOD/BLOCK0.BIN (sd_autostart.h). An absent or empty section does nothing. The change runs once, 5 s after the section is read,
 * from a one-shot stock timer: the callback runs on the stock timer task, because the stock flash
 * driver blocks its caller for the length of an erase and must not run in an interrupt or on the
 * UI thread. The delay lets boot and the first screens finish first. A request the redirect literal
 * already satisfies reads one 128-byte piece and no more: scanning the whole block takes three passes of
 * 1024 stock flash reads, which kept the timer task busy for seconds on every boot. The flash work is
 * sd_autostart_flash.c; this file is the setting, the timer and the status file.
 *
 * An install that would write flash first checks that the stub would start this SD card (sd_autostart_card.c), then
 * backs up internal storage to it (sd_autostart_backup.c). If either fails, nothing is written, the message and the status file say so, and the section leaves SETTINGS.JSN: the setting must not
 * claim an install that did not happen, nor repeat the message at every power-on. The same goes for an install or a
 * removal whose first write finds the battery too low (sd_autostart_battery.c). */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_lifetime.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_json_choices.h"
#include "fm_cardio.h"
#include "x70_screen_overlay.h"
#include "sd_autostart.h"

#define STATUS_FOLDER "FUJIMOD"
#define STATUS_NAME "AUTOSTRT.TXT"
/* The rescue SD card's stock block 0, read one subsector per SD card job. */
#define BLOCK_NAME "BLOCK0.BIN"
#define MAX_SUBSECTORS 32
/* One periodic stock timer drives the run in steps of TICK_MS, started when the setting is read: no
 * timer is started from a timer callback. The change starts RUN_TICKS after that. When it will
 * write flash, the status file first says RESULT PENDING and the message is shown; the write
 * follows WRITE_TICKS later, and waits until the message has been drawn for a whole tick, which the LCD needs to take
 * the frame. The message has PAGE_TICKS where a page says what it shows (SdAutostart_pageReports) and where the target
 * requires the mod's own message (FM_SD_AUTOSTART_MESSAGE_REQUIRED): the write never comes before it, and without it the change is
 * refused. Elsewhere a display that draws nothing holds the write back DRAWN_TICKS and no longer, as does a page that does
 * not say what it shows.
 * The outcome stays OUTCOME_TICKS.
 * The message is cleared at the latest BACKSTOP_TICKS after it appeared. */
#define TICK_MS 250
#define RUN_TICKS 20
#define WRITE_TICKS 2
#define DRAWN_TICKS 8
#define PAGE_TICKS 20
/* A target fact: 1 on a body that is known to draw the message on request, also on a still screen (redraw_present.c). A
 * change then writes nothing before the message is drawn. */
#ifndef FM_SD_AUTOSTART_MESSAGE_REQUIRED
#define FM_SD_AUTOSTART_MESSAGE_REQUIRED 0
#endif
#define OUTCOME_TICKS 12
#define BACKSTOP_TICKS 120
#define REFUSED_TICKS 20
/* The SD card check reads 4 KiB per call, about 200 times for a release, so it has a faster timer. That one starts
 * with the request, for the same reason as the other, and stops itself once the request is past the check. */
#define CARD_TICK_MS 10
/* A restore's SD card read may take this long before the restore fails. Where lib/cardio has a watchdog it ends a
 * lost job first (40 s); X-Processor 4 bodies have none, so this is the only limit there. */
#define READ_TICKS 200
/* A status file that did not reach the SD card is tried again this long: 30 s. */
#define REPORT_TICKS 120

/* The wanted state: -1 not chosen, 0 uninstalled, 1 installed, CHECK report only, RESTORE the stock
 * block from the rescue SD card. Written by the settings decoder. */
#define CHECK 2
#define RESTORE 3
static volatile int wanted = -1;
static int handled = -2;

/* Outcome, for the status file and for tests. */
X70_SHARED volatile int SdAutostart_before, SdAutostart_after, SdAutostart_result, SdAutostart_runs;
/* The screen message (sd_autostart_message.c): its phase, and 1 install or 0 remove. */
X70_SHARED volatile int SdAutostart_phase, SdAutostart_action;
/* 0 when the last try at the status file was started, else why not (-1 no card, or FM_Cardio_write's refusal). */
X70_SHARED volatile int SdAutostart_reportResult;
/* The installed state the BOOT SETUP row shows: -1 not read yet, 0 MANUAL, 1 AUTOMATIC. Read from
 * block 0 on the timer task (one 128-byte piece) and corrected after every change. */
X70_SHARED volatile int SdAutostart_installedState = -1;
/* 1 from a BOOT SETUP request until its change is finished (written, failed or found already
 * settled): the Focal menu shows its do-not-turn-off message meanwhile. */
X70_SHARED volatile int SdAutostart_busy;
/* 1 while a request's caller shows its own progress: the screen message stays down. */
X70_SHARED volatile int SdAutostart_quiet;
/* 1 during a change whose page stores the phase whose message is on the display in SdAutostart_drawnPhase. */
X70_SHARED volatile int SdAutostart_pageReports;
/* 1 while a refusal is shown; the reasons of two of them, from SdAutostart_cardStep and SdAutostart_backupStep. */
X70_SHARED volatile int SdAutostart_refused, SdAutostart_cardStatus, SdAutostart_backupStatus;
/* The request's completion callback, run on the timer task (sd_autostart.h, SdAutostart_request). */
static void (*completed)(void);

static char statusText[128];
X70_SHARED static struct FM_CardioJob statusJob;
X70_SHARED static struct FM_CardioJob blockJob;
X70_SHARED static struct x70_timer SdAutostart_timer, cardTimer;

static const char *SdAutostart_stateName(int state)
{
    static const char *const names[] = {"UNKNOWN", "STOCK", "INSTALLED", "REMOVED", "UNRECOGNIZED"};
    return names[state];
}

static char *SdAutostart_append(char *at, const char *text)
{
    while (*text) *at++ = *text++;
    return at;
}

/* The report that still has to reach the SD card, 1 while the job writes that one, and the tries left. */
enum { Report_NONE, Report_PENDING, Report_FINAL };
static int reportWanted, reportWriting, reportTries;
static FM_CardioMedium reportMedium;    /* the SD card it is for; every try is for that one */

static void SdAutostart_writeReport(int pending)
{
    char *at = statusText;
    int code = SdAutostart_result;
    at = SdAutostart_append(at, "BEFORE ");
    at = SdAutostart_append(at, SdAutostart_stateName(SdAutostart_before));
    if (pending) {
        at = SdAutostart_append(at, "\r\nRESULT PENDING");
    } else {
        at = SdAutostart_append(at, "\r\nAFTER ");
        at = SdAutostart_append(at, SdAutostart_stateName(SdAutostart_after));
        at = SdAutostart_append(at, "\r\nRESULT ");
        if (code < 0) { *at++ = '-'; code = -code; }
        if (code >= 10) *at++ = (char)('0' + code / 10);
        *at++ = (char)('0' + code % 10);
        if (SdAutostart_result == SdAutostart_Error_CARD)
            at = SdAutostart_append(at, "\r\nSD CARD CANNOT START BY ITSELF. NOTHING WAS CHANGED.");
        else if (SdAutostart_result == SdAutostart_Error_BACKUP)
            at = SdAutostart_append(at, "\r\nTHE BACKUP DID NOT FINISH. NOTHING WAS CHANGED.");
        else if (SdAutostart_result == SdAutostart_Error_BATTERY)
            at = SdAutostart_append(at, "\r\nCHARGE THE BATTERY FIRST. NOTHING WAS CHANGED.");
        else if (SdAutostart_result == SdAutostart_Error_MESSAGE)
            at = SdAutostart_append(at, "\r\nTHE MESSAGE DID NOT REACH THE SCREEN. NOTHING WAS CHANGED.");
    }
    at = SdAutostart_append(at, "\r\n");
    SdAutostart_reportResult = FM_Cardio_ready()
        ? FM_Cardio_write(&statusJob, reportMedium, STATUS_FOLDER, STATUS_NAME, statusText, (int)(at - statusText)) : -1;
}

/* The pending status file must be finished before the final one replaces it. */
static int SdAutostart_statusBusy(void)
{
    return statusJob.state == FM_CARDIO_BUSY;
}

/* One try at the status file. FM_Cardio_write is refused while another SD card job runs (the settings, a mod's file),
 * and a started job can still fail, so a report stays wanted until its own job is done. The text and the job belong to
 * stock while the job runs: a newer report waits for its end. */
static void SdAutostart_reportStep(void)
{
    if (SdAutostart_statusBusy()) return;
    if (reportWriting) {
        if (statusJob.state == FM_CARDIO_DONE) reportWanted = Report_NONE;
        reportWriting = 0;
    }
    if (!reportWanted) return;
    if (!reportMedium) reportMedium = FM_CardioCurrentMedium();
    if (reportTries-- <= 0) { reportWanted = Report_NONE; return; }
    SdAutostart_writeReport(reportWanted == Report_PENDING);
    reportWriting = !SdAutostart_reportResult;
}

static void SdAutostart_report(int pending)
{
    reportWanted = pending ? Report_PENDING : Report_FINAL;
    reportWriting = 0;      /* a job still running writes the report before this one */
    reportTries = REPORT_TICKS;
    reportMedium = FM_CardioCurrentMedium();
    SdAutostart_reportStep();
}

static void SdAutostart_recordInstalledState(int state)
{
    if (state == SdAutostart_State_PATCHED) SdAutostart_installedState = 1;
    else if (state == SdAutostart_State_STOCK || state == SdAutostart_State_UNINSTALLED) SdAutostart_installedState = 0;
}

static void SdAutostart_change(int choice)
{
    int before, after;
    SdAutostart_result = SdAutostart_apply(&SdAutostart_image, choice, &before, &after);
    SdAutostart_before = before;
    SdAutostart_after = after;
    SdAutostart_recordInstalledState(after);
    SdAutostart_report(0);
}

enum { Step_WAIT, Step_CARD, Step_BACKUP, Step_PENDING, Step_RESTORE, Step_SHOWING, Step_OVER };
static int step, stepTick, ticks, undrawnTick, lateTicks;

/* The change is finished: tell the caller that showed its own progress, once. */
static void SdAutostart_finished(void)
{
    void (*notify)(void) = completed;
    SdAutostart_busy = SdAutostart_pageReports = 0;
    completed = 0;
    if (notify) notify();
}

/* ---- Restore: two passes over FUJIMOD/BLOCK0.BIN (sd_autostart.h) ---- */
static unsigned int restoreCrcs[MAX_SUBSECTORS], restoreDiffers, restoreCrc, restoreCount;
static int restorePass, restoreIndex, restoreReading, restoreTick;

static int SdAutostart_restoreBegin(void)
{
    restoreCount = SdAutostart_image.blockBytes / SdAutostart_image.subsectorBytes;
    if (restoreCount == 0 || restoreCount > MAX_SUBSECTORS) return SdAutostart_Error_ERASE_UNIT;
    restoreDiffers = restoreCrc = 0;
    restorePass = restoreIndex = restoreReading = 0;
    restoreTick = ticks;
    return 0;
}

/* The highest differing subsector below `from`, or -1. Written from the top, so subsector 0, which
 * holds the header and the redirect literal, is written last. */
static int SdAutostart_nextDiffering(int from)
{
    while (--from >= 0)
        if (restoreDiffers >> from & 1) return from;
    return -1;
}

/* One step of the restore: 1 while it runs, 0 when every differing subsector is written, else an
 * SdAutostart_Error. Runs on the timer task, like the installer. */
static int SdAutostart_restoreStep(void)
{
    if (restoreReading) {
        if (blockJob.state == FM_CARDIO_BUSY)
            return ticks - restoreTick < READ_TICKS ? 1 : SdAutostart_Error_RESTORE_FILE;
        restoreReading = 0;
        if (blockJob.state != FM_CARDIO_DONE || blockJob.length != (int)sizeof SdAutostart_buffer)
            return SdAutostart_Error_RESTORE_FILE;
        if (restorePass == 0) {
            int differs;
            restoreCrcs[restoreIndex] = SdAutostart_restoreScan(&SdAutostart_image, (unsigned int)restoreIndex,
                                                                &restoreCrc, &differs);
            if (differs) restoreDiffers |= 1u << restoreIndex;
            if (++restoreIndex < (int)restoreCount) goto next;
            if (restoreCrc != SdAutostart_image.stockCrc) return SdAutostart_Error_RESTORE_IMAGE;
            if (SdAutostart_batteryLow()) return SdAutostart_Error_BATTERY;
            restorePass = 1;
            restoreIndex = (int)restoreCount;
        } else {
            int status = SdAutostart_restoreWrite(&SdAutostart_image, (unsigned int)restoreIndex,
                                                  restoreCrcs[restoreIndex]);
            if (status) return status;
        }
        if ((restoreIndex = SdAutostart_nextDiffering(restoreIndex)) < 0) return 0;
    }
next:
    if (SdAutostart_statusBusy()) return ticks - restoreTick < READ_TICKS ? 1 : SdAutostart_Error_RESTORE_FILE;
    if (!FM_Cardio_ready()) return SdAutostart_Error_RESTORE_FILE;
    if (FM_Cardio_readAt(&blockJob, STATUS_FOLDER, BLOCK_NAME, (char *)SdAutostart_buffer,
                           (int)sizeof SdAutostart_buffer,
                           (unsigned int)restoreIndex * (unsigned int)sizeof SdAutostart_buffer) != 0)
        /* Another SD card job is in flight: try again on the next tick, within the read limit. */
        return ticks - restoreTick < READ_TICKS ? 1 : SdAutostart_Error_RESTORE_FILE;
    restoreReading = 1;
    restoreTick = ticks;
    return 1;
}

/* The restore ended with `status`: classify the block, report, show the outcome. */
static void SdAutostart_restoreEnd(int status)
{
    int state;
    if (restoreReading && blockJob.state == FM_CARDIO_BUSY) FM_Cardio_abandon(&blockJob);
    restoreReading = 0;
    SdAutostart_check(&SdAutostart_image, &state);
    if (status == 0 && state != SdAutostart_State_STOCK) status = SdAutostart_Error_FINAL_CRC;
    SdAutostart_result = status;
    SdAutostart_after = state;
    SdAutostart_recordInstalledState(state);
    SdAutostart_report(0);
    /* The setting stays with a low battery too: the rescue SD card tries again at the next start. */
    SdAutostart_phase = status == SdAutostart_Error_BATTERY ? SdAutostart_Phase_REFUSED
                        : status ? SdAutostart_Phase_FAILED : SdAutostart_Phase_DONE;
}

/* The change will write flash: say so first. */
static void SdAutostart_announce(int choice)
{
    SdAutostart_report(1);
    SdAutostart_action = choice;
    SdAutostart_drawnPhase = SdAutostart_Phase_NONE;
    SdAutostart_phase = SdAutostart_Phase_WORKING;
    step = Step_PENDING;
    stepTick = undrawnTick = ticks;
}

/* 1 when nothing may be written before the message: the caller's page says what it shows, or the target requires the
 * mod's own message. */
static int SdAutostart_mustShow(void)
{
    return SdAutostart_pageReports || (FM_SD_AUTOSTART_MESSAGE_REQUIRED && SdAutostart_messageVisible());
}

/* 1 while such a change has not shown the message of `phase`. */
static int SdAutostart_owes(int phase) { return SdAutostart_mustShow() && SdAutostart_drawnPhase != phase; }

/* 1 while the write waits for its message: undrawnTick is the last tick that found it not drawn. A page that does not say
 * what it shows is not seen from here, so it gets the whole time. */
static int SdAutostart_messageDue(void)
{
    if (!SdAutostart_messageVisible() && !SdAutostart_pageReports) return ticks - stepTick < DRAWN_TICKS;
    if (SdAutostart_drawnPhase != SdAutostart_Phase_WORKING) undrawnTick = ticks;
    return ticks - undrawnTick < 2 && (SdAutostart_mustShow() || ticks - stepTick < DRAWN_TICKS);
}

static void SdAutostart_saveSettings(void);

/* The stub would not start this SD card, there is no backup, the battery is too low, or the message is not on the screen:
 * nothing was written, so the setting goes back to what the flash holds. */
static void SdAutostart_refuse(int error)
{
    SdAutostart_result = error;
    SdAutostart_after = SdAutostart_before;
    SdAutostart_installedState = SdAutostart_before == SdAutostart_State_PATCHED;
    wanted = -1;
    SdAutostart_report(0);
    SdAutostart_saveSettings();
    SdAutostart_drawnPhase = SdAutostart_Phase_NONE;
    SdAutostart_phase = SdAutostart_Phase_REFUSED;
    SdAutostart_refused = 1;
    lateTicks = 0;
    step = Step_SHOWING;
    stepTick = ticks + REFUSED_TICKS - OUTCOME_TICKS;
    if (completed) completed();
}

static void SdAutostart_checkCard(void)
{
    int status = SdAutostart_cardStep();
    if (status == 1) return;
    SdAutostart_cardStatus = status;
    if (status) { SdAutostart_refuse(SdAutostart_Error_CARD); return; }
    SdAutostart_backupBegin();
    SdAutostart_phase = SdAutostart_Phase_BACKUP;
    step = Step_BACKUP;
}

/* 1 when the install may write: the backup is complete and its SD card is still there. Refuses it when it is neither
 * that nor running. */
static int SdAutostart_backedUp(void)
{
    int status = SdAutostart_backupStep();
    if (status == 1) return 0;
    SdAutostart_backupStatus = status;
    if (status) SdAutostart_refuse(SdAutostart_Error_BACKUP);
    return !status;
}

static void SdAutostart_cardTick(void)
{
    if (step == Step_CARD) SdAutostart_checkCard();
    else if (step != Step_WAIT) (void)x70_timer_stop(&cardTimer);
}

static void SdAutostart_step(void)
{
    ticks++;
    if (step == Step_WAIT && ticks >= RUN_TICKS) {
        int choice = wanted, state;
        if (choice < 0) {
            if (SdAutostart_settled(&SdAutostart_image, 1, &state)) SdAutostart_installedState = 1;
            else if (SdAutostart_settled(&SdAutostart_image, 0, &state)) SdAutostart_installedState = 0;
        }
        if (choice < 0 || choice == handled) { step = Step_OVER; SdAutostart_finished(); return; }
        handled = choice;
        SdAutostart_runs++;
        if (choice == CHECK) {
            /* Classify the whole block and report it; nothing is written. */
            SdAutostart_result = SdAutostart_check(&SdAutostart_image, &state);
            SdAutostart_before = SdAutostart_after = state;
            SdAutostart_recordInstalledState(state);
            SdAutostart_report(0);
            step = Step_OVER;
            SdAutostart_finished();
            return;
        }
        if (choice == RESTORE) {
            /* The whole block is classified first; a stock block needs nothing. */
            SdAutostart_result = SdAutostart_check(&SdAutostart_image, &state);
            SdAutostart_before = state;
            if (SdAutostart_result == 0) SdAutostart_result = SdAutostart_restoreBegin();
            if (SdAutostart_result || state == SdAutostart_State_STOCK) {
                SdAutostart_after = state;
                SdAutostart_recordInstalledState(state);
                SdAutostart_report(0);
                step = Step_OVER;
                SdAutostart_finished();
                return;
            }
            SdAutostart_report(1);
            SdAutostart_action = SdAutostart_Action_RESTORE;
            SdAutostart_phase = SdAutostart_Phase_WORKING;
            step = Step_RESTORE;
            stepTick = ticks;
            return;
        }
        if (SdAutostart_settled(&SdAutostart_image, choice, &state)) {
            SdAutostart_before = SdAutostart_after = state;
            SdAutostart_installedState = choice;
            SdAutostart_result = 0;
            SdAutostart_report(0);
            step = Step_OVER;
            SdAutostart_finished();
            return;
        }
        if (!SdAutostart_needsWrite(&SdAutostart_image, choice, &state)) {
            SdAutostart_change(choice);
            step = Step_OVER;
            SdAutostart_finished();
            return;
        }
        SdAutostart_before = state;
        if (!choice) { SdAutostart_announce(0); return; }
        SdAutostart_cardBegin();
        step = Step_CARD;
    } else if (step == Step_CARD) {
        SdAutostart_checkCard();
    } else if (step == Step_BACKUP) {
        if (SdAutostart_backedUp()) SdAutostart_announce(1);
    } else if (step == Step_PENDING) {
        if (ticks - stepTick >= BACKSTOP_TICKS) { SdAutostart_phase = SdAutostart_Phase_NONE; step = Step_OVER; SdAutostart_finished(); return; }
        if (SdAutostart_owes(SdAutostart_Phase_WORKING) && ticks - stepTick >= PAGE_TICKS) {
            SdAutostart_refuse(SdAutostart_Error_MESSAGE);
            return;
        }
        if (SdAutostart_messageDue() || ticks - stepTick < WRITE_TICKS || SdAutostart_statusBusy()) return;
        if (SdAutostart_action == SdAutostart_Action_INSTALL && !SdAutostart_backedUp()) return;
        if (SdAutostart_batteryLow()) { SdAutostart_refuse(SdAutostart_Error_BATTERY); return; }
        SdAutostart_change(SdAutostart_action);
        SdAutostart_phase = SdAutostart_result ? SdAutostart_Phase_FAILED : SdAutostart_Phase_DONE;
        step = Step_SHOWING;
        stepTick = ticks;
        SdAutostart_finished();
    } else if (step == Step_RESTORE) {
        int status = SdAutostart_restoreStep();
        if (status == 1) return;
        SdAutostart_restoreEnd(status);
        step = Step_SHOWING;
        stepTick = ticks;
        SdAutostart_finished();
    } else if (step == Step_SHOWING) {
        /* A refusal stays its whole time on the display. */
        if (SdAutostart_refused && SdAutostart_owes(SdAutostart_Phase_REFUSED) && lateTicks < DRAWN_TICKS) {
            lateTicks++;
            stepTick++;
        }
        if (ticks - stepTick < OUTCOME_TICKS) return;
        SdAutostart_phase = SdAutostart_Phase_NONE;
        SdAutostart_refused = 0;
        step = Step_OVER;
        SdAutostart_finished();
    }
}

/* A body whose stock screens present only when their own content changes (X-Pro3 2.00, X-S10 3.11) would never
 * show the message: the painter runs inside the stock present. SdAutostart_redraw asks for one
 * (redraw_present.c); elsewhere it does nothing (redraw_none.c). It is asked for on every tick while
 * the message is visible, and once more when it goes, so a full redraw takes the band away. */
static void SdAutostart_tick(void)
{
    static int wasVisible;
    int visible;
    SdAutostart_step();
    SdAutostart_reportStep();
    visible = SdAutostart_messageVisible();
    if (visible || wasVisible) SdAutostart_redraw();
    wasVisible = visible;
}

/* ---- FUJIMOD/SETTINGS.JSN section sd_autostart: {"enabled": true | false}, {"check": true} or
 * {"restore": true} ---- */
static char settingsBuffer[48];
static jsmntok_t tokens[4];

static int SdAutostart_decode(const char *text, int length)
{
    struct x70_json json;
    int at, value;
    if (length <= 0) { wanted = -1; return 1; }
    if (x70_json_parse(&json, text, length, tokens, 4) < 0 || tokens[0].type != JSMN_OBJECT) return -22;
    if (tokens[0].size == 0) { wanted = -1; return 1; }
    if (tokens[0].size != 1) return -22;
    if ((at = x70_json_find(&json, 0, "check")) >= 0) {
        if (FM_JsonBoolean(&json, at) != 1) return -22;
        wanted = CHECK;
        return 1;
    }
    if ((at = x70_json_find(&json, 0, "restore")) >= 0) {
        if (FM_JsonBoolean(&json, at) != 1) return -22;
        wanted = RESTORE;
        return 1;
    }
    value = FM_JsonBoolean(&json, x70_json_find(&json, 0, "enabled"));
    if (value < 0) return -22;
    wanted = value;
    return 1;
}

/* An install is never saved: the section is left empty. The backup and the write take a while, and a saved
 * {"enabled":true} would make the next power-on install by itself after the camera was switched off meanwhile, or in
 * another camera. Block 0 holds the installed state. */
static int SdAutostart_encode(struct x70_json_writer *writer)
{
    int choice = wanted == 1 ? -1 : wanted;
    x70_json_text(writer, choice < 0 ? "{}" : choice == CHECK ? "{\"check\":true}"
                          : choice == RESTORE ? "{\"restore\":true}"
                          : "{\"enabled\":false}");
    return writer->error ? -22 : 0;
}

static void SdAutostart_startCardTimer(void)
{
    if (!cardTimer.running) (void)x70_timer_start(&cardTimer, X70_TIMER_PERIODIC, CARD_TICK_MS, SdAutostart_cardTick);
}

static void SdAutostart_applied(int status)
{
    if (step == Step_OVER) { step = Step_WAIT; ticks = 0; SdAutostart_quiet = 0; }
    if (status > 0 && wanted >= 0 && !SdAutostart_timer.running)
        x70_timer_start(&SdAutostart_timer, X70_TIMER_PERIODIC, TICK_MS, SdAutostart_tick);
    if (status > 0 && wanted == 1) SdAutostart_startCardTimer();
}

X70_SHARED static struct x70_settings_file SdAutostart_settings =
    X70_SETTINGS_SECTION("sd_autostart", SdAutostart_decode, SdAutostart_encode,
                         settingsBuffer, sizeof settingsBuffer, SdAutostart_applied);

static void SdAutostart_saveSettings(void) { FM_NativeSettingsRequestSave(&SdAutostart_settings, 0); }

/* BOOT SETUP: the chosen state is installed on OK, 0.25 s later on the timer task. SETTINGS.JSN then holds a removal, or
 * nothing after an install, so no earlier entry undoes the choice at the next power-on. The row shows the choice at
 * once; the change corrects it when it fails. -1 while an earlier change still shows its message. */
int SdAutostart_request(int install, void (*onCompleted)(void))
{
    if (step != Step_WAIT && step != Step_OVER) return -1;
    wanted = install != 0;
    SdAutostart_quiet = onCompleted != 0;
    completed = onCompleted;
    handled = -2;
    SdAutostart_busy = 1;
    step = Step_WAIT;
    ticks = RUN_TICKS - 1;
    if (!SdAutostart_timer.running)
        x70_timer_start(&SdAutostart_timer, X70_TIMER_PERIODIC, TICK_MS, SdAutostart_tick);
    if (install) SdAutostart_startCardTimer();
    SdAutostart_installedState = wanted;
    SdAutostart_saveSettings();
    return 0;
}

const char *SdAutostart_pageText(unsigned int line)
{
    if (SdAutostart_phase == SdAutostart_Phase_BACKUP)
        return line ? SdAutostart_backupProgress() : "BACKING UP INTERNAL DATA";
    if (!SdAutostart_refused) return 0;
    if (line) return "NOTHING WAS CHANGED";
    return SdAutostart_result == SdAutostart_Error_BACKUP ? "THE BACKUP DID NOT FINISH"
           : SdAutostart_result == SdAutostart_Error_BATTERY ? "CHARGE THE BATTERY FIRST"
           : SdAutostart_result == SdAutostart_Error_MESSAGE ? "NO MESSAGE ON THE SCREEN"
                                                             : "THIS SD CARD CANNOT START BY ITSELF";
}

static void SdAutostart_start(void)
{
    x70_screen_overlay_register_foreground(SdAutostart_drawMessage, SdAutostart_messageVisible);
    x70_settings_start(&SdAutostart_settings, 300);
    x70_timer_start(&SdAutostart_timer, X70_TIMER_PERIODIC, TICK_MS, SdAutostart_tick);
}
FM_ON(FM_BootBackground, SdAutostart_start);
