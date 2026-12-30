/*
 * X-Processor 5 SD autostart stub (runs from boot SRAM at AArch64 EL3 with
 * MMU and caches off, after stock stage one has trained DDR and copied the
 * stock reset stage to DRAM 0).
 *
 * Absent SD card: polls present-state bit 16, the bit the mask ROM's own SD
 * host initialization (0xfff06dcc) waits on before it touches the host, a
 * bounded number of times with an instruction-count spin between reads, then
 * returns so stock DRAM 0 boots. This path calls no ROM code and depends on
 * no timer.
 *
 * SD card present: uses the mask boot ROM filesystem driver to mount the SD
 * card. A firmware update file on the SD card ends the attempt, so a stock
 * update start runs unmodified. Otherwise it reads and verifies FFAUTO.BIN,
 * checks that every address the payload patches lies inside the configured
 * range, verifies the stock reset stage CRC32 and both call sites, then
 * installs Stage A in the reset stage's NOP padding. Any failure leaves
 * DRAM 0 untouched and falls back to a stock boot.
 *
 * Every run leaves a struct fm_xp5_report in SRAM so a camera run can read
 * what the stub observed. The two-slot build samples both active-low pins
 * before using SRAM, so there an empty boot leaves a report only in the
 * diagnostic variant.
 */
#include <stdint.h>
#include <stddef.h>

#define CRC_POLY 0xedb88320u
#define AUTO_MAGIC 0x55414d46u /* 'FMAU' */
#define AUTO_VERSION 1u
#ifndef AUTO_MAX_WORDS
#define AUTO_MAX_WORDS 16u /* the facts' stage2.max_words, when a body needs more */
#endif
/* AUTO_NOR_IMAGE (the facts' flash.auto_image_offset, mapped): FFAUTO.BIN's bytes are in internal
 * flash beside the stub. The SD card then only has to be inserted (an empty slot starts stock); no
 * mask ROM code runs and no card data is read. */
#define SD_MAX_PAD_WRITES 8u
#define A64_NOP 0xd503201fu
#define REPORT_MAGIC 0x50524d46u /* 'FMRP' */

#define ROM_FS_BYTES 0x258u
#define ROM_FILE_BYTES 0x68u
#define ROM_FILE_SIZE_OFFSET 0x18u

struct fm_xp5_reg_write {
	uint64_t addr;
	uint64_t val;
};

struct fm_xp5_config {
	uint64_t stack_top;                /* [0] read by sd_autostart_entry.S */
	uint64_t stock_continuation;       /* [1] read by sd_autostart_entry.S */
	uint64_t rom_clear_workspace;      /* [2] */
	uint64_t rom_mount;                /* [3] */
	uint64_t rom_open;                 /* [4] */
	uint64_t rom_read;                 /* [5] */
	uint64_t rom_close;                /* [6] */
	uint64_t sd_clk_reg;               /* [7] */
	uint64_t sd_clk_val;               /* [8] */
	uint64_t sd_rst_reg;               /* [9] */
	uint64_t sd_rst_val;               /* [10] */
	uint64_t sdhci_present_state;      /* [11] */
	uint64_t sdhci_card_inserted_mask; /* [12] */
	uint64_t auto_buffer;              /* [13] */
	uint64_t auto_max_bytes;           /* [14] */
	uint64_t workspace;                /* [15] */
	uint64_t crc_table;                /* [16] */
	uint64_t reset_ram_address;        /* [17] */
	uint64_t reset_size;               /* [18] */
	uint64_t reset_crc32;              /* [19] */
	uint64_t section4_call_site;       /* [20] */
	uint64_t section4_call_old;        /* [21] */
	uint64_t section4_decode_fn;       /* [22] */
	uint64_t trampoline_address;       /* [23] */
	uint64_t trampoline_max_bytes;     /* [24] */
	uint64_t stage2_call_site;         /* [25] */
	uint64_t stage2_call_old;          /* [26] */
	uint64_t stage2_decode_fn;         /* [27] */
	uint64_t stage2_trampoline_address;/* [28] */
	uint64_t stage2_trampoline_max;    /* [29] */
	uint64_t sdhci_present_polls;      /* [30] */
	uint64_t sdhci_present_spin;       /* [31] */
	uint64_t report;                   /* [32] */
	uint64_t stage2_tail_address;      /* [33] first loaded word after Stage B's padding */
	uint64_t stage2_tail_word;         /* [34] */
	uint64_t patch_min;                /* [35] lowest address a payload may patch */
	uint64_t patch_max;                /* [36] end of that range */
	char body_update_name[16];         /* [37..38] NUL-terminated body FWUP*.DAT name */
	struct fm_xp5_reg_write sd_pad_writes[SD_MAX_PAD_WRITES]; /* [39..54] ROM 0xfff06bf8 SD0 pinmux/enable */
	/* [55..56] Where the payload region may go, when it is not inside patch_min..patch_max
	 * (GFX100RF: the mod region at 0x600000 lies in the gap between unit 0's BSS and unit 3,
	 * while the code words lie in section 6). 0 and 0 = the patch range for both. */
	uint64_t region_min;
	uint64_t region_max;
};

