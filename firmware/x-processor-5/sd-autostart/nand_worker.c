/*
 * X-M5 1.30 guarded Serial-NAND service-mode callback (arena 0x00200000).
 *
 * Uses stock W35N01JW flash driver entry points:
 *   flash_read  = 0x0149426c (dst_ram, src_flash_va, size, flags=0)
 *   flash_write = 0x0149381c (dst_flash_va, src_ram, size, flags=0)
 *   flash_erase = 0x0149429c (dst_flash_va, size, flags=0)
 *
 * Safety invariants enforced inside the callback binary itself:
 *   - Writes are ONLY permitted at 0xf7fc0000 (scratch unit) or 0xf0040000 (Unit 1).
 *     Unit 0 (0xf0000000..0xf003ffff) and all other blocks are hard-refused.
 *   - Direct erase is ONLY permitted at 0xf7fc0000 (scratch unit).
 *   - Every write verifies expected_write_crc32 (RAM src), reads live flash and
 *     verifies expected_before_crc32, runs stock flash_write, and reads back +
 *     byte-compares all 262,144 bytes before returning STATUS_OK.
 */
#include <stdint.h>

#define ABI_VERSION 1u
#define FLASH_BASE  0xf0000000ull
#define FLASH_END   0xf8000000ull
#define UNIT_SIZE   0x40000u

#define ALLOWED_SCRATCH_VA 0xf7fc0000ull
#define ALLOWED_UNIT1_VA   0xf0040000ull

#define OP_READ          1u
#define OP_WRITE_UNIT    2u
#define OP_ERASE_SCRATCH 3u

#define STATUS_OK                  0u
#define STATUS_BAD_REQUEST         1u
#define STATUS_WRITE_CRC_MISMATCH  2u
#define STATUS_BEFORE_READ_FAILED  3u
#define STATUS_BEFORE_CRC_MISMATCH 4u
#define STATUS_WRITE_FAILED        5u
#define STATUS_AFTER_READ_FAILED   6u
#define STATUS_VERIFY_MISMATCH     7u
#define STATUS_ADDRESS_REFUSED     8u

#define STOCK_FLASH_READ  0x0149426cull
#define STOCK_FLASH_WRITE 0x0149381cull
#define STOCK_FLASH_ERASE 0x0149429cull

#define REQ_ADDR 0x00201000ull
#define RES_ADDR 0x00201100ull

struct nand_request {
	uint64_t abi;
	uint64_t op;
	uint64_t flash_va;
	uint64_t size;
	uint64_t src_ram;
	uint64_t verify_ram;
	uint64_t expected_before_crc32;
	uint64_t expected_write_crc32;
};

struct nand_result {
	uint64_t abi;
	uint64_t status;
	uint64_t calls;
	uint64_t op;
	uint64_t flash_va;
	int64_t  stock_status;
	int64_t  verify_read_status;
	uint64_t before_crc32;
	uint64_t write_crc32;
	uint64_t after_crc32;
	uint64_t mismatch_offset;
};

typedef int (*flash_read_fn)(void *dst_ram, uint64_t src_flash_va, uint32_t size, uint32_t flags);
typedef int (*flash_write_fn)(uint64_t dst_flash_va, const void *src_ram, uint32_t size, uint32_t flags);
typedef int (*flash_erase_fn)(uint64_t dst_flash_va, uint32_t size, uint32_t flags);

static uint32_t crc32_mem(uint64_t addr, uint32_t len)
{
	uint32_t table[256];
	for (uint32_t i = 0; i < 256u; ++i) {
		uint32_t v = i;
		for (uint32_t b = 0; b < 8u; ++b)
			v = (v >> 1) ^ ((v & 1u) ? 0xedb88320u : 0u);
		table[i] = v;
	}
	const volatile uint8_t *p = (const volatile uint8_t *)(uintptr_t)addr;
	uint32_t crc = 0xffffffffu;
	for (uint32_t i = 0; i < len; ++i)
		crc = table[(crc ^ p[i]) & 0xffu] ^ (crc >> 8);
	return ~crc;
}

static int valid_ram_buf(uint64_t addr)
{
	return addr >= 0x00600000ull && addr <= 0x30000000ull && (addr & 0x3full) == 0u;
}

