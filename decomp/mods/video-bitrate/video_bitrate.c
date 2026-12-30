/* FHD BIT RATE and 4K BIT RATE in MOVIE SET-UP: STANDARD (the camera's own
 * rate) or a chosen rate for the next recording. The movie encoder asks for
 * the choice when a recording is set up, so a change takes effect at the next
 * recording. A choice is offered only when the body's encoder accepts its
 * rate; a body without 4K is built without the 4K row. */
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "fm_movie_encoder.h"
#include "fm_settings_video_bitrate.h"
#include "x70_settings.h"

FM_FEATURE("VIDEO BITRATE");
volatile int FM_VideoBitrate_choice;
#if FM_MOVIE_ENCODER_4K
volatile int FM_VideoBitrate_4kChoice;
#endif

/* Choice indices are the same on every body, in the order below. A body whose
 * encoder stops at a lower rate is built with the first choices only. */
#define FHD_LOW_OPTIONS(X) \
    X("STANDARD", 0, "stock", "STANDARD", "The camera's own rate.") \
    X("12Mbps", 1, "12mbps", "12Mbps", 0) \
    X("16Mbps", 2, "16mbps", "16Mbps", 0) \
    X("24Mbps", 3, "24mbps", "24Mbps", 0)
#if FM_MOVIE_ENCODER_FHD_MAX_KBPS >= 100000
#define FHD_OPTIONS(X) \
    FHD_LOW_OPTIONS(X) \
    X("50Mbps", 4, "50mbps", "50Mbps", 0) \
    X("72Mbps", 5, "72mbps", "72Mbps", 0) \
    X("100Mbps", 6, "100mbps", "100Mbps", 0)
#else
#define FHD_OPTIONS(X) FHD_LOW_OPTIONS(X)
#endif
#define UHD_OPTIONS(X) \
    X("STANDARD", 0, "stock", "STANDARD", "The camera's own rate.") \
    X("130Mbps", 1, "130mbps", "130Mbps", 0) \
    X("160Mbps", 2, "160mbps", "160Mbps", 0) \
    X("200Mbps", 3, "200mbps", "200Mbps", 0)
#define BITRATE_CHOICE(text, key, name, caption, help) {text, key, help, name},

/* kbit/s; 0 is STANDARD, the camera's own rate. */
static const struct FM_ActionChoiceDeclaration fhd_choices[] = {FHD_OPTIONS(BITRATE_CHOICE)};
static const uint32_t fhd_rates[] = {
    0, 12000, 16000, 24000,
#if FM_MOVIE_ENCODER_FHD_MAX_KBPS >= 100000
    50000, 72000, 100000,
#endif
};
#define COUNT(array) (sizeof (array) / sizeof (array)[0])
_Static_assert(COUNT(fhd_choices) == COUNT(fhd_rates), "one rate per FHD choice");
#if FM_MOVIE_ENCODER_4K
static const struct FM_ActionChoiceDeclaration uhd_choices[] = {UHD_OPTIONS(BITRATE_CHOICE)};
static const uint32_t uhd_rates[] = {0, 130000, 160000, 200000};
_Static_assert(COUNT(uhd_choices) == COUNT(uhd_rates), "one rate per 4K choice");
#endif

static uint32_t rate(enum FM_MovieEncoder_Stream stream)
{
    unsigned int choice;
    if (FM_FEATURE_HIDDEN()) return 0;
#if FM_MOVIE_ENCODER_4K
    if (stream == FM_MovieEncoder_UHD) {
        choice = (unsigned int)FM_VideoBitrate_4kChoice;
        return choice < COUNT(uhd_rates) ? uhd_rates[choice] : 0;
    }
#endif
    if (stream != FM_MovieEncoder_FULL_HD) return 0;
    choice = (unsigned int)FM_VideoBitrate_choice;
    return choice < COUNT(fhd_rates) ? fhd_rates[choice] : 0;
}

static void start(void) { FM_MovieEncoder_setRateQuery(rate); }
FM_ON(FM_BootScreenOn, start);

static int enabled(uint32_t item)
{
    (void)item;
    return !FM_FEATURE_HIDDEN();
}

static int decode(const char *text, int length)
{
    int choice;
    if (!FM_VideoBitrateDecode(text, (size_t)length, &choice)) return -22;
    /* A card from a body with higher rates: keep this camera's own rate. */
    FM_VideoBitrate_choice = (unsigned int)choice < COUNT(fhd_rates) ? choice : 0;
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    return FM_VideoBitrateEncode(FM_VideoBitrate_choice, writer);
}

static char buffer[32];
FM_NATIVE_SETTINGS_SECTION(video_bitrate_settings, WHEN_READY, "video_bitrate",
                           decode, encode, buffer, sizeof buffer, 0);
FM_ACTION(video_bitrate_fhd, .label = "FHD BIT RATE",
          .value = &FM_VideoBitrate_choice, .enabled = enabled,
          FM_CHOICES(fhd_choices), .settings = &video_bitrate_settings);

#if FM_MOVIE_ENCODER_4K
static int decode_4k(const char *text, int length)
{
    int choice;
    if (!FM_VideoBitrate4kDecode(text, (size_t)length, &choice)) return -22;
    FM_VideoBitrate_4kChoice = choice;
    return 1;
}

static int encode_4k(struct x70_json_writer *writer)
{
    return FM_VideoBitrate4kEncode(FM_VideoBitrate_4kChoice, writer);
}

static char buffer_4k[32];
FM_NATIVE_SETTINGS_SECTION(video_bitrate_4k_settings, WHEN_READY, "video_bitrate_4k",
                           decode_4k, encode_4k, buffer_4k, sizeof buffer_4k, 0);
FM_ACTION(video_bitrate_4k, .label = "4K BIT RATE",
          .value = &FM_VideoBitrate_4kChoice, .enabled = enabled,
          FM_CHOICES(uhd_choices), .settings = &video_bitrate_4k_settings);
#endif

FM_MENU(video_bitrate_fhd, VALUE(video_bitrate_fhd));
#if FM_MOVIE_ENCODER_4K
FM_MENU(video_bitrate_4k, VALUE(video_bitrate_4k));
#endif
#if defined(A7_CARD_TARGET)
/* The X-T20 native menu lists rows after a stock row. */
FM_MENU_ATTACH(video_bitrate_fhd, AFTER(movie.mic_remote_release));
#if FM_MOVIE_ENCODER_4K
FM_MENU_ATTACH(video_bitrate_4k, AFTER(movie.mic_remote_release));
#endif
#else
/* An EXR II menu adds the rows at the end of the MOVIE SET-UP page. */
FM_MENU_ATTACH(video_bitrate_fhd, IN(movie));
#if FM_MOVIE_ENCODER_4K
FM_MENU_ATTACH(video_bitrate_4k, IN(movie));
#endif
#endif