_Static_assert(sizeof(struct fm_xp5_config) == (39 + 2 * SD_MAX_PAD_WRITES + 2) * 8, "fm_xp5_config layout");

/* What the stub observed; read back from SRAM after the boot. */
struct fm_xp5_report {
	uint32_t magic;
	int32_t status;          /* fm_autostart_main's result */
	uint32_t present_first;  /* present-state word at the first read */
	uint32_t present_last;   /* present-state word at the last read */
	uint32_t present_reads;  /* reads taken, 1..sdhci_present_polls */
	int32_t mount_result;    /* ROM mount result, or 1 when not called */
	uint32_t file_bytes;
	uint32_t reserved;
#ifdef AUTO_DIAGNOSTIC
	uint64_t start, pull_time, end;
	struct pin_report {
		uint32_t function, input_enable, direction, pull, before;
		uint32_t first, last, low, first_high, changes;
		uint64_t high_time;
	} pin[2];
#elif defined(AUTO_SECOND_SLOT)
	uint32_t second_first, second_last, second_low;
#endif
};

_Static_assert(offsetof(struct fm_xp5_report, reserved) == 28, "fm_xp5_report prefix");

#ifdef AUTO_DIAGNOSTIC
_Static_assert(sizeof(struct fm_xp5_report) == 152, "pin report layout");
#endif

/* Literal blocks of the two trampolines in sd_autostart_entry.c. */
struct fm_stage_a_literals {
	uint64_t decode_fn;
	uint64_t own_site;
	uint64_t s2_site;
	uint64_t s2_dst;
	uint64_t tail_address;
	uint32_t own_old;
	uint32_t s2_old;
	uint32_t s2_bl;
	uint32_t s2_size;
	uint32_t tail_word;
	uint32_t pad;
};

struct fm_stage_b_literals {
	uint64_t decode_fn;
	uint64_t auto_buffer;
	uint64_t site;
	uint32_t site_old;
	uint32_t auto_max_bytes;
};

_Static_assert(sizeof(struct fm_stage_a_literals) == 64, "Stage A literal layout");
_Static_assert(sizeof(struct fm_stage_b_literals) == 32, "Stage B literal layout");

struct fm_auto_word {
	uint32_t address;
	uint32_t expected_old;
	uint32_t new_word;
};

struct fm_auto_header {
	uint32_t magic;
	uint32_t version;
	uint32_t total_bytes;
	uint32_t payload_crc32;
	uint32_t target_reset_crc;
	uint32_t region_addr;
	uint32_t region_size;
	uint32_t word_count;
};

_Static_assert(sizeof(struct fm_auto_header) == 32, "fm_auto_header layout");
_Static_assert(sizeof(struct fm_auto_word) == 12, "fm_auto_word layout");

const volatile struct fm_xp5_config fm_config __attribute__((section(".fm_config"), used)) = {0};

extern const uint8_t fm_stage1_trampoline_start[];
extern const uint8_t fm_stage1_trampoline_literals[];
extern const uint8_t fm_stage1_trampoline_end[];
extern const uint8_t fm_trampoline_start[];
extern const uint8_t fm_trampoline_literals[];
extern const uint8_t fm_trampoline_end[];

typedef void (*clear_fn)(void);
typedef int (*mount_fn)(void *fs, const char *device, uint32_t immediate);
typedef int (*open_fn)(void *file, const char *name, uint32_t mode);
typedef int (*read_fn)(void *file, void *dest, uint32_t size, uint32_t *actual);
typedef int (*close_fn)(void *file);

