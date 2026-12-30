/* The stock addresses of core-clock/xp5, here objects of clock_check.c. */
#include <stdint.h>
struct ClockLevel { uint32_t level, vote; };
struct ClockCode { uint32_t vote, word; };
struct ClockDescription { uint32_t divider; struct ClockCode codes[33]; uint32_t start; };
struct Temperature { uint32_t other[4], computed, told; };
extern uint32_t stock_votes[];
extern struct ClockLevel stock_levels[24];
extern struct ClockDescription stock_description;
extern struct Temperature stock_temperatures[6];
extern uint16_t stock_processor;
int stock_vote(uint32_t client, uint32_t level);
int stock_read(uint32_t divider, uint32_t *word);
#define CORE_CLOCK_XP5_CORE_CLOCK_VOTE ((uintptr_t)stock_vote)
#define CORE_CLOCK_XP5_CORE_CLOCK_VOTES ((uintptr_t)stock_votes)
#define CORE_CLOCK_XP5_CORE_CLOCK_CLIENT 0x2c
#define CORE_CLOCK_XP5_CORE_CLOCK_LEVELS ((uintptr_t)stock_levels)
#define CORE_CLOCK_XP5_CORE_CLOCK_DESCRIPTION ((uintptr_t)&stock_description)
#define CORE_CLOCK_XP5_CORE_CLOCK_READ ((uintptr_t)stock_read)
#define CORE_CLOCK_XP5_CORE_CLOCK_DIVIDER 2
#define CORE_CLOCK_XP5_CORE_CLOCK_HEAT_STATES ((uintptr_t)stock_temperatures)
#define CORE_CLOCK_XP5_CORE_CLOCK_HEAT_PROCESSOR ((uintptr_t)&stock_processor)
