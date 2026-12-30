#include "../include/fm_debug_platform.h"
#include "debug_agent_xp5_target.generated.h"
#include "xh2_payload.h"

#define PAGE 0x1000ul
#define FAULT 1ul
#define OUTPUT_PAGE 0x0000fffffffff000ul
#define NORMAL_MEMORY 0xf0ul /* of the attribute byte; zero there is device memory */
#define CACHED 0xfful        /* the only attribute the SD card loader loads into */

/* PAR_EL1 for one access. Interrupts are off so that nothing else on this core
 * translates in between. */
static uint64_t translate(uint64_t address, int write)
{
    uint64_t masked, saved, result;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3\n\tmrs %1, par_el1" : "=&r"(masked), "=&r"(saved));
    if (write)
        __asm__ volatile("at s1e1w, %0\n\tisb" : : "r"(address) : "memory");
    else
        __asm__ volatile("at s1e1r, %0\n\tisb" : : "r"(address) : "memory");
    __asm__ volatile("mrs %0, par_el1\n\tmsr par_el1, %1\n\tisb\n\tmsr daif, %2"
                     : "=&r"(result) : "r"(saved), "r"(masked) : "memory");
    return result;
}

static int normal(uint64_t result)
{
    return !(result & FAULT) && (result >> 56 & NORMAL_MEMORY);
}

const FM_DebugLayout *FM_DebugPlatform_layout(void)
{
    static const FM_DebugLayout layout = {
        {{DEBUG_AGENT_XP5_DEBUG_AGENT_PAYLOAD_ADDRESS, DEBUG_AGENT_XP5_DEBUG_AGENT_PAYLOAD_END},
         {DEBUG_AGENT_XP5_DEBUG_AGENT_LIVE_ADDRESS, DEBUG_AGENT_XP5_DEBUG_AGENT_LIVE_END}},
        DEBUG_AGENT_XP5_DEBUG_AGENT_STAGING_ADDRESS, DEBUG_AGENT_XP5_DEBUG_AGENT_ADDRESS,
        DEBUG_AGENT_XP5_DEBUG_AGENT_ADDRESS,         DEBUG_AGENT_XP5_DEBUG_AGENT_END,
    };
    return &layout;
}

uint32_t FM_DebugPlatform_firmware(void)
{
    return DEBUG_AGENT_XP5_XH2_CARD_LOADER_FIRMWARE;
}

int FM_DebugPlatform_readable(uint64_t address)
{
    return normal(translate(address, 0));
}

int FM_DebugPlatform_writable(uint64_t address)
{
    return normal(translate(address, 1));
}

/* The SD card loader's own rule for a page it may load over. */
int FM_DebugPlatform_free(uint64_t address)
{
    const uint64_t page = address & ~(PAGE - 1u), result = translate(page, 1);
    const volatile uint64_t *words = (const volatile uint64_t *)page;
    uint64_t any = 0;

    if ((result & FAULT) || result >> 56 != CACHED || (result & OUTPUT_PAGE) != page)
        return 0;
    for (uint32_t i = 0; i < PAGE / sizeof(*words); ++i)
        any |= words[i];
    return !any || xh2_power_up_page(words);
}

void FM_DebugPlatform_syncCode(uint64_t address, uint64_t bytes)
{
    uint64_t control;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(control));
    const uint64_t data_line = 4ul << (control >> 16 & 15u), code_line = 4ul << (control & 15u);

    for (uint64_t line = address & ~(data_line - 1u); line < address + bytes; line += data_line)
        __asm__ volatile("dc cvac, %0" : : "r"(line) : "memory");
    __asm__ volatile("dsb sy" : : : "memory");
    for (uint64_t line = address & ~(code_line - 1u); line < address + bytes; line += code_line)
        __asm__ volatile("ic ivau, %0" : : "r"(line) : "memory");
    __asm__ volatile("dsb sy\n\tisb" : : : "memory");
}

uint64_t FM_DebugPlatform_call(uint64_t address, const uint64_t a[8])
{
    typedef uint64_t (*Code)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    return ((Code)address)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
}
