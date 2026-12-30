/* The XP4 platform part (xp4/arch/arm32/provider.c) driven by fake stock
 * globals, through the shared publisher. The shared publisher itself is
 * covered by ../camera_state_check.c; this check covers only what is
 * XP4-specific: the one-byte mode at frame_policy + 0x1108 (not the
 * previous/pending bytes after it), the stock mode mapping, machine 24's
 * REC idle halfword, and the commit hook's stored() seeding. */
#include "target/fm_camera_state_provider.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Stock globals the provider reads, at their X-T30 2.01 shapes. */
volatile unsigned char frame_policy[0x1200];
volatile unsigned short record_transition_state[128];

/* The commit hook's entry point (hooks.S), declared here as on target. */
void FM_CameraStateXp4_stored(unsigned int previous, unsigned int current);

#define MODE_OFFSET 0x1108u

static void set_stock(unsigned int stock_mode, unsigned int transition24)
{
    memset((void *)frame_policy, 0, sizeof frame_policy);
    memset((void *)record_transition_state, 0, sizeof record_transition_state);
    /* Neighboring bytes that a word read would fold in: the byte before
     * ui_mode, the rotated previous mode at +1 and the pending mode at
     * +3 must never affect the decoded mode. */
    frame_policy[MODE_OFFSET - 1] = FM_CAMERA_STATE_PLAYBACK;
    frame_policy[MODE_OFFSET] = (unsigned char)stock_mode;
    frame_policy[MODE_OFFSET + 1] = FM_CAMERA_STATE_PLAYBACK;
    frame_policy[MODE_OFFSET + 3] = FM_CAMERA_STATE_SETUP_FROM_REC;
    /* Only machine 24's halfword is REC idle; its neighbors are not. */
    record_transition_state[23] = 7;
    record_transition_state[24] = (unsigned short)transition24;
    record_transition_state[25] = 7;
}

static void check_live(unsigned int stock_mode, unsigned int transition24,
                       unsigned int valid, unsigned int mode, unsigned int rec_idle)
{
    FM_CameraStateSnapshot snap;
    FM_CameraStateValues values = {0};
    unsigned int seed_valid;
    set_stock(stock_mode, transition24);
    seed_valid = FM_CameraStateProvider_seed(&values);
    assert(seed_valid == valid);
    if (valid & FM_CAMERA_STATE_MODE) assert(values.mode == mode);
    if (valid & FM_CAMERA_STATE_REC_IDLE) assert(values.recIdle == rec_idle);
    /* Unseeded reads take the live seed at revision 0. */
    snap = FM_CameraState_read();
    assert(snap.valid == valid);
    assert(snap.revision == 0);
    if (valid & FM_CAMERA_STATE_MODE) assert(snap.values.mode == mode);
    if (valid & FM_CAMERA_STATE_REC_IDLE) assert(snap.values.recIdle == rec_idle);
}

static void capabilities(void)
{
    FM_CameraStateCapabilities caps = FM_CameraState_capabilities();
    assert(caps.readable == (FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE));
    /* Commit notices only: no complete coverage is claimed (NOTES.md). */
    assert(caps.covered == 0);
    assert(caps.guard == (FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE));
    assert(caps.phases == 0);
    assert(caps.remoteHalfPress == 0);
}

static void modes_and_rec_idle(void)
{
    const unsigned int valid = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE;
    unsigned int transition;
    /* 0 is the byte before the UI initializes ui_mode: unavailable. */
    check_live(0, 0, 0, 0, 0);
    assert(FM_CameraState_mode() == -1);
    /* Check every value from 1 to 7, including record work states 1/2/3/7. */
    check_live(3, 0, valid, FM_CAMERA_STATE_REC, 1);
    assert(FM_CameraState_recIdle());
    for (transition = 1; transition <= 7; ++transition) {
        check_live(3, transition, valid, FM_CAMERA_STATE_REC, 0);
        assert(!FM_CameraState_recIdle());
    }
    /* Playback and both SET-UP kinds never report REC idle. */
    check_live(4, 0, valid, FM_CAMERA_STATE_PLAYBACK, 0);
    check_live(5, 0, valid, FM_CAMERA_STATE_SETUP_FROM_REC, 0);
    check_live(6, 0, valid, FM_CAMERA_STATE_SETUP_FROM_PLAYBACK, 0);
    /* Any other non-zero stock mode is known OTHER, distinct from the
     * unavailable mode 0 above. */
    check_live(1, 0, valid, FM_CAMERA_STATE_OTHER, 0);
    check_live(2, 0, valid, FM_CAMERA_STATE_OTHER, 0);
    check_live(7, 0, valid, FM_CAMERA_STATE_OTHER, 0);
    check_live(255, 0, valid, FM_CAMERA_STATE_OTHER, 0);
    assert(FM_CameraState_mode() == FM_CAMERA_STATE_OTHER);
}

