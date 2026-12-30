/* Host substitutes for the AArch64 translation and cache helpers: every page
 * translates to itself unless deny_page names it. */
unsigned long deny_page;
unsigned int synchronized;
unsigned long FM_LateHook_translate(unsigned long page) { return page == deny_page ? 0x80d : page; }
void FM_Caches_syncCode(unsigned long start, unsigned long bytes)
{
    (void)start;
    (void)bytes;
    ++synchronized;
}