int __attribute__((section(".text.entry"), used)) nand_worker_entry(void)
{
	const volatile struct nand_request *req = (const volatile struct nand_request *)(uintptr_t)REQ_ADDR;
	volatile struct nand_result *res = (volatile struct nand_result *)(uintptr_t)RES_ADDR;

	flash_read_fn  f_read  = (flash_read_fn)(uintptr_t)STOCK_FLASH_READ;
	flash_write_fn f_write = (flash_write_fn)(uintptr_t)STOCK_FLASH_WRITE;
	flash_erase_fn f_erase = (flash_erase_fn)(uintptr_t)STOCK_FLASH_ERASE;

	uint64_t abi = req->abi;
	uint64_t op = req->op;
	uint64_t flash_va = req->flash_va;
	uint64_t size = req->size;
	uint64_t src_ram = req->src_ram;
	uint64_t verify_ram = req->verify_ram;

	res->abi = ABI_VERSION;
	res->op = op;
	res->flash_va = flash_va;
	res->stock_status = 0;
	res->verify_read_status = 0;
	res->before_crc32 = 0;
	res->write_crc32 = 0;
	res->after_crc32 = 0;
	res->mismatch_offset = ~0ull;
	res->calls = res->calls + 1u;

	if (abi != ABI_VERSION) {
		res->status = STATUS_BAD_REQUEST;
		return 0;
	}

	if (op == OP_READ) {
		if (flash_va < FLASH_BASE || size == 0u || size > UNIT_SIZE
		    || (flash_va & 0x3full) != 0u || (size & 0x3full) != 0u
		    || flash_va + size > FLASH_END || !valid_ram_buf(verify_ram)) {
			res->status = STATUS_BAD_REQUEST;
			return 0;
		}
		int rc = f_read((void *)(uintptr_t)verify_ram, flash_va, (uint32_t)size, 0u);
		res->stock_status = rc;
		if (rc != 0) {
			res->status = STATUS_AFTER_READ_FAILED;
			return 0;
		}
		res->after_crc32 = crc32_mem(verify_ram, (uint32_t)size);
		res->status = STATUS_OK;
		return 0;
	}

	if (op == OP_WRITE_UNIT) {
		if (flash_va != ALLOWED_SCRATCH_VA && flash_va != ALLOWED_UNIT1_VA) {
			res->status = STATUS_ADDRESS_REFUSED;
			return 0;
		}
		if (size != UNIT_SIZE || !valid_ram_buf(src_ram) || !valid_ram_buf(verify_ram)
		    || src_ram == verify_ram) {
			res->status = STATUS_BAD_REQUEST;
			return 0;
		}
		uint32_t w_crc = crc32_mem(src_ram, UNIT_SIZE);
		res->write_crc32 = w_crc;
		if (w_crc != (uint32_t)req->expected_write_crc32) {
			res->status = STATUS_WRITE_CRC_MISMATCH;
			return 0;
		}
		int r1 = f_read((void *)(uintptr_t)verify_ram, flash_va, UNIT_SIZE, 0u);
		res->verify_read_status = r1;
		if (r1 != 0) {
			res->status = STATUS_BEFORE_READ_FAILED;
			return 0;
		}
		uint32_t b_crc = crc32_mem(verify_ram, UNIT_SIZE);
		res->before_crc32 = b_crc;
		if (b_crc != (uint32_t)req->expected_before_crc32) {
			res->status = STATUS_BEFORE_CRC_MISMATCH;
			return 0;
		}
		int wrc = f_write(flash_va, (const void *)(uintptr_t)src_ram, UNIT_SIZE, 0u);
		res->stock_status = wrc;
		if (wrc != 0) {
			res->status = STATUS_WRITE_FAILED;
			return 0;
		}
		int r2 = f_read((void *)(uintptr_t)verify_ram, flash_va, UNIT_SIZE, 0u);
		res->verify_read_status = r2;
		if (r2 != 0) {
			res->status = STATUS_AFTER_READ_FAILED;
			return 0;
		}
		res->after_crc32 = crc32_mem(verify_ram, UNIT_SIZE);
		const volatile uint8_t *a = (const volatile uint8_t *)(uintptr_t)src_ram;
		const volatile uint8_t *b = (const volatile uint8_t *)(uintptr_t)verify_ram;
		for (uint32_t i = 0; i < UNIT_SIZE; ++i) {
			if (a[i] != b[i]) {
				res->mismatch_offset = i;
				res->status = STATUS_VERIFY_MISMATCH;
				return 0;
			}
		}
		res->status = STATUS_OK;
		return 0;
	}

	if (op == OP_ERASE_SCRATCH) {
		if (flash_va != ALLOWED_SCRATCH_VA) {
			res->status = STATUS_ADDRESS_REFUSED;
			return 0;
		}
		if (size != UNIT_SIZE || !valid_ram_buf(verify_ram)) {
			res->status = STATUS_BAD_REQUEST;
			return 0;
		}
		int erc = f_erase(flash_va, UNIT_SIZE, 0u);
		res->stock_status = erc;
		if (erc != 0) {
			res->status = STATUS_WRITE_FAILED;
			return 0;
		}
		int r2 = f_read((void *)(uintptr_t)verify_ram, flash_va, UNIT_SIZE, 0u);
		res->verify_read_status = r2;
		if (r2 != 0) {
			res->status = STATUS_AFTER_READ_FAILED;
			return 0;
		}
		res->after_crc32 = crc32_mem(verify_ram, UNIT_SIZE);
		const volatile uint8_t *b = (const volatile uint8_t *)(uintptr_t)verify_ram;
		for (uint32_t i = 0; i < UNIT_SIZE; ++i) {
			if (b[i] != 0xffu) {
				res->mismatch_offset = i;
				res->status = STATUS_VERIFY_MISMATCH;
				return 0;
			}
		}
		res->status = STATUS_OK;
		return 0;
	}

	res->status = STATUS_BAD_REQUEST;
	return 0;
}