#ifndef AUTO_NOR_IMAGE
static const char device_name[] = "SD40_0";
static const char auto_name[] = "FFAUTO.BIN";
static const char update_name[] = "FPUPDATE.DAT";
#endif

static inline void write32(uint64_t addr, uint32_t val)
{
	*(volatile uint32_t *)(uintptr_t)addr = val;
}

static inline uint32_t read32(uint64_t addr)
{
	return *(volatile uint32_t *)(uintptr_t)addr;
}

#ifndef AUTO_SECOND_SLOT
static void zero_bytes(uint64_t addr, uint64_t bytes)
{
	volatile uint8_t *p = (volatile uint8_t *)(uintptr_t)addr;
	for (uint64_t i = 0; i < bytes; ++i)
		p[i] = 0;
}

static inline __attribute__((always_inline)) int slot_one(const volatile struct fm_xp5_config *cfg,
			   volatile struct fm_xp5_report *report)
{
	/* Enable SD0 clocks, deassert reset, and mux SD0/CD pins (exact mask ROM 0xfff07348 + 0xfff06bf8). */
	write32(cfg->sd_clk_reg, (uint32_t)cfg->sd_clk_val);
	write32(cfg->sd_rst_reg, (uint32_t)cfg->sd_rst_val);
	for (uint32_t i = 0; i < SD_MAX_PAD_WRITES; ++i) {
		uint64_t reg = cfg->sd_pad_writes[i].addr;
		if (reg == 0u)
			break;
		write32(reg, (uint32_t)cfg->sd_pad_writes[i].val);
	}
	__asm__ volatile("dsb sy\n\tisb" ::: "memory");

	uint32_t present = 0;
	for (uint32_t polls = 0; polls < (uint32_t)cfg->sdhci_present_polls; ++polls) {
		present = read32(cfg->sdhci_present_state);
		if (polls == 0u)
			report->present_first = present;
		report->present_last = present;
		report->present_reads = polls + 1u;
		if ((present & (uint32_t)cfg->sdhci_card_inserted_mask) != 0u)
			break;
		if (polls >= 1 && (present & 0x00020000u) != 0u)
			break;
		if (polls + 1u == (uint32_t)cfg->sdhci_present_polls)
			break;
		/* A register-only spin: no timer, no memory, bounded by construction. */
		for (uint32_t spin = (uint32_t)cfg->sdhci_present_spin; spin != 0u; --spin)
			__asm__ volatile("nop");
	}
	return (present & (uint32_t)cfg->sdhci_card_inserted_mask) != 0u;
}

#else
static inline __attribute__((always_inline)) void spin(uint32_t count)
{
	for (; count; --count)
		__asm__ volatile("nop");
}

#ifdef AUTO_DIAGNOSTIC
static inline __attribute__((always_inline)) uint64_t ticks(void)
{
	uint64_t value;
	__asm__ volatile("isb; mrs %0, cntpct_el0" : "=r"(value) :: "memory");
	return value;
}

static inline __attribute__((always_inline)) void snapshot(volatile struct pin_report *p,
		uintptr_t port, unsigned function)
{
	p->function = read32(port + function);
	p->input_enable = read32(port + 8);
	p->direction = read32(port + 4);
	p->pull = read32(port + 24);
	p->before = p->low = p->first_high = p->changes = 0;
	p->high_time = 0;
}

static inline __attribute__((always_inline)) void sample(volatile struct pin_report *p,
		unsigned i, unsigned high)
{
	if (!i)
		p->first = high;
	else if (high != p->last)
		++p->changes;
	p->last = high;
	if (!high)
		++p->low;
	else if (!p->first_high) {
		p->high_time = ticks();
		p->first_high = i + 1;
	}
}
#endif

/* Entered by branch before stack setup. V1 may only write MMIO until
 * at least one contact has stayed low for the entire window. */
