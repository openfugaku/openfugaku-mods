/* Host check for decomp/mods/lib/movie-encoder/xp4/movie_encoder.c.
 *
 * Exercises the real provider under both XP4 movie-type layouts (X-S10/X-T4
 * and X-T3): capability/limit queries, clip query retention, NULL and ~0u
 * settings pointers, a full 0..255 movie-type sweep, zero keep-stock behavior,
 * override cap boundaries, stock rate 0, and query replacement/clearing. */
#include "fm_movie_encoder.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(FM_MOVIE_ENCODER_4K == 1, "XP4 provider declares 4K support");
_Static_assert(FM_MOVIE_ENCODER_FHD_MAX_KBPS == 198656u, "XP4 cap matches stock 200 Mbps stand-in");

/* Symbols the provider binds against stock firmware. */
char movie_encoder_rate_call[4];
unsigned char *volatile movie_record_settings_pointer;
extern uint32_t FM_MovieEncoder_rateEvidence[5];
unsigned int FM_MovieEncoder_rate(unsigned int id);

static unsigned int stub_stock_rate;
static unsigned int last_cfgstore_id;
static unsigned int cfgstore_calls;

unsigned int cfgstore_get24(unsigned int id)
{
    last_cfgstore_id = id;
    ++cfgstore_calls;
    return stub_stock_rate;
}

static uint32_t query_fhd_answer;
static uint32_t query_uhd_answer;
static unsigned int rate_query_calls;
static enum FM_MovieEncoder_Stream last_query_stream;

static uint32_t test_rate_query(enum FM_MovieEncoder_Stream stream)
{
    ++rate_query_calls;
    last_query_stream = stream;
    if (stream == FM_MovieEncoder_FULL_HD) return query_fhd_answer;
    if (stream == FM_MovieEncoder_UHD) return query_uhd_answer;
    return 0xdeadbeefu;
}

static uint32_t alt_query_answer;
static unsigned int alt_query_calls;

static uint32_t alt_rate_query(enum FM_MovieEncoder_Stream stream)
{
    (void)stream;
    ++alt_query_calls;
    return alt_query_answer;
}

static unsigned int clip_query_calls;

static uint32_t test_clip_query(void)
{
    ++clip_query_calls;
    return 3600u;
}

static int failures;
#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #condition); \
            ++failures; \
        } \
    } while (0)

static void reset_state(void)
{
    stub_stock_rate = 99328u;
    last_cfgstore_id = 0;
    cfgstore_calls = 0;
    query_fhd_answer = 0;
    query_uhd_answer = 0;
    rate_query_calls = 0;
    last_query_stream = FM_MovieEncoder_STREAMS;
    alt_query_answer = 0;
    alt_query_calls = 0;
    clip_query_calls = 0;
    movie_record_settings_pointer = NULL;
    FM_MovieEncoder_setRateQuery(NULL);
    FM_MovieEncoder_setClipQuery(NULL);
    memset(FM_MovieEncoder_rateEvidence, 0, sizeof(FM_MovieEncoder_rateEvidence));
}

static void check_evidence(unsigned int id, uint32_t stock, uint32_t returned,
                           uint32_t type, uint32_t stream)
{
    CHECK(FM_MovieEncoder_rateEvidence[0] == id);
    CHECK(FM_MovieEncoder_rateEvidence[1] == stock);
    CHECK(FM_MovieEncoder_rateEvidence[2] == returned);
    CHECK(FM_MovieEncoder_rateEvidence[3] == type);
    CHECK(FM_MovieEncoder_rateEvidence[4] == stream);
}

static unsigned int expected_stream(unsigned int type)
{
    if (type == FM_MOVIE_ENCODER_XP4_FULL_HD_TYPE) return FM_MovieEncoder_FULL_HD;
    if (type >= FM_MOVIE_ENCODER_XP4_UHD_FIRST_TYPE && type <= FM_MOVIE_ENCODER_XP4_UHD_LAST_TYPE)
        return FM_MovieEncoder_UHD;
    return FM_MovieEncoder_STREAMS;
}

