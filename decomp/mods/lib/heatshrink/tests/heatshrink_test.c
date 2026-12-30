#include "fm_heatshrink.h"

#include <assert.h>
#include <string.h>

static heatshrink_encoder encoder;
static heatshrink_decoder decoder;
static uint8_t plain[1024];
static uint8_t packed[2048];
static uint8_t back[1024];

int main(void)
{
    static const char text[] = "recipe v2: clarity strong, grain weak, color chrome strong; ";
    unsigned int length = 0;
    while (length + sizeof text - 1 <= sizeof plain) {
        memcpy(plain + length, text, sizeof text - 1);
        length += sizeof text - 1;
    }

    /* Encode to the end of the stream. */
    heatshrink_encoder_reset(&encoder);
    size_t sunk = 0, produced = 0, offset = 0;
    /* The static input buffer is smaller than the input, so sink and drain
     * it in turns. */
    while (offset < length) {
        assert(heatshrink_encoder_sink(&encoder, plain + offset, length - offset, &sunk) == HSER_SINK_OK);
        assert(sunk > 0);
        offset += sunk;
        for (;;) {
            size_t bytes = 0;
            HSE_poll_res poll = heatshrink_encoder_poll(&encoder, packed + produced,
                                                        sizeof packed - produced, &bytes);
            produced += bytes;
            if (poll == HSER_POLL_EMPTY)
                break;
            assert(poll == HSER_POLL_MORE);
        }
    }
    while (heatshrink_encoder_finish(&encoder) != HSER_FINISH_DONE) {
        size_t bytes = 0;
        assert(heatshrink_encoder_poll(&encoder, packed + produced, sizeof packed - produced,
                                       &bytes) == HSER_POLL_EMPTY);
        produced += bytes;
    }
    assert(produced > 0 && produced < length);

    /* Decode it back. */
    heatshrink_decoder_reset(&decoder);
    size_t restored = 0, fed = 0;
    while (fed < produced) {
        assert(heatshrink_decoder_sink(&decoder, packed + fed, produced - fed, &sunk) == HSDR_SINK_OK);
        assert(sunk > 0);
        fed += sunk;
        for (;;) {
            size_t bytes = 0;
            HSD_poll_res poll = heatshrink_decoder_poll(&decoder, back + restored, sizeof back - restored, &bytes);
            restored += bytes;
            if (poll == HSDR_POLL_EMPTY)
                break;
            assert(poll == HSDR_POLL_MORE);
        }
    }
    while (heatshrink_decoder_finish(&decoder) != HSDR_FINISH_DONE) {
        size_t bytes = 0;
        assert(heatshrink_decoder_poll(&decoder, back + restored, sizeof back - restored, &bytes) == HSDR_POLL_EMPTY);
        restored += bytes;
    }
    assert(restored == length);
    assert(memcmp(back, plain, length) == 0);
    return 0;
}
