/* The frame a movie recording hands its encoder.
 *
 * Stock derives it from the movie size and aspect. A feature that records
 * another frame answers these events; several features may answer the same one.
 * The rule that makes their order irrelevant: a feature that changes the
 * camera's readout fills an answer only while it is empty (zero), and a
 * feature that changes what is made of that readout replaces it. */
#pragma once

#include <stdint.h>

#include "fm_event.h"

/* Stock's movie size and aspect codes, as these events carry them. */
enum {
    FM_MovieFrame_FULL_HD = 6,
    FM_MovieFrame_4K = 7,
    FM_MovieFrame_16_9 = 2,
    FM_MovieFrame_17_9 = 7,
};

/* The provider identifies callers, not the feature. ENCODER_FRAME is the
 * primary scaler or a track/sample-entry builder; ENCODER_PROFILE chooses
 * the stock rate-control row. Other lookups include display and playback. */
enum FM_MovieFrameCaller {
    FM_MovieFrame_OTHER,
    FM_MovieFrame_ENCODER_FRAME,
    FM_MovieFrame_ENCODER_PROFILE,
};

/* Stock asks how large the frame of a movie size and aspect is. An answer with
 * a zero width keeps the stock size. */
struct FM_MovieFrameSize { uint32_t width, height; };
struct FM_MovieFrameSizeAsked {
    uint32_t size, aspect;
    struct FM_MovieFrameSize *answer;
    enum FM_MovieFrameCaller caller;
};
FM_EVENT(FM_MovieFrameSizeAsked, FM_EVENT_TASK, "recorder, display and playback tasks", 0, 0);

/* The recorder opens its encoder for a clip, or finishes the clip's header
 * (`header` set). The header is finished after the recording has ended, so a
 * subscriber answers for the clip it knew then. rowBytes is the length of a
 * row in the encoder's frames; a header ignores it. */
struct FM_MovieFrameClip { uint32_t width, height, rowBytes; };
struct FM_MovieFrameClipAsked {
    const uint8_t *job;
    int header;
    struct FM_MovieFrameClip *answer;
};
FM_EVENT(FM_MovieFrameClipAsked, FM_EVENT_TASK, "recorder task", 0, 0);

/* The provider has accepted a clip's row length and is about to call the stock
 * encoder open. `frame` is the final answer after every subscriber has run.
 * Opened follows once stock returns and the session's row length is restored.
 * These events do not run for headers or an unmodified encoder open. */
struct FM_MovieFrameOpening {
    const uint8_t *job;
    const struct FM_MovieFrameClip *frame;
};
FM_EVENT(FM_MovieFrameOpening, FM_EVENT_TASK, "recorder task", 0, 0);
FM_NOTICE_EVENT(FM_MovieFrameOpened, FM_EVENT_TASK, "recorder task", 0, 0);

/* The scaler's plan for one frame is about to be made. `source` and
 * `destination` are the provider's frame descriptors; pass 0 is the encoder's
 * frame. rowBytes 0 keeps the row length, outputSize 0 the scaler's own output
 * size; otherwise it is a movie size code for this plan alone. */
struct FM_MovieFramePlan { uint32_t rowBytes, outputSize; };
struct FM_MovieFramePlanning {
    const uint8_t *job;
    const uint32_t *source, *destination;
    uint32_t pass;
    struct FM_MovieFramePlan *answer;
};
FM_EVENT(FM_MovieFramePlanning, FM_EVENT_TASK, "recorder task", 0, 0);

/* The plan is made. Follows every FM_MovieFramePlanning. */
FM_NOTICE_EVENT(FM_MovieFramePlanned, FM_EVENT_TASK, "recorder task", 0, 0);
