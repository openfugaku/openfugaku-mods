/* The phase of a shot, a REC that is settling and idle REC, as lib/cardio and a few mods need them until
 * camera-state answers (fm_cardio_xpp.h).
 *
 * The safe-I/O recipe's two stock windows, sampled on every
 * poll of lib/cardio and checked before a job's first request:
 * - a shot: the capture state byte nonzero, or stock's DCF folder/file counters moved (the save's
 *   open advanced them). No job until XPP_CARDIO_SHOT_QUIET_MS after the last sign, which covers
 *   the processing before the save's first request as well as the gap after its close;
 * - the card task's boot image-index scan: its phase byte in 8..11 (the phases whose storage
 *   wrappers run, 0x14f5900). A phase that stays the same for XPP_CARDIO_SCAN_STEADY_MS is taken as
 *   a resting value, not a scan in progress (static only: the resting phase was not observed).
 * The clock is read only when one of them changes. */
#include "include/fm_cardio_xpp_state.h"

X70_SHARED volatile int FM_cardioHalted;
X70_SHARED static volatile int powering_down;

void FM_Cardio_poweringDown(int down)
{
    powering_down = down;
}

#ifdef XPP_CARDIO_SHOT_QUIET_MS
#ifdef XPP_CARDIO_S1_PIN
int gpio_input_get(unsigned int id);
#endif
X70_SHARED static volatile unsigned int shot_seen, scan_since, dcf_last;
X70_SHARED static volatile int dcf_sampled, scan_last = -1;
X70_SHARED volatile unsigned int FM_cardioShotWaits, FM_cardioScanWaits;
static int scanning_phase(int phase) { return phase >= 8 && phase <= 11; }
/* 1 while the capture state byte says a capture (or a control that may start one) is active. Stock
 * leaves the byte at 1 (S1) after a menu exit or an OK press, long after S1 was let go (the REC
 * idle machine's state 9 "S1 held" only ends on an S1 release reply): taken as
 * a shot, that blocked every save until the next photo. Value 1 therefore counts only while the S1
 * switch (XPP_CARDIO_S1_PIN: active low, high = released) is down; a released switch reads 1, any
 * other answer (also "GPIO not initialized" = 0) keeps the byte counted. Every other nonzero value
 * (S2, drive and parameter controls) counts as before. */
#ifdef XPP_CARDIO_REMOTE_PIN
/* 1 while a remote-release cable is plugged in (XPP_CARDIO_REMOTE_PIN, active low; platform rule 14): its S1 never moves
 * the body's S1 switch, so stock's own S1 signs (the capture byte 1, ui m70 9) count again while it is. A level of 1
 * (no cable) or any other answer leaves the switch rule as it is. */
static int remote_connected(void)
{
    return gpio_input_get(XPP_CARDIO_REMOTE_PIN) == 0;
}
/* The cable's S1 itself (XPP_CARDIO_REMOTE_S1_PIN, high = pressed, read by stock only while the cable is in), or stock's
 * m70 9 "S1 held" from it. */
static int remote_s1(unsigned int ui)
{
    return remote_connected() && (ui == 9 || gpio_input_get(XPP_CARDIO_REMOTE_S1_PIN) == 1);
}
#else
#define remote_connected() 0
#define remote_s1(ui) 0
#endif
int FM_Cardio_captureActive(void)
{
    unsigned int state = *(const volatile unsigned char *)XPP_CARDIO_CAPTURE_STATE;
    if (state == 0) return 0;
#ifdef XPP_CARDIO_S1_PIN
    if (state == 1 && gpio_input_get(XPP_CARDIO_S1_PIN) == 1 && !remote_connected()) return 0;
#endif
    return 1;
}
/* A shot is on right now (probed on stock x100f-212): the capture byte is 1 only while
 * S1 is held (0 again from S2 on, so it alone misses a fast S1+S2); ui m70 is 9 during S1 and 13
 * from S2 to S2_COMPLETE (S2+187 ms); the bank-1 flag is 1 from S2+7 ms until the last pending still is saved (S2+306 ms on stock;
 * longer while a still pass is running). Together they cover
 * S1 .. the last save without a gap; the DCF counters and the quiet time cover the rest up to CAMERA_READY.
 * Stock leaves m70 at 9 after a menu OK or exit, like the capture byte, so with XPP_CARDIO_S1_PIN the S1
 * switch itself counts instead of m70 9 (down = a shot, from the press on, before stock registers it);
 * otherwise the window never closed and no save ran until the next photo. A remote-release S1 does not
 * move the switch: with a cable plugged in (XPP_CARDIO_REMOTE_PIN) m70 9 and the capture byte 1 count as
 * S1 again (a stale 1 after a menu exit then holds saves while the cable stays in). XPP_CARDIO_STILL_OPEN adds stock's open
 * still file, so the window lasts until the save's close however slow the card. */
