
/* X70 1.10 kernel cache dispatcher: 0x426b0 DCCMVAC, 0x426cc DCIMVAC,
 * 0x42694 DCCIMVAC, stepping 32 bytes. The stock wrappers at 0x42634/44
 * share this dispatcher; its range paths return without a completion barrier.
 * Supply DSB here so a later publication cannot pass pending writebacks. */
void FM_Caches_lineClean(unsigned long address)
{
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(address) : "memory");
}

void FM_Caches_lineInvalidate(unsigned long address)
{
    __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" :: "r"(address) : "memory");
}

void FM_Caches_lineCleanInvalidate(unsigned long address)
{
    __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(address) : "memory");
}

void FM_Caches_lineComplete(void)
{
    __asm__ volatile("dsb sy" ::: "memory");
}

void FM_Caches_codeInvalidate(void)
{
    __asm__ volatile("dsb sy\n\tmcr p15, 0, %0, c7, c5, 0\n\tdsb sy\n\tisb sy" :: "r"(0) : "memory");
}
