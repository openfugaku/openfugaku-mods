#if defined(__arm__) && defined(XPP_TARGET)
#pragma GCC target("general-regs-only")
#endif

#include "xpp_osd_publish.h"
#include "publish_internal.h"

#define XPP_OSD_MODE_REC 3u
#define XPP_OSD_MODE_SETUP_REC 5u

volatile unsigned int xpp_osd_publish_current_output_record =
    XPP_OSD_PUBLISH_OUTPUT_UNKNOWN;
volatile unsigned int xpp_osd_publish_copied_output_record =
    XPP_OSD_PUBLISH_OUTPUT_UNKNOWN;
volatile unsigned int xpp_osd_publish_committed_output_record =
    XPP_OSD_PUBLISH_OUTPUT_UNKNOWN;
volatile unsigned int xpp_osd_publish_acknowledged_output_record =
    XPP_OSD_PUBLISH_OUTPUT_UNKNOWN;
volatile unsigned int xpp_osd_publish_pass_sequence_record;
volatile unsigned int xpp_osd_publish_committed_sequence_record;
volatile unsigned int xpp_osd_publish_acknowledged_record;
volatile unsigned int xpp_osd_publish_ack_counts_record[3];

static volatile unsigned int xpp_osd_publish_output_generation_record;
static volatile unsigned int xpp_osd_publish_pass_output_record =
    XPP_OSD_PUBLISH_OUTPUT_UNKNOWN;
static volatile unsigned int xpp_osd_publish_pass_generation_record;
static volatile unsigned int xpp_osd_publish_committed_generation_record;
static volatile unsigned int xpp_osd_publish_acknowledged_generation_record;

static int xpp_osd_publish_mode_supported(unsigned int mode)
{
    return mode == XPP_OSD_MODE_REC || mode == XPP_OSD_MODE_SETUP_REC;
}

static int xpp_osd_publish_output_key_valid(unsigned int output_key)
{
    return output_key <= 1u;
}

static int xpp_osd_publish_output_matches(unsigned int output_key,
                                          unsigned int generation)
{
    return __atomic_load_n(&xpp_osd_publish_current_output_record,
                           __ATOMIC_ACQUIRE) == output_key &&
        __atomic_load_n(&xpp_osd_publish_output_generation_record,
                        __ATOMIC_ACQUIRE) == generation;
}

static void xpp_osd_publish_invalidate_pending(void)
{
    __atomic_store_n(&xpp_osd_publish_pass_sequence_record, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&xpp_osd_publish_pass_output_record,
                     XPP_OSD_PUBLISH_OUTPUT_UNKNOWN, __ATOMIC_RELAXED);
    __atomic_store_n(&xpp_osd_publish_committed_sequence_record, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&xpp_osd_publish_committed_output_record,
                     XPP_OSD_PUBLISH_OUTPUT_UNKNOWN, __ATOMIC_RELAXED);
    __atomic_store_n(&xpp_osd_publish_acknowledged_record, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&xpp_osd_publish_acknowledged_output_record,
                     XPP_OSD_PUBLISH_OUTPUT_UNKNOWN, __ATOMIC_RELAXED);
}

unsigned int xpp_osd_publish_output_handoff_observe(unsigned int mode,
                                                     unsigned int output_key)
{
    unsigned int previous;
    if (!xpp_osd_publish_mode_supported(mode))
        return XPP_OSD_PUBLISH_OUTPUT_UNKNOWN;
    if (!xpp_osd_publish_output_key_valid(output_key))
        output_key = XPP_OSD_PUBLISH_OUTPUT_UNKNOWN;
    previous = __atomic_exchange_n(&xpp_osd_publish_current_output_record,
                                   output_key, __ATOMIC_ACQ_REL);
    if (previous != output_key) {
        __atomic_add_fetch(&xpp_osd_publish_output_generation_record, 1u,
                           __ATOMIC_ACQ_REL);
        xpp_osd_publish_invalidate_pending();
    }
    return __atomic_load_n(&xpp_osd_publish_output_generation_record,
                           __ATOMIC_ACQUIRE);
}

static void xpp_osd_publish_clear_pass_if(unsigned int sequence,
                                          unsigned int generation)
{
    unsigned int expected = sequence;
    if (__atomic_load_n(&xpp_osd_publish_pass_generation_record,
                        __ATOMIC_ACQUIRE) == generation &&
        __atomic_compare_exchange_n(&xpp_osd_publish_pass_sequence_record,
                                    &expected, 0u, 0, __ATOMIC_ACQ_REL,
                                    __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&xpp_osd_publish_pass_output_record,
                         XPP_OSD_PUBLISH_OUTPUT_UNKNOWN, __ATOMIC_RELAXED);
    }
}

void xpp_osd_publish_output_handoff_on_copy(unsigned int mode,
    unsigned int sequence, unsigned int output_key, unsigned int generation)
{
    if (!xpp_osd_publish_mode_supported(mode) || !sequence ||
        !xpp_osd_publish_output_key_valid(output_key))
        return;
    __atomic_store_n(&xpp_osd_publish_copied_output_record, output_key,
                     __ATOMIC_RELEASE);
    if (!xpp_osd_publish_output_matches(output_key, generation))
        return;
    __atomic_store_n(&xpp_osd_publish_pass_output_record, output_key,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&xpp_osd_publish_pass_generation_record, generation,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&xpp_osd_publish_pass_sequence_record, sequence,
                     __ATOMIC_RELEASE);
    if (!xpp_osd_publish_output_matches(output_key, generation))
        xpp_osd_publish_clear_pass_if(sequence, generation);
}