#ifdef XPP_CARDIO_STILL_OPEN
/* 1 while stock has a file open that is not one of lib/cardio's (x100f-212.h XPP_CARDIO_STILL_OPEN): a mapping in
 * the storage module's handle table whose handle is no live bank's token or handle and was not leaked by us, unless
 * its FAT slot is known to be open for reading only. A still is saved through an open file: on a slow card the
 * shot's own signs (m70, the bank-1 flag) end while its file is still being written, and a chain step released then
 * met the save. A bank issuing its open counts its unknown token as ours (that open may already be mapped). */
static int still_open(void)
{
    const volatile unsigned int *map = (const volatile unsigned int *)XPP_FS_HANDLE_MAP;
    const volatile unsigned char *slots = *(const volatile unsigned char *const volatile *)XPP_FS_SLOTS;
    unsigned int last = *(const volatile unsigned int *)XPP_FS_SLOT_LAST, i, slot;
    int k, handle, issuing = 0;
    for (k = 0; k < FM_CARDIO_BANKS; k++) issuing |= Q.state[k] != FM_CARDIO_BANK_FREE && ISSUING(k);
    for (i = 0; i < 16; i++) {
        if (!(handle = (int)map[2 * i + 1])) continue;
        for (k = 0; k < FM_CARDIO_BANKS; k++)
            if (Q.state[k] != FM_CARDIO_BANK_FREE && (handle == XB.token[k] || handle == Q.handle[k]))
                break;
        if (k < FM_CARDIO_BANKS || issuing || FM_CardioXpp_isLeaked(handle)) continue;
        slot = map[2 * i] - 1u;
        if (slots && last <= 64 && slot <= last && *(const volatile int *)(slots + slot * 0xe00u) != -1 &&
            slots[slot * 0xe00u + 0x84] == 'r')
            continue;
        return 1;
    }
    return 0;
}
#endif
static int shot_live(void)
{
    unsigned int ui = *(const volatile unsigned short *)XPP_CARDIO_UI_STATE;
#ifdef XPP_CARDIO_S1_PIN
    /* The S1 switch itself (active low), whatever stock shows: stock sets the capture byte and m70 9 some ms after
     * the press (a final close went out 1 ms after it), and both stay set after a menu exit with S1 released. */
    int s1_state = gpio_input_get(XPP_CARDIO_S1_PIN) == 0 || remote_s1(ui);
#else
    int s1_state = ui == 9;
#endif
    return FM_Cardio_captureActive() || s1_state || ui == 13 ||
           *(const volatile unsigned char *)XPP_CARDIO_BANK1_FLAG != 0
#ifdef XPP_CARDIO_STILL_OPEN
           || still_open()
#endif
           ;
}
X70_SHARED static volatile int shot_prev;
void FM_CardioXpp_sampleShot(void)
{
    unsigned int dcf = *(const volatile unsigned int *)XPP_CARDIO_DCF_COUNTERS;
    int phase = *(const volatile unsigned char *)XPP_CARDIO_SCAN_PHASE;
    int shot = shot_live() || (READ(dcf_sampled) && dcf != READ(dcf_last));
    dcf_last = dcf;
    dcf_sampled = 1;
    /* Stamp while a sign is on and once more at the first sample after it ends: the quiet time then
     * runs from the end of the shot, not from the last sample before it (a poll is 300 ms apart). */
    if (shot || READ(shot_prev)) shot_seen = MS() | 1;
    shot_prev = shot;
    if (phase != READ(scan_last)) {
        scan_last = phase;
        if (scanning_phase(phase)) scan_since = MS() | 1;
    }
}
/* 1 while a shot or the scan keeps lib/cardio off the card. */
int FM_CardioXpp_shotOrScan(void)
{
    unsigned int t, seen, since;
    FM_CardioXpp_sampleShot();
    seen = READ(shot_seen);
    since = READ(scan_since);
    if (!seen && !scanning_phase(READ(scan_last))) return 0;
    t = MS() | 1;
    if (shot_live() || (seen && t - seen < XPP_CARDIO_SHOT_QUIET_MS)) { FM_cardioShotWaits++; return 1; }
    if (scanning_phase(READ(scan_last)) && t - since < XPP_CARDIO_SCAN_STEADY_MS) { FM_cardioScanWaits++; return 1; }
    return 0;
}
/* 1 while a shot is being taken or saved and for XPP_CARDIO_SHOT_QUIET_MS after its last sign (the
 * shot half of FM_CardioXpp_shotOrScan; the boot scan does not count). For mods' CPU work on stock's
 * software-timer task (prio 3, core 1): a long callback there holds off calc1 (prio 6, core 1), the
 * still's exposure handshake misses its frame and saclac halts the camera (ERR_SYSTEM_HALT 0x901b
 * from machine 0x10; found in the emulator under the SD timing model, lib/settings' timer). */