static void sample_masking(void)
{
    FM_CameraStateSample sample;
    set_stock(3, 0);
    sample = FM_CameraState_sample(FM_CAMERA_STATE_MODE);
    assert(sample.valid == FM_CAMERA_STATE_MODE);
    assert(sample.values.mode == FM_CAMERA_STATE_REC);
    /* Masked-out fields are normalized away, not leaked. */
    assert(sample.values.recIdle == 0);
    sample = FM_CameraState_sample(FM_CAMERA_STATE_REC_IDLE);
    assert(sample.valid == FM_CAMERA_STATE_REC_IDLE);
    assert(sample.values.recIdle == 1);
    /* Fields this part cannot supply stay invalid even when stock is up. */
    sample = FM_CameraState_sample(FM_CAMERA_STATE_PENDING | FM_CAMERA_STATE_PHASE |
                                   FM_CAMERA_STATE_SELECTION);
    assert(sample.valid == 0);
    sample = FM_CameraState_sample(0);
    assert(sample.valid == 0);
    /* An unavailable mode samples invalid for either field. */
    set_stock(0, 0);
    sample = FM_CameraState_sample(FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE);
    assert(sample.valid == 0);
}

static void stored_commits(void)
{
    FM_CameraStateSnapshot snap;
    /* A commit from the pre-init byte sets no baseline, then the first
     * real commit publishes at revision 1 without a seeded comparison. */
    FM_CameraState_drain();
    set_stock(3, 0);
    FM_CameraStateXp4_stored(0, 3);
    snap = FM_CameraState_read();
    assert(snap.revision == 1);
    assert(snap.valid == (FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE));
    assert(snap.values.mode == FM_CAMERA_STATE_REC);
    assert(snap.values.recIdle == 1);
    /* A duplicate commit publishes nothing and advances nothing. */
    FM_CameraStateXp4_stored(3, 3);
    assert(FM_CameraState_read().revision == 1);
    /* A mode change publishes; REC idle follows machine 24 at the commit. */
    set_stock(4, 0);
    FM_CameraStateXp4_stored(3, 4);
    snap = FM_CameraState_read();
    assert(snap.revision == 2);
    assert(snap.values.mode == FM_CAMERA_STATE_PLAYBACK);
    assert(snap.values.recIdle == 0);
    /* Back to REC while recording work is in progress: not idle. */
    set_stock(3, 7);
    FM_CameraStateXp4_stored(4, 3);
    snap = FM_CameraState_read();
    assert(snap.revision == 3);
    assert(snap.values.mode == FM_CAMERA_STATE_REC);
    assert(snap.values.recIdle == 0);
    /* A commit to the pre-init byte publishes an invalid snapshot. */
    FM_CameraStateXp4_stored(3, 0);
    snap = FM_CameraState_read();
    assert(snap.revision == 4);
    assert(snap.valid == 0);
    assert(FM_CameraState_mode() == -1);
    /* After a drain, an all-invalid commit leaves reads at the live
     * (invalid) seed, revision 0. */
    FM_CameraState_drain();
    set_stock(0, 0);
    FM_CameraStateXp4_stored(0, 0);
    snap = FM_CameraState_read();
    assert(snap.revision == 0);
    assert(snap.valid == 0);

    /* A first duplicate seeds without publishing. Change the live input
     * without a commit so an unseeded read cannot mimic the baseline. */
    FM_CameraState_drain();
    set_stock(3, 0);
    FM_CameraStateXp4_stored(3, 3);
    set_stock(4, 0);
    snap = FM_CameraState_read();
    assert(snap.revision == 0);
    assert(snap.valid == (FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE));
    assert(snap.values.mode == FM_CAMERA_STATE_REC);
    assert(snap.values.recIdle == 1);

    /* A first change compares against the previous mode, not the new one. */
    FM_CameraState_drain();
    set_stock(4, 0);
    FM_CameraStateXp4_stored(3, 4);
    snap = FM_CameraState_read();
    assert(snap.revision == 1);
    assert(snap.valid == (FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE));
    assert(snap.values.mode == FM_CAMERA_STATE_PLAYBACK);
    assert(snap.values.recIdle == 0);
}

int main(void)
{
    capabilities();
    modes_and_rec_idle();
    sample_masking();
    stored_commits();
    puts("camera-state/xp4 provider: ok");
    return 0;
}