static void xpp_osd_publish_clear_commit_if(unsigned int sequence,
                                            unsigned int generation)
{
    unsigned int expected = sequence;
    if (__atomic_load_n(&xpp_osd_publish_committed_generation_record,
                        __ATOMIC_ACQUIRE) == generation &&
        __atomic_compare_exchange_n(&xpp_osd_publish_committed_sequence_record,
                                    &expected, 0u, 0, __ATOMIC_ACQ_REL,
                                    __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&xpp_osd_publish_committed_output_record,
                         XPP_OSD_PUBLISH_OUTPUT_UNKNOWN, __ATOMIC_RELAXED);
    }
}

void xpp_osd_publish_on_frame_commit(unsigned int mode, unsigned int output_key)
{
    unsigned int generation, sequence, copied_output, copied_generation;
    if (!xpp_osd_publish_mode_supported(mode)) return;
    generation = xpp_osd_publish_output_handoff_observe(mode, output_key);
    sequence = __atomic_exchange_n(&xpp_osd_publish_pass_sequence_record, 0u,
                                   __ATOMIC_ACQ_REL);
    copied_output = __atomic_load_n(&xpp_osd_publish_pass_output_record,
                                    __ATOMIC_ACQUIRE);
    copied_generation = __atomic_load_n(&xpp_osd_publish_pass_generation_record,
                                        __ATOMIC_ACQUIRE);
    __atomic_store_n(&xpp_osd_publish_committed_sequence_record, 0u,
                     __ATOMIC_RELEASE);
    __atomic_store_n(&xpp_osd_publish_committed_output_record,
                     XPP_OSD_PUBLISH_OUTPUT_UNKNOWN, __ATOMIC_RELAXED);
    if (sequence && copied_output == output_key &&
        copied_generation == generation &&
        xpp_osd_publish_output_matches(output_key, generation)) {
        __atomic_store_n(&xpp_osd_publish_committed_output_record, output_key,
                         __ATOMIC_RELAXED);
        __atomic_store_n(&xpp_osd_publish_committed_generation_record,
                         generation, __ATOMIC_RELAXED);
        __atomic_store_n(&xpp_osd_publish_committed_sequence_record, sequence,
                         __ATOMIC_RELEASE);
        ++xpp_osd_publish_ack_counts_record[0];
        if (!xpp_osd_publish_output_matches(output_key, generation))
            xpp_osd_publish_clear_commit_if(sequence, generation);
    } else {
        ++xpp_osd_publish_ack_counts_record[1];
    }
    __atomic_store_n(&xpp_osd_publish_pass_output_record,
                     XPP_OSD_PUBLISH_OUTPUT_UNKNOWN, __ATOMIC_RELAXED);
}

static void xpp_osd_publish_clear_ack_if(unsigned int sequence,
                                         unsigned int generation)
{
    unsigned int expected = sequence;
    if (__atomic_load_n(&xpp_osd_publish_acknowledged_generation_record,
                        __ATOMIC_ACQUIRE) == generation &&
        __atomic_compare_exchange_n(&xpp_osd_publish_acknowledged_record,
                                    &expected, 0u, 0, __ATOMIC_ACQ_REL,
                                    __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&xpp_osd_publish_acknowledged_output_record,
                         XPP_OSD_PUBLISH_OUTPUT_UNKNOWN, __ATOMIC_RELAXED);
    }
}

void xpp_osd_publish_on_frame_shown(unsigned int mode, unsigned int output_key)
{
    unsigned int generation, sequence, committed_output, committed_generation;
    if (!xpp_osd_publish_mode_supported(mode)) return;
    generation = xpp_osd_publish_output_handoff_observe(mode, output_key);
    sequence = __atomic_exchange_n(&xpp_osd_publish_committed_sequence_record, 0u,
                                   __ATOMIC_ACQ_REL);
    committed_output = __atomic_load_n(&xpp_osd_publish_committed_output_record,
                                       __ATOMIC_ACQUIRE);
    committed_generation = __atomic_load_n(
        &xpp_osd_publish_committed_generation_record, __ATOMIC_ACQUIRE);
    __atomic_store_n(&xpp_osd_publish_committed_output_record,
                     XPP_OSD_PUBLISH_OUTPUT_UNKNOWN, __ATOMIC_RELAXED);
    if (!sequence || committed_output != output_key ||
        committed_generation != generation ||
        !xpp_osd_publish_output_matches(output_key, generation))
        return;
    __atomic_store_n(&xpp_osd_publish_acknowledged_output_record, output_key,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&xpp_osd_publish_acknowledged_generation_record,
                     generation, __ATOMIC_RELAXED);
    __atomic_store_n(&xpp_osd_publish_acknowledged_record, sequence,
                     __ATOMIC_RELEASE);
    if (!xpp_osd_publish_output_matches(output_key, generation)) {
        xpp_osd_publish_clear_ack_if(sequence, generation);
        return;
    }
    ++xpp_osd_publish_ack_counts_record[2];
}

unsigned int xpp_osd_publish_acknowledged_sequence(void)
{
    return __atomic_load_n(&xpp_osd_publish_acknowledged_record,
                           __ATOMIC_ACQUIRE);
}