int FM_Cardio_shotWindow(void)
{
    unsigned int seen;
    FM_CardioXpp_sampleShot();
    seen = READ(shot_seen);
    if (shot_live() ||
        (seen && (MS() | 1) - seen < XPP_CARDIO_SHOT_QUIET_MS)) {
        FM_cardioShotWaits++;    /* a wait for the shot, as FM_CardioXpp_shotOrScan counts one */
        return 1;
    }
    return 0;
}
#ifdef XPP_CARDIO_REC_INIT_GATE
/* Target switch (x100f-212.h): no job while REC (re)initializes, nor for a quiet time after it is ready
 * (capture.md: card work only after CAMERA_READY; the X70's REC-initialization gate, where a
 * card request in that window stalled REC).
 * - ui m70 (XPP_CARDIO_UI_STATE) reads 0 in REC until stock's REC idle machine runs (0 -> 4 at boot, 3.9 s in
 *   the emulator; 27 -> 0 on entering SET-UP): no job while it is 0, then XPP_CARDIO_REC_INIT_QUIET_MS.
 * - Back in REC from SET-UP or PLAY (ui_mode 4..6), the quiet is XPP_CARDIO_REC_RETURN_QUIET_MS. SETTINGS.JSN's
 *   save after a SET-UP row change (MENU THEME) used to go out 2 s after the menu closed, while the camera
 *   was still returning to shooting, and its four requests (each after 2 s of media quiet) held the card for
 *   ~7 s: the camera froze 10-15 s on leaving the menu (camera test Q; camera test N's one-request save, 5-10 s). A FUJIMOD
 *   page change saved from the REC menu, which never leaves REC, did not freeze. The emulator ends the
 *   return at once and shows no stall, so the window is a margin, not a measured length.
 * Modes other than REC keep their own gates. m70 0 for XPP_CARDIO_REC_INIT_LIMIT_MS counts as ready, so a
 * change is not lost at power off. Polled by lib/settings' timer (300 ms) and before each job. */
