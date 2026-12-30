#include "x70_tone_text.h"
#include "../../include/x70_tone_fx.h"

#include <assert.h>
#include <string.h>

/* Hue indices follow the header's list: RED ORANGE YELLOW GREEN CYAN BLUE
 * PURPLE MAGENTA. */
int main(void)
{
    struct x70_tone_settings s = {0};

    assert(x70_tone_text_parse("vignette weak, rolloff strong, shadows cyan weak, "
                               "highlights orange strong, balance +1", &s));
    assert(s.vignette == 1 && s.rolloff == 2);
    assert(s.shadow == 1 && s.shadow_hue == 4);
    assert(s.highlight == 2 && s.highlight_hue == 1);
    assert(s.balance == 1);

    /* Fuji's and recipe sites' monochrome notation, with punctuation and
     * case ignored. */
    struct x70_tone_settings m = {0};
    assert(x70_tone_text_parse("Monochromatic Color: WC +2, MG -1", &m));
    assert(m.wc == 2 && m.mg == -1);

    /* "highlight" and "toning" are ignored, so a rolloff reads. */
    struct x70_tone_settings r = {0};
    assert(x70_tone_text_parse("Highlight ROLLOFF strong", &r));
    assert(r.rolloff == 2);

    /* MEDIUM exists for the vignette only, and unknown words are refused
     * without guessing. */
    struct x70_tone_settings v = {0};
    assert(x70_tone_text_parse("vignette medium", &v) && v.vignette == 2);
    assert(!x70_tone_text_parse("vignette sparkly", &v));
    assert(!x70_tone_text_parse("balance quite +1", &v));
    assert(!x70_tone_text_parse("shadowy weak", &v));

    /* The canonical texts read again as the same settings. */
    char effects[160], mono[32];
    x70_tone_text_format(&s, effects, sizeof effects, mono, sizeof mono);
    assert(strcmp(effects, "vignette weak, rolloff strong, shadows cyan weak, "
                           "highlights orange strong, balance +1") == 0);
    assert(mono[0] == 0);
    struct x70_tone_settings again = {0};
    assert(x70_tone_text_parse(effects, &again));
    assert(again.vignette == s.vignette && again.rolloff == s.rolloff);
    assert(again.shadow == s.shadow && again.shadow_hue == s.shadow_hue);
    assert(again.highlight == s.highlight && again.highlight_hue == s.highlight_hue);
    assert(again.balance == s.balance);

    x70_tone_text_format(&m, effects, sizeof effects, mono, sizeof mono);
    assert(effects[0] == 0);
    assert(strcmp(mono, "WC +2 MG -1") == 0);
    return 0;
}