static void test_capabilities_and_clip_query(void)
{
    unsigned char settings[FM_MOVIE_ENCODER_XP4_TYPE_OFFSET + 16];
    memset(settings, 0xee, sizeof(settings));
    settings[FM_MOVIE_ENCODER_XP4_TYPE_OFFSET] = (unsigned char)FM_MOVIE_ENCODER_XP4_FULL_HD_TYPE;

    reset_state();
    CHECK(FM_MovieEncoder_hasStream(FM_MovieEncoder_FULL_HD));
    CHECK(FM_MovieEncoder_hasStream(FM_MovieEncoder_UHD));
    CHECK(!FM_MovieEncoder_hasStream(FM_MovieEncoder_STREAMS));
    CHECK(!FM_MovieEncoder_hasStream((enum FM_MovieEncoder_Stream)2));
    CHECK(!FM_MovieEncoder_hasStream((enum FM_MovieEncoder_Stream)99));
    CHECK(!FM_MovieEncoder_hasStream((enum FM_MovieEncoder_Stream)-1));

    CHECK(FM_MovieEncoder_maxRateKbps(FM_MovieEncoder_FULL_HD) == 198656u);
    CHECK(FM_MovieEncoder_maxRateKbps(FM_MovieEncoder_UHD) == 198656u);
    CHECK(FM_MovieEncoder_maxRateKbps(FM_MovieEncoder_STREAMS) == 198656u);

    CHECK(!FM_MovieEncoder_limitsClips());
    FM_MovieEncoder_setClipQuery(test_clip_query);
    CHECK(!FM_MovieEncoder_limitsClips());

    movie_record_settings_pointer = settings;
    stub_stock_rate = 99328u;
    CHECK(FM_MovieEncoder_rate(0x8e8cu) == 99328u);
    CHECK(clip_query_calls == 0);

    FM_MovieEncoder_setClipQuery(NULL);
    CHECK(!FM_MovieEncoder_limitsClips());
    CHECK(clip_query_calls == 0);
}

static void test_invalid_settings_pointers(void)
{
    reset_state();
    FM_MovieEncoder_setRateQuery(test_rate_query);
    query_fhd_answer = 16000u;
    query_uhd_answer = 130000u;
    stub_stock_rate = 49664u;

    /* NULL settings pointer keeps stock rate and does not invoke query. */
    movie_record_settings_pointer = NULL;
    CHECK(FM_MovieEncoder_rate(0x8e8fu) == 49664u);
    CHECK(cfgstore_calls == 1 && last_cfgstore_id == 0x8e8fu);
    CHECK(rate_query_calls == 0);
    check_evidence(0x8e8fu, 49664u, 49664u, 0u, FM_MovieEncoder_STREAMS);

    /* All-ones sentinel (after recording ends) keeps stock rate without dereference. */
    stub_stock_rate = 198656u;
    movie_record_settings_pointer = (unsigned char *)(uintptr_t)~0u;
    CHECK(FM_MovieEncoder_rate(0x8e89u) == 198656u);
    CHECK(cfgstore_calls == 2 && last_cfgstore_id == 0x8e89u);
    CHECK(rate_query_calls == 0);
    check_evidence(0x8e89u, 198656u, 198656u, 0u, FM_MovieEncoder_STREAMS);
}

static void test_full_type_byte_sweep(void)
{
    unsigned char settings[FM_MOVIE_ENCODER_XP4_TYPE_OFFSET + 16];
    memset(settings, 0xee, sizeof(settings));

    reset_state();
    FM_MovieEncoder_setRateQuery(test_rate_query);
    query_fhd_answer = 16000u;
    query_uhd_answer = 130000u;
    stub_stock_rate = 99328u;
    movie_record_settings_pointer = settings;

    for (unsigned int type = 0; type <= 255u; ++type) {
        settings[FM_MOVIE_ENCODER_XP4_TYPE_OFFSET] = (unsigned char)type;
        rate_query_calls = 0;
        last_query_stream = FM_MovieEncoder_STREAMS;
        cfgstore_calls = 0;

        unsigned int want_stream = expected_stream(type);
        uint32_t want_rate = stub_stock_rate;
        if (want_stream == FM_MovieEncoder_FULL_HD) want_rate = 16000u;
        else if (want_stream == FM_MovieEncoder_UHD) want_rate = 130000u;

        unsigned int id = 0x8e80u + (type & 0x0fu);
        unsigned int got = FM_MovieEncoder_rate(id);
        CHECK(got == want_rate);
        CHECK(cfgstore_calls == 1 && last_cfgstore_id == id);
        if (want_stream < FM_MovieEncoder_STREAMS) {
            CHECK(rate_query_calls == 1);
            CHECK(last_query_stream == (enum FM_MovieEncoder_Stream)want_stream);
        } else {
            CHECK(rate_query_calls == 0);
        }
        check_evidence(id, stub_stock_rate, want_rate, type, want_stream);
    }
}