X70_SHARED volatile unsigned int FM_cardioRecInitWaits;
extern volatile unsigned char ui_mode;
static unsigned int rec_zero_since, rec_ready_at, rec_quiet;
static unsigned char rec_left;          /* seen in SET-UP or PLAY since the last REC */
int FM_Cardio_recSettling(void)
{
    unsigned int t = MS() | 1, mode = READ(ui_mode);
    /* The camera is about to stop: a pending save goes out now, not after the power-off. */
    if (powering_down) {
        rec_zero_since = rec_ready_at = 0;
        rec_left = 0;
        return 0;
    }
    if (mode != 3) {
        if (mode >= 4 && mode <= 6) rec_left = 1;
        rec_zero_since = rec_ready_at = 0;
        return 0;
    }
    if (*(const volatile unsigned short *)XPP_CARDIO_UI_STATE == 0) {
        if (!rec_zero_since) rec_zero_since = t;
        if (t - rec_zero_since < XPP_CARDIO_REC_INIT_LIMIT_MS) { FM_cardioRecInitWaits++; return 1; }
        rec_left = 0; rec_ready_at = 0;
        return 0;                       /* 0 for the limit: ready (the limit keeps counting from the first 0) */
    }
    if (rec_zero_since || rec_left) {
        rec_quiet = rec_left ? XPP_CARDIO_REC_RETURN_QUIET_MS : XPP_CARDIO_REC_INIT_QUIET_MS;
        rec_zero_since = 0; rec_left = 0; rec_ready_at = t;
    }
    /* x100f-settings-fix: REC is running (m70 nonzero: the X70's stall needs a request while REC initializes, still
     * refused above). The 2 s after it is a margin, not a measured window (themefast). A return from SET-UP or
     * PLAY keeps its 8 s (the measured MENU THEME freeze). */
    if (rec_ready_at && t - rec_ready_at < rec_quiet) {
        FM_cardioRecInitWaits++;
        return 1;
    }
    rec_ready_at = 0;
    return 0;
}
#endif
#ifdef XPP_CARDIO_TASK_ISSUE
X70_SHARED volatile unsigned int FM_cardioIssueWaits;
int FM_CardioXpp_shotHoldsIssue(void)
{
    unsigned int seen = READ(shot_seen);
    if (shot_live() ||
        (seen && (MS() | 1) - seen < XPP_CARDIO_SHOT_QUIET_MS)) {
        FM_cardioIssueWaits++;
        return 1;
    }
    return 0;
}
#endif
#ifdef XPP_CARDIO_REC_INIT_GATE
int FM_Cardio_recIdle(void)
{
    return READ(ui_mode) == 3 && *(const volatile unsigned short *)XPP_CARDIO_UI_STATE == 4 &&
           !FM_Cardio_captureActive() && !FM_Cardio_shotWindow() && !FM_Cardio_recSettling();
}
/* The same answer from the last samples plus stock's live words, changing nothing (any task): a shot sign now,
 * a DCF counter move since the last sample (a save the samples have not seen yet), the shot quiet time, a shot
 * the last sample saw whose end is not stamped yet, the card task's scan, and REC settling as last sampled
 * (a return from SET-UP / PLAY not yet sampled counts as settling). */
int FM_Cardio_recIdlePeek(void)
{
    unsigned int t, seen = READ(shot_seen);
    int phase = *(const volatile unsigned char *)XPP_CARDIO_SCAN_PHASE;
    if (READ(ui_mode) != 3 || *(const volatile unsigned short *)XPP_CARDIO_UI_STATE != 4 || shot_live() ||
        READ(shot_prev) || (READ(dcf_sampled) && *(const volatile unsigned int *)XPP_CARDIO_DCF_COUNTERS != READ(dcf_last)))
        return 0;
    t = MS() | 1;
    if (seen && t - seen < XPP_CARDIO_SHOT_QUIET_MS) return 0;
    if (scanning_phase(phase) && (phase != READ(scan_last) || t - READ(scan_since) < XPP_CARDIO_SCAN_STEADY_MS)) return 0;
    if (powering_down) return 1;
    return !READ(rec_zero_since) && !READ(rec_left) && !(READ(rec_ready_at) && t - READ(rec_ready_at) < READ(rec_quiet));
}
#endif

/* 1 unless a shot is on, the last sample saw one whose end is not stamped yet, stock's DCF counters moved since the
 * last sample (a save's open went out), or the shot quiet time after the last sign is still running: the shot window
 * the polling task holds chains in. */
int FM_CardioXpp_quietNow(void)
{
    unsigned int seen = READ(shot_seen);
    if (shot_live() || READ(shot_prev) ||
        (READ(dcf_sampled) && *(const volatile unsigned int *)XPP_CARDIO_DCF_COUNTERS != READ(dcf_last)))
        return 0;
    return !seen || ((MS() | 1) - seen) >= XPP_CARDIO_SHOT_QUIET_MS;
}
#else
void FM_CardioXpp_sampleShot(void) {}
int FM_CardioXpp_shotOrScan(void) { return 0; }
int FM_CardioXpp_shotHoldsIssue(void) { return 0; }
int FM_CardioXpp_quietNow(void) { return 1; }
#endif
