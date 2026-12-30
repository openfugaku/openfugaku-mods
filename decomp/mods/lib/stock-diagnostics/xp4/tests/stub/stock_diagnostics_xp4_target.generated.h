/* Stands in for the target's address: the check's own record. */
#include <stdint.h>
extern uint32_t check_record[3];
#define STOCK_DIAGNOSTICS_XP4_STOCK_SHUTTER_COUNT (&check_record[1])
