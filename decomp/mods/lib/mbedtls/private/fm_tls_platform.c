#include "mbedtls/entropy.h"
#include "mbedtls/platform.h"

#include <time.h>

#include "fm_tls_platform.h"

#if defined(MBEDTLS_PLATFORM_MS_TIME_ALT)
mbedtls_ms_time_t mbedtls_ms_time(void)
{
    mbedtls_ms_time_t now = (mbedtls_ms_time_t) fm_tls_time(NULL);
    return now * 1000;
}
#endif

#if defined(MBEDTLS_ENTROPY_HARDWARE_ALT)
int mbedtls_hardware_poll(void *data, unsigned char *output,
                          size_t len, size_t *olen)
{
    size_t estimate_bits = 0;

    (void) data;
    if (olen == NULL || (output == NULL && len != 0)) {
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    }
    if (fm_tls_entropy(output, len, &estimate_bits) != 0) {
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    }
    *olen = len;
    return 0;
}
#endif

/* Civil-time conversion for certificate validity checks. The camera has no
 * gmtime() dependency: the platform only supplies the epoch seconds. */
#if defined(MBEDTLS_HAVE_TIME_DATE) && defined(MBEDTLS_PLATFORM_GMTIME_R_ALT)
struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *tt,
                                     struct tm *tm_buf)
{
    long long seconds, days, remainder;
    long long era, year, day_of_year;
    unsigned long long day_of_era, year_of_era, month_prime, day, month;
    long long z;

    if (tt == NULL || tm_buf == NULL) {
        return NULL;
    }

    seconds = (long long) *tt;
    days = seconds / 86400;
    remainder = seconds % 86400;
    if (remainder < 0) {
        remainder += 86400;
        days--;
    }

    z = days + 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    day_of_era = (unsigned long long) (z - era * 146097);
    year_of_era = (day_of_era - day_of_era / 1460 +
                   day_of_era / 36524 - day_of_era / 146096) / 365;
    year = (long long) year_of_era + era * 400;
    day_of_year = (long long) (day_of_era -
                               (365 * year_of_era + year_of_era / 4 -
                                year_of_era / 100));
    month_prime = (5 * (unsigned long long) day_of_year + 2) / 153;
    day = (unsigned long long) day_of_year -
          (153 * month_prime + 2) / 5 + 1;
    month = month_prime < 10 ? month_prime + 3 : month_prime - 9;
    year += month <= 2;

    tm_buf->tm_year = (int) (year - 1900);
    tm_buf->tm_mon = (int) (month - 1);
    tm_buf->tm_mday = (int) day;
    tm_buf->tm_hour = (int) (remainder / 3600);
    tm_buf->tm_min = (int) ((remainder % 3600) / 60);
    tm_buf->tm_sec = (int) (remainder % 60);
    tm_buf->tm_wday = (int) ((days % 7 + 11) % 7);
    {
        static const int month_start[12] = {
            0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334
        };
        int leap = (year % 4 == 0 &&
                    (year % 100 != 0 || year % 400 == 0));
        tm_buf->tm_yday = month_start[month - 1] +
                          (month > 2 ? leap : 0) + (int) day - 1;
    }
    tm_buf->tm_isdst = 0;
    return tm_buf;
}
#endif

#if defined(__arm__)
/* The camera compiler defines __unix__, so Mbed TLS's PSA random generator
 * calls getpid() to notice a forked child (psa_crypto_random.c). The camera
 * runs one process and never forks: one constant identity is exact. */
int getpid(void)
{
    return 1;
}
#endif