__attribute__((section(".text.fm_probe"), noreturn))
void fm_probe_slots(const volatile struct fm_xp5_config *cfg)
{
	const uintptr_t one = AUTO_SLOT_ONE, two = AUTO_SLOT_TWO;
	volatile struct fm_xp5_report *out = (volatile struct fm_xp5_report *)(uintptr_t)cfg->report;
#ifdef AUTO_DIAGNOSTIC
	out->start = ticks();
	snapshot(&out->pin[0], one, 16);
	snapshot(&out->pin[1], two, 12);
#endif
	/* Reset table 0xf628: function, input enable, latch low, direction in. */
	write32(one + 16, 0x03000100);
	write32(one + 8, 0x10001000);
	write32(one, 0x10000000);
	write32(one + 4, 0x10000000);
	write32(two + 12, 0x00c00080);
	write32(two + 8, 0x00080008);
	write32(two, 0x00080000);
	write32(two + 4, 0x00080000);
#ifdef AUTO_DIAGNOSTIC
	__asm__ volatile("dsb sy" ::: "memory");
#pragma clang loop unroll(disable)
	for (unsigned i = 0; i < 8; ++i) {
		spin(SECOND_SPIN);
		out->pin[0].before |= ((read32(one + 20) >> 12) & 1) << i;
		out->pin[1].before |= ((read32(two + 20) >> 3) & 1) << i;
	}
#endif
	write32(one + 24, read32(one + 24) | 0x03000000);
	write32(two + 24, read32(two + 24) | 0xc0);
	__asm__ volatile("dsb sy" ::: "memory");
#ifdef AUTO_DIAGNOSTIC
	out->pull_time = ticks();
#else
	unsigned first1 = 0, first2 = 0, last1 = 0, last2 = 0, low2 = 0, seen = 0;
#endif
#pragma clang loop unroll(disable)
	for (unsigned i = 0; i < SECOND_POLLS; ++i) {
		spin(SECOND_SPIN);
		unsigned a = (read32(one + 20) >> 12) & 1;
		unsigned b = (read32(two + 20) >> 3) & 1;
#ifdef AUTO_DIAGNOSTIC
		sample(&out->pin[0], i, a);
		sample(&out->pin[1], i, b);
#else
		seen |= a | (b << 1);
		if (seen == 3) {
			__asm__ volatile("b fm_stock" ::: "memory");
			__builtin_unreachable();
		}
		if (!i) {
			first1 = a;
			first2 = b;
		}
		last1 = a;
		last2 = b;
		low2 += !b;
#endif
	}
#ifdef AUTO_DIAGNOSTIC
	out->end = ticks();
	out->present_first = out->pin[0].first;
	out->present_last = out->pin[0].last;
#else
	out->present_first = first1;
	out->present_last = last1;
	out->second_first = first2;
	out->second_last = last2;
	out->second_low = low2;
#endif
	out->present_reads = SECOND_POLLS;
	__asm__ volatile("b fm_copy" ::: "memory");
	__builtin_unreachable();
}
#endif

#ifdef AUTO_DIAGNOSTIC
static void blink(unsigned slots)
{
	/* Same active-high P8.2 / P6.2 setup as sdb2_lamp.c. */
	write32(AUTO_LAMP_CLOCK, read32(AUTO_LAMP_CLOCK) | 0x20000);
	write32(AUTO_LAMP_RESET, read32(AUTO_LAMP_RESET) | 0x10000);
	for (unsigned port = 6; port <= 8; port += 2) {
		uintptr_t base = AUTO_GPIO_BASE + port * 64;
		write32(AUTO_GPIO_ENABLE, 0x10001u << port);
		write32(base, 0x40000);
		write32(base + 12, 0x300000);
		write32(base + 8, 0x40000);
		write32(base + 4, 0x40004);
	}
	uintptr_t lamp = slots ? AUTO_LAMP_GREEN : AUTO_LAMP_RED;
	for (unsigned n = slots ? slots : 1; n; --n) {
		write32(lamp, 0x40004);
		spin(16000000);
		write32(lamp, 0x40000);
		spin(16000000);
	}
}
#else
static void crc_table_init(uint32_t *table)
{
	for (uint32_t index = 0; index < 256; ++index) {
		uint32_t value = index;
		for (uint32_t bit = 0; bit < 8; ++bit)
			value = (value >> 1) ^ ((value & 1u) ? CRC_POLY : 0u);
		table[index] = value;
	}
}

static uint32_t crc32_mem(uint64_t addr, uint64_t length, const uint32_t *table)
{
	const volatile uint8_t *byte = (const volatile uint8_t *)(uintptr_t)addr;
	uint32_t crc = 0xffffffffu;
	while (length--)
		crc = table[(crc ^ *byte++) & 0xffu] ^ (crc >> 8);
	return ~crc;
}

static uint32_t encode_bl(uint64_t site, uint64_t target)
{
	int64_t delta = (int64_t)(target - site);
	return 0x94000000u | ((uint32_t)(delta >> 2) & 0x03ffffffu);
}

