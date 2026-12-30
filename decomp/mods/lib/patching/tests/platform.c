/* Host substitutes for the AArch64 translation and cache helpers. */
unsigned long fake_par;
unsigned int synchronized;
unsigned long FM_LateHook_translate(unsigned long page) { (void)page; return fake_par; }
void FM_Caches_syncCode(unsigned long start, unsigned long bytes)
{
    (void)start;
    (void)bytes;
    ++synchronized;
}