static void test_rate_overrides_cap_and_query_updates(void)
{
    unsigned char settings[FM_MOVIE_ENCODER_XP4_TYPE_OFFSET + 16];
    memset(settings, 0xee, sizeof(settings));

    const unsigned int stream_types[2] = {
        FM_MOVIE_ENCODER_XP4_FULL_HD_TYPE,
        FM_MOVIE_ENCODER_XP4_UHD_FIRST_TYPE,
    };
    const uint32_t stock_rates[] = {0u, 49664u, 99328u, 198656u, 397312u};
    const struct {
        uint32_t wanted;
        uint32_t expected;
    } override_cases[] = {
        {1u, 1u},
        {16000u, 16000u},
        {130000u, 130000u},
        {198655u, 198655u},
        {198656u, 198656u},
        {198657u, 198656u},
        {200000u, 198656u},
        {400000u, 198656u},
        {UINT32_MAX, 198656u},
    };

    for (size_t s = 0; s < 2; ++s) {
        unsigned int type = stream_types[s];
        unsigned int stream = (unsigned int)s;

        /* NULL query keeps every stock rate unchanged, including 397312. */
        reset_state();
        settings[FM_MOVIE_ENCODER_XP4_TYPE_OFFSET] = (unsigned char)type;
        movie_record_settings_pointer = settings;
        for (size_t i = 0; i < sizeof(stock_rates) / sizeof(stock_rates[0]); ++i) {
            stub_stock_rate = stock_rates[i];
            CHECK(FM_MovieEncoder_rate(0x8e86u) == stock_rates[i]);
            check_evidence(0x8e86u, stock_rates[i], stock_rates[i], type, stream);
        }

        /* Query returning 0 keeps every stock rate unchanged (including 397312). */
        FM_MovieEncoder_setRateQuery(test_rate_query);
        query_fhd_answer = 0u;
        query_uhd_answer = 0u;
        for (size_t i = 0; i < sizeof(stock_rates) / sizeof(stock_rates[0]); ++i) {
            stub_stock_rate = stock_rates[i];
            rate_query_calls = 0;
            CHECK(FM_MovieEncoder_rate(0x8e86u) == stock_rates[i]);
            CHECK(rate_query_calls == 1 && last_query_stream == (enum FM_MovieEncoder_Stream)stream);
            check_evidence(0x8e86u, stock_rates[i], stock_rates[i], type, stream);
        }

        /* Nonzero query overrides stock rate and clamps at FM_MOVIE_ENCODER_FHD_MAX_KBPS. */
        stub_stock_rate = 99328u;
        for (size_t i = 0; i < sizeof(override_cases) / sizeof(override_cases[0]); ++i) {
            query_fhd_answer = override_cases[i].wanted;
            query_uhd_answer = override_cases[i].wanted;
            rate_query_calls = 0;
            CHECK(FM_MovieEncoder_rate(0x8e8cu) == override_cases[i].expected);
            CHECK(rate_query_calls == 1 && last_query_stream == (enum FM_MovieEncoder_Stream)stream);
            check_evidence(0x8e8cu, 99328u, override_cases[i].expected, type, stream);
        }

        /* Stock rate 0 is overridden when query is nonzero, stays 0 when query is 0 or NULL. */
        stub_stock_rate = 0u;
        query_fhd_answer = 50000u;
        query_uhd_answer = 50000u;
        CHECK(FM_MovieEncoder_rate(0x8e8fu) == 50000u);
        check_evidence(0x8e8fu, 0u, 50000u, type, stream);

        query_fhd_answer = 0u;
        query_uhd_answer = 0u;
        CHECK(FM_MovieEncoder_rate(0x8e8fu) == 0u);
        check_evidence(0x8e8fu, 0u, 0u, type, stream);
    }

    /* Replacing and clearing the registered rate query takes effect immediately. */
    reset_state();
    settings[FM_MOVIE_ENCODER_XP4_TYPE_OFFSET] = (unsigned char)FM_MOVIE_ENCODER_XP4_FULL_HD_TYPE;
    movie_record_settings_pointer = settings;
    stub_stock_rate = 99328u;

    FM_MovieEncoder_setRateQuery(test_rate_query);
    query_fhd_answer = 25000u;
    CHECK(FM_MovieEncoder_rate(0x8e8cu) == 25000u);
    CHECK(rate_query_calls == 1 && alt_query_calls == 0);

    FM_MovieEncoder_setRateQuery(alt_rate_query);
    alt_query_answer = 75000u;
    CHECK(FM_MovieEncoder_rate(0x8e8cu) == 75000u);
    CHECK(rate_query_calls == 1 && alt_query_calls == 1);

    FM_MovieEncoder_setRateQuery(NULL);
    CHECK(FM_MovieEncoder_rate(0x8e8cu) == 99328u);
    CHECK(rate_query_calls == 1 && alt_query_calls == 1);
}

int main(void)
{
    test_capabilities_and_clip_query();
    test_invalid_settings_pointers();
    test_full_type_byte_sweep();
    test_rate_overrides_cap_and_query_updates();
    if (failures) return EXIT_FAILURE;
    puts("movie_encoder_xp4: ok");
    return 0;
}