static int inside(const volatile struct fm_xp5_config *cfg, uint64_t address, uint64_t bytes)
{
	return (address & 3u) == 0u && address >= cfg->patch_min && address <= cfg->patch_max
	       && bytes <= cfg->patch_max - address;
}

static int autostart(const volatile struct fm_xp5_config *cfg, volatile struct fm_xp5_report *report)
{
#ifndef AUTO_NOR_IMAGE
	uint64_t fs_addr = cfg->workspace;
	uint64_t file_addr = fs_addr + ROM_FS_BYTES + 8u;
#endif
	uint32_t *table = (uint32_t *)(uintptr_t)cfg->crc_table;
#ifndef AUTO_NOR_IMAGE
	uint32_t actual = 0;
#endif

#ifndef AUTO_SECOND_SLOT
	if (!slot_one(cfg, report))
		return -1;
#endif

#ifdef AUTO_NOR_IMAGE
	uint64_t file_size = read32(AUTO_NOR_IMAGE + 8u); /* fm_auto_header.total_bytes */
	report->file_bytes = (uint32_t)file_size;
	if (file_size < sizeof(struct fm_auto_header) || file_size > cfg->auto_max_bytes || (file_size & 3u) != 0u)
		return -4;
	/* Checked in flash first: a damaged image leaves SRAM (stage one's own copy) untouched. */
	crc_table_init(table);
	if (read32(AUTO_NOR_IMAGE) != AUTO_MAGIC
	    || crc32_mem(AUTO_NOR_IMAGE + 16u, file_size - 16u, table) != read32(AUTO_NOR_IMAGE + 12u))
		return -9;
	for (uint32_t at = 0; at < (uint32_t)file_size; at += 4u)
		write32(cfg->auto_buffer + at, read32(AUTO_NOR_IMAGE + at));
#else
	((clear_fn)(uintptr_t)cfg->rom_clear_workspace)();
	zero_bytes(fs_addr, ROM_FS_BYTES + ROM_FILE_BYTES + 16u);

	/* immediate=1u mounts immediately (mask ROM 0xfff03d58: 0u is a lazy no-op). */
	int mounted = ((mount_fn)(uintptr_t)cfg->rom_mount)((void *)(uintptr_t)fs_addr, device_name, 1u);
	report->mount_result = mounted;
	if (mounted != 0)
		return -2;

	/* A firmware update file means the owner may be starting the updater. */
	if (((open_fn)(uintptr_t)cfg->rom_open)((void *)(uintptr_t)file_addr, update_name, 1u) == 0) {
		((close_fn)(uintptr_t)cfg->rom_close)((void *)(uintptr_t)file_addr);
		return -15;
	}
	zero_bytes(file_addr, ROM_FILE_BYTES + 8u);

	if (cfg->body_update_name[0] != '\0') {
		char body_update[16];
		for (size_t i = 0; i < sizeof(body_update) - 1u; ++i)
			body_update[i] = cfg->body_update_name[i];
		body_update[sizeof(body_update) - 1u] = '\0';
		if (((open_fn)(uintptr_t)cfg->rom_open)((void *)(uintptr_t)file_addr, body_update, 1u) == 0) {
			((close_fn)(uintptr_t)cfg->rom_close)((void *)(uintptr_t)file_addr);
			return -15;
		}
		zero_bytes(file_addr, ROM_FILE_BYTES + 8u);
	}

	if (((open_fn)(uintptr_t)cfg->rom_open)((void *)(uintptr_t)file_addr, auto_name, 1u) != 0)
		return -3;

	uint64_t file_size = *(const volatile uint64_t *)(uintptr_t)(file_addr + ROM_FILE_SIZE_OFFSET);
	report->file_bytes = (uint32_t)file_size;
	int status = 0;
	if (file_size < sizeof(struct fm_auto_header) || file_size > cfg->auto_max_bytes || (file_size & 3u) != 0u) {
		status = -4;
	} else {
		if (((read_fn)(uintptr_t)cfg->rom_read)((void *)(uintptr_t)file_addr,
							(void *)(uintptr_t)cfg->auto_buffer,
							(uint32_t)file_size, &actual) != 0
		    || actual != (uint32_t)file_size) {
			status = -5;
		}
	}
	((close_fn)(uintptr_t)cfg->rom_close)((void *)(uintptr_t)file_addr);
	if (status != 0)
		return status;
#endif

	const volatile struct fm_auto_header *hdr =
		(const volatile struct fm_auto_header *)(uintptr_t)cfg->auto_buffer;
	uint32_t magic = hdr->magic;
	uint32_t version = hdr->version;
	uint32_t total_bytes = hdr->total_bytes;
	uint32_t payload_crc = hdr->payload_crc32;
	uint32_t target_reset_crc = hdr->target_reset_crc;
	uint32_t region_addr = hdr->region_addr;
	uint32_t region_size = hdr->region_size;
	uint32_t word_count = hdr->word_count;

	if (magic != AUTO_MAGIC || version != AUTO_VERSION || total_bytes != (uint32_t)file_size)
		return -6;
	if (word_count > AUTO_MAX_WORDS || (region_size & 3u) != 0u || region_addr == 0u)
		return -7;
	uint64_t expected_total = (uint64_t)sizeof(struct fm_auto_header)
				  + (uint64_t)word_count * (uint64_t)sizeof(struct fm_auto_word)
				  + (uint64_t)region_size;
	if (expected_total != (uint64_t)total_bytes)
		return -8;

	crc_table_init(table);
	if (crc32_mem(cfg->auto_buffer + 16u, (uint64_t)total_bytes - 16u, table) != payload_crc)
		return -9;

	/* Stage B writes only where the payload says; refuse anything outside the range. */
	if (cfg->region_max != 0u) {
		if ((region_addr & 3u) != 0u || region_addr < cfg->region_min || region_addr > cfg->region_max
		    || region_size > cfg->region_max - region_addr)
			return -16;
	} else if (!inside(cfg, region_addr, region_size)) {
		return -16;
	}
	const volatile struct fm_auto_word *words =
		(const volatile struct fm_auto_word *)(uintptr_t)(cfg->auto_buffer + sizeof(struct fm_auto_header));
	for (uint32_t index = 0; index < word_count; ++index) {
		uint64_t address = words[index].address;
		if (!inside(cfg, address, 4u))
			return -16;
		if (address + 4u > region_addr && address < (uint64_t)region_addr + region_size)
			return -16;
	}

	/* Verify the stock reset stage currently in DRAM 0 before patching a single word. */
	if (target_reset_crc != (uint32_t)cfg->reset_crc32)
		return -10;
	if (crc32_mem(cfg->reset_ram_address, cfg->reset_size, table) != (uint32_t)cfg->reset_crc32)
		return -11;
	if (read32(cfg->section4_call_site) != (uint32_t)cfg->section4_call_old)
		return -12;

	/*
	 * Direct mode (stage2_call_site 0; GFX100RF): the reset stage itself decodes the section the
	 * payload patches, so the payload trampoline (Stage B) goes straight into the reset stage's
	 * NOP padding in place of the section decode call: it calls the stock decode, puts the stock
	 * call word back, checks the payload again and installs it. No Stage A.
	 */
	if (cfg->stage2_call_site == 0u) {
		size_t direct_size = (size_t)(fm_trampoline_end - fm_trampoline_start);
		size_t direct_literals = (size_t)(fm_trampoline_literals - fm_trampoline_start);
		if (direct_size == 0u || (direct_size & 7u) != 0u || direct_size > cfg->trampoline_max_bytes)
			return -13;
		for (size_t off = 0; off < direct_size; off += 4u) {
			if (read32(cfg->trampoline_address + off) != A64_NOP)
				return -14;
		}
		volatile uint32_t *to = (volatile uint32_t *)(uintptr_t)cfg->trampoline_address;
		const uint32_t *from = (const uint32_t *)(const void *)fm_trampoline_start;
		for (size_t off = 0; off < direct_size; off += 4u)
			to[off / 4u] = from[off / 4u];
		volatile struct fm_stage_b_literals *d =
			(volatile struct fm_stage_b_literals *)(uintptr_t)(cfg->trampoline_address + direct_literals);
		d->decode_fn = cfg->section4_decode_fn;
		d->auto_buffer = cfg->auto_buffer;
		d->site = cfg->section4_call_site;
		d->site_old = (uint32_t)cfg->section4_call_old;
		d->auto_max_bytes = (uint32_t)cfg->auto_max_bytes;
		write32(cfg->section4_call_site, encode_bl(cfg->section4_call_site, cfg->trampoline_address));
		__asm__ volatile("dsb sy\n\tic iallu\n\tdsb sy\n\tisb" ::: "memory");
		return 0;
	}

#ifdef AUTO_SECOND_SLOT
	return -13; /* Direct only; omit Stage A to leave room for the XIP probe. */
#else
	size_t stage_a_size = (size_t)(fm_stage1_trampoline_end - fm_stage1_trampoline_start);
	size_t stage_a_literals = (size_t)(fm_stage1_trampoline_literals - fm_stage1_trampoline_start);
	size_t stage_b_size = (size_t)(fm_trampoline_end - fm_trampoline_start);
	size_t stage_b_literals = (size_t)(fm_trampoline_literals - fm_trampoline_start);
	size_t cave = stage_a_size + stage_b_size;
	if (cfg->stage2_call_site == 0u || stage_a_size == 0u || stage_b_size == 0u
	    || ((stage_a_size | stage_b_size) & 7u) != 0u || cave > cfg->trampoline_max_bytes
	    || stage_b_size > cfg->stage2_trampoline_max)
		return -13;

	/* Require untouched stock NOP padding for both stages. */
	for (size_t off = 0; off < cave; off += 4u) {
		if (read32(cfg->trampoline_address + off) != A64_NOP)
			return -14;
	}

	volatile uint32_t *dst = (volatile uint32_t *)(uintptr_t)cfg->trampoline_address;
	const uint32_t *stage_a = (const uint32_t *)(const void *)fm_stage1_trampoline_start;
	for (size_t off = 0; off < stage_a_size; off += 4u)
		dst[off / 4u] = stage_a[off / 4u];

	volatile struct fm_stage_a_literals *a =
		(volatile struct fm_stage_a_literals *)(uintptr_t)(cfg->trampoline_address + stage_a_literals);
	a->decode_fn = cfg->section4_decode_fn;
	a->own_site = cfg->section4_call_site;
	a->s2_site = cfg->stage2_call_site;
	a->s2_dst = cfg->stage2_trampoline_address;
	a->tail_address = cfg->stage2_tail_address;
	a->own_old = (uint32_t)cfg->section4_call_old;
	a->s2_old = (uint32_t)cfg->stage2_call_old;
	a->s2_bl = encode_bl(cfg->stage2_call_site, cfg->stage2_trampoline_address);
	a->s2_size = (uint32_t)stage_b_size;
	a->tail_word = (uint32_t)cfg->stage2_tail_word;
	a->pad = 0u;

	/* Stage A copies Stage B from immediately after itself. */
	uint64_t stage_b_at = cfg->trampoline_address + stage_a_size;
	volatile uint32_t *dst_b = (volatile uint32_t *)(uintptr_t)stage_b_at;
	const uint32_t *stage_b = (const uint32_t *)(const void *)fm_trampoline_start;
	for (size_t off = 0; off < stage_b_size; off += 4u)
		dst_b[off / 4u] = stage_b[off / 4u];

	volatile struct fm_stage_b_literals *b =
		(volatile struct fm_stage_b_literals *)(uintptr_t)(stage_b_at + stage_b_literals);
	b->decode_fn = cfg->stage2_decode_fn;
	b->auto_buffer = cfg->auto_buffer;
	b->site = cfg->stage2_call_site;
	b->site_old = (uint32_t)cfg->stage2_call_old;
	b->auto_max_bytes = (uint32_t)cfg->auto_max_bytes;

	write32(cfg->section4_call_site, encode_bl(cfg->section4_call_site, cfg->trampoline_address));
	__asm__ volatile("dsb sy\n\tic iallu\n\tdsb sy\n\tisb" ::: "memory");
	return 0;
#endif
}
#endif

int fm_autostart_main(void)
{
	const volatile struct fm_xp5_config *cfg = &fm_config;
	volatile struct fm_xp5_report *report = (volatile struct fm_xp5_report *)(uintptr_t)cfg->report;

#ifdef AUTO_SECOND_SLOT
	report->file_bytes = 0;
	report->reserved = 0;
#else
	zero_bytes(cfg->report, sizeof(struct fm_xp5_report));
#endif
	report->mount_result = 1;
#ifdef AUTO_DIAGNOSTIC
	blink((report->pin[0].low == SECOND_POLLS) | ((report->pin[1].low == SECOND_POLLS) << 1));
	int status = -1;
#else
	int status = autostart(cfg, report);
#endif
	report->status = status;
	report->magic = REPORT_MAGIC;
	return status;
}
