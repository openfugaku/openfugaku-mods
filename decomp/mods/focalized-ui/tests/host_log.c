/* Host build of lib/log's recorder for Focalized UI host tests: the production
 * recorder with the service substitutes the log tests use. */
#define FM_LOG_HOST 1
#include "../../lib/log/tests/host.c"
#include "../../lib/log/log.c"
