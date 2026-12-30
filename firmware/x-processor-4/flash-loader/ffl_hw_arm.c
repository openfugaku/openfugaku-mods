/*
 * ARM shim of the flash-loader hardware interface. Volatile word accesses,
 * CP15 operations and ldm/stm copies; the MMU is off, so every access is
 * aligned by construction. Nothing here issues a flash command.
 */
#include "ffl_hw.h"

u32 ffl_hw_read32(u32 address)
{
	return *(volatile u32 *)(unsigned long)address;
}

void ffl_hw_write32(u32 address, u32 value)
{
	*(volatile u32 *)(unsigned long)address = value;
}

void ffl_hw_copy_words(u32 destination, u32 source, u32 bytes)
{
	if (bytes == 0 || (bytes & 31) || ((destination | source) & 3))
		return;
	register u32 d __asm__("r0") = destination;
	register u32 s __asm__("r1") = source;
	register u32 n __asm__("r2") = bytes;
	__asm__ volatile("1: ldmia %1!, {r3-r10}\n\tstmia %0!, {r3-r10}\n\tsubs %2, %2, #32\n\tbne 1b"
	                 : "+r"(d), "+r"(s), "+r"(n) : : "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "memory", "cc");
}

void ffl_hw_zero_words(u32 destination, u32 bytes)
{
	if (bytes == 0 || (bytes & 31) || (destination & 3))
		return;
	register u32 d __asm__("r0") = destination;
	register u32 n __asm__("r2") = bytes;
	__asm__ volatile("mov r3, #0\n\tmov r4, #0\n\tmov r5, #0\n\tmov r6, #0\n\tmov r7, #0\n\tmov r8, #0\n\tmov r9, #0\n\tmov r10, #0\n"
	                 "1: stmia %0!, {r3-r10}\n\tsubs %1, %1, #32\n\tbne 1b"
	                 : "+r"(d), "+r"(n) : : "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "memory", "cc");
}

void ffl_hw_barrier(void)
{
	__asm__ volatile("dsb" ::: "memory");
}

void ffl_hw_clean_word(u32 address)
{
	__asm__ volatile("mcr p15, 0, %0, c7, c11, 1" : : "r"(address) : "memory"); /* DCCMVAU */
}

int ffl_hw_can_write(u32 address)
{
	/* Interrupts stay masked from the translation to the PAR read, so no handler can replace PAR. */
	u32 par, cpsr;
	__asm__ volatile("mrs %1, cpsr\n\tcpsid if\n\tmcr p15, 0, %2, c7, c8, 1\n\tisb\n\tmrc p15, 0, %0, c7, c4, 0\n\t"
	                 "msr cpsr_c, %1"
	                 : "=&r"(par), "=&r"(cpsr) : "r"(address) : "memory");
	return !(par & 1u);
}

static void set_descriptor(volatile u32 *descriptor, u32 value, u32 va)
{
	/* Table walks are uncached: the edit is cleaned to the point of coherency before the TLB entry goes. */
	*descriptor = value;
	__asm__ volatile("dsb\n\tmcr p15, 0, %0, c7, c10, 1\n\tdsb\n\tmcr p15, 0, %1, c8, c3, 1\n\tdsb\n\tisb"
	                 : : "r"(descriptor), "r"(va & ~0xfffu) : "memory");
}

int ffl_hw_write_unmapped(u32 address, u32 expected, u32 replacement)
{
	u32 ttbr, cpsr, saved, temporary, word;
	volatile u32 *descriptor;
	int result;
	__asm__ volatile("mrc p15, 0, %0, c2, c0, 0" : "=r"(ttbr));
	descriptor = (volatile u32 *)(ttbr & ~0x3fffu) + (address >> 20);
	saved = *descriptor;
	if ((saved & 3u) == 1u) {               /* coarse second-level table */
		descriptor = (volatile u32 *)(saved & ~0x3ffu) + ((address >> 12) & 0xffu);
		saved = *descriptor;
		if ((saved & 3u) != 0u || (saved & ~0xfffu) != (address & ~0xfffu))
			return 0;
		temporary = (address & ~0xfffu) | 0x5eu;     /* small page: AP 01, TEX 001, C, B */
	} else {
		if ((saved & 3u) != 0u || (saved & 0xfff00000u) != (address & 0xfff00000u))
			return 0;
		temporary = (address & 0xfff00000u) | 0x140eu; /* section: AP 01, TEX 001, C, B, domain 0 */
	}
	__asm__ volatile("mrs %0, cpsr\n\tcpsid if" : "=r"(cpsr) : : "memory");
	set_descriptor(descriptor, temporary, address);
	word = *(volatile u32 *)address;
	if (word == expected) {
		*(volatile u32 *)address = replacement;
		result = 1;
	} else {
		result = word == replacement ? 2 : -1;
	}
	__asm__ volatile("dsb\n\tmcr p15, 0, %0, c7, c10, 1\n\tdsb" : : "r"(address) : "memory");
	set_descriptor(descriptor, saved, address);
	__asm__ volatile("msr cpsr_c, %0" : : "r"(cpsr) : "memory");
	return result;
}

void ffl_hw_code_sync(void)
{
	u32 zero = 0;
	__asm__ volatile("dsb\n\tmcr p15, 0, %0, c7, c1, 0\n\tmcr p15, 0, %0, c7, c1, 6\n\tdsb\n\tisb" : : "r"(zero) : "memory");
}

void ffl_hw_icache(int on)
{
	u32 zero = 0, sctlr;
	__asm__ volatile("mcr p15, 0, %0, c7, c5, 0\n\tdsb\n\tisb" : : "r"(zero) : "memory");
	__asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
	sctlr = on ? sctlr | 0x1000u : sctlr & ~0x1000u;
	__asm__ volatile("mcr p15, 0, %0, c1, c0, 0\n\tisb" : : "r"(sctlr) : "memory");
}

u32 ffl_hw_core_id(void)
{
	u32 mpidr;
	__asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));
	return mpidr & 3u;
}

u32 ffl_hw_sctlr(void)
{
	u32 value;
	__asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(value));
	return value;
}

u32 ffl_hw_cpsr(void)
{
	u32 value;
	__asm__ volatile("mrs %0, cpsr" : "=r"(value));
	return value;
}

void ffl_hw_cycles_enable(void)
{
	u32 pmcr = 7, enable = 0x80000000u;
	__asm__ volatile("mcr p15, 0, %0, c9, c12, 0\n\tmcr p15, 0, %1, c9, c12, 1" : : "r"(pmcr), "r"(enable));
}

u32 ffl_hw_cycles(void)
{
	u32 value;
	__asm__ volatile("mrc p15, 0, %0, c9, c13, 0" : "=r"(value));
	return value;
}

void ffl_hw_spin_hint(void)
{
	__asm__ volatile("nop");
}

void ffl_hw_enter_ram0(void)
{
	__asm__ volatile("mov r0, #0\n\tbx r0" : : : "r0", "memory");
	__builtin_unreachable();
}

void ffl_hw_halt(void)
{
	for (;;)
		__asm__ volatile("wfi");
}
