/*
 * Flash-loader interpreter. Flash access is read-only: the aperture is only
 * read, the controller command register is never touched, every loop has a
 * fixed bound, and every patched word is checked against its expected old
 * value.
 */
#include "ffl_core.h"

void ffl_crc32_table(u32 table[256])
{
	for (u32 i = 0; i < 256; i++) {
		u32 c = i;
		for (u32 k = 0; k < 8; k++)
			c = (c & 1u) ? 0xedb88320u ^ (c >> 1) : c >> 1;
		table[i] = c;
	}
}

static u32 crc_fold_word(const u32 table[256], u32 c, u32 word)
{
	for (u32 k = 0; k < 4; k++) {
		c = table[(c ^ word) & 0xffu] ^ (c >> 8);
		word >>= 8;
	}
	return c;
}

u32 ffl_crc32_flash(const u32 table[256], u32 address, u32 bytes, u32 crc_in)
{
	u32 c = ~crc_in;
	for (u32 i = 0; i < bytes / 4; i++)
		c = crc_fold_word(table, c, ffl_hw_read32(address + 4 * i));
	return ~c;
}

static int prefix_matches(const struct ffl_flash_params *p)
{
	for (u32 i = 0; i < 4; i++)
		if (ffl_hw_read32(p->window + 4 * i) != p->prefix[i])
			return 0;
	return 1;
}

static int params_valid(const struct ffl_flash_params *p)
{
	return p->window_size >= 16 && (p->window & 3) == 0 && p->sample_count >= 2 && p->sample_count <= 32
	    && p->sample_shift < 32;
}

static int extent_in_window(const struct ffl_flash_params *p, u32 offset, u32 length)
{
	return length != 0 && offset <= p->window_size && length <= p->window_size - offset;
}

/* What a sample is judged by: the training prefix, or one identity extent's CRC32. */
struct sample_check { const u32 *table; const struct ffl_identity *entry; };

static int sample_matches(const struct ffl_flash_params *p, const struct sample_check *check)
{
	const struct ffl_identity *e = check->entry;
	if (!e)
		return prefix_matches(p);
	return ffl_crc32_flash(check->table, p->window + e->flash_off, e->length, 0) == e->crc32;
}

/*
 * The boot ROM's sample scan, exactly: it stops at the second good sample,
 * and otherwise its result is the last sample's check. The ROM's
 * clock-sampling fallback is not reproduced: a failed scan refuses.
 */
static int sample_scan(const struct ffl_flash_params *p, const struct sample_check *check)
{
	u32 good = 0;
	int matched = 0;
	ffl_hw_write32(p->clock_reg, p->scan_clock);
	ffl_hw_write32(p->mode_reg, p->scan_mode);
	for (u32 s = 0; s < p->sample_count; s++) {
		ffl_hw_write32(p->sample_reg, p->sample_base | (s << p->sample_shift));
		matched = sample_matches(p, check);
		if (matched && ++good == 2)
			break;
	}
	if (!matched)
		return FFL_E_FLASH_SAMPLE;
	ffl_hw_write32(p->clock_reg, p->final_clock);
	ffl_hw_write32(p->mode_reg, p->final_mode);
	return sample_matches(p, check) ? FFL_OK : FFL_E_FLASH_SAMPLE;
}

int ffl_flash_initialize(const struct ffl_flash_params *p)
{
	if (!params_valid(p))
		return FFL_E_FLASH_SAMPLE;
	u32 c = ffl_hw_read32(p->control_reg);
	c = (c & ~p->control_clear) + p->control_add;
	c = ((c | p->control_set) & ~p->control_clear2) | p->control_set_final;
	ffl_hw_write32(p->control_reg, c);
	ffl_hw_write32(p->pad_reg, p->pad_value);
	const struct sample_check prefix = {0, 0};
	return sample_scan(p, &prefix);
}

int ffl_flash_calibrate_identity(const struct ffl_flash_params *p, const u32 table[256],
                                 const struct ffl_identity *e)
{
	if (!params_valid(p) || (e->flash_off & 3) || (e->length & 3) || e->length > FFL_MAX_IDENTITY_BYTES
	    || !extent_in_window(p, e->flash_off, e->length))
		return FFL_E_FLASH_SAMPLE;
	const struct sample_check identity = {table, e};
	return sample_scan(p, &identity);
}

int ffl_flash_identity(const struct ffl_flash_params *p, const u32 table[256],
                       const struct ffl_identity *e, u32 count, u32 *failed_id)
{
	if (count > FFL_MAX_IDENTITY) {
		*failed_id = 0;
		return FFL_E_IDENTITY;
	}
	for (u32 i = 0; i < count; i++) {
		*failed_id = e[i].id;
		if ((e[i].flash_off & 3) || (e[i].length & 3) || e[i].length > FFL_MAX_IDENTITY_BYTES
		    || !extent_in_window(p, e[i].flash_off, e[i].length))
			return FFL_E_IDENTITY;
		if (ffl_crc32_flash(table, p->window + e[i].flash_off, e[i].length, 0) != e[i].crc32)
			return FFL_E_IDENTITY;
	}
	*failed_id = 0;
	return FFL_OK;
}

int ffl_loader_copy(const struct ffl_header *h, const u32 table[256])
{
	const struct ffl_flash_params *p = &h->flash;
	u32 size = h->loader_size;
	if (size == 0 || (size & 31) || (h->loader_dest & 31) || (h->loader_flash_off & 31)
	    || !extent_in_window(p, h->loader_flash_off, size))
		return FFL_E_WINDOW;
	u32 c = ~0u;
	for (u32 i = 0; i < size; i += 32) {
		ffl_hw_copy_words(h->loader_dest + i, p->window + h->loader_flash_off + i, 32);
		/* The CRC reads the copied RAM, so each flash word is read exactly once. */
		for (u32 w = 0; w < 8; w++)
			c = crc_fold_word(table, c, ffl_hw_read32(h->loader_dest + i + 4 * w));
	}
	return ~c == h->loader_crc32 ? FFL_OK : FFL_E_LOADER_CRC;
}

struct ffl_patch_result ffl_apply_words(const struct ffl_word_patch *patches, u32 count)
{
	struct ffl_patch_result r = {0, 0, 0, 0};
	for (u32 i = 0; i < count; i++) {
		u32 address = patches[i].address;
		int bad = (address & 3) != 0;
		if (!bad) {
			u32 old = ffl_hw_read32(address);
			if (old == patches[i].expected) {
				ffl_hw_write32(address, patches[i].replacement);
				ffl_hw_clean_word(address);
				r.applied++;
				continue;
			}
			if (old == patches[i].replacement) {
				r.already++;
				continue;
			}
		}
		if (r.mismatch++ == 0)
			r.first_bad_index = i;
	}
	return r;
}

static int in_window(const struct ffl_window *w, u32 count, u32 kind_mask, u32 low, u32 length)
{
	for (u32 i = 0; i < count; i++)
		if (((kind_mask >> w[i].kind) & 1u) && low >= w[i].low && low <= w[i].high && length <= w[i].high - low)
			return 1;
	return 0;
}

static int overlaps(u32 a, u32 alength, u32 b, u32 blength)
{
	return a < b + blength && b < a + alength;
}

int ffl_install_regions(const struct ffl_header *h)
{
	const struct ffl_window *w = ffl_header_windows(h);
	const struct ffl_copy *c = ffl_header_copies(h);
	const struct ffl_zero *z = ffl_header_zeros(h);
	/* Regions only: loader RAM (kind 0) is never a mod destination. */
	const u32 regions = (1u << FFL_WINDOW_DATA_REGION) | (1u << FFL_WINDOW_CODE_REGION);

	for (u32 i = 0; i < h->copy_count; i++) {
		if (!c[i].length || (c[i].dest & 31) || (c[i].src_file_offset & 31) || (c[i].length & 31)
		    || c[i].src_file_offset > h->file_size || c[i].length > h->file_size - c[i].src_file_offset
		    || !in_window(w, h->window_count, regions, c[i].dest, c[i].length)
		    || overlaps(c[i].dest, c[i].length, h->run_address, FFL_STAGE_WINDOW)
		    || overlaps(c[i].dest, c[i].length, h->payload_base, h->file_size))
			return FFL_E_WINDOW;
	}
	for (u32 i = 0; i < h->zero_count; i++) {
		if (!z[i].length || (z[i].dest & 31) || (z[i].length & 31)
		    || !in_window(w, h->window_count, regions, z[i].dest, z[i].length)
		    || overlaps(z[i].dest, z[i].length, h->run_address, FFL_STAGE_WINDOW)
		    || overlaps(z[i].dest, z[i].length, h->payload_base, h->file_size))
			return FFL_E_WINDOW;
	}
	for (u32 i = 0; i < h->copy_count; i++)
		ffl_hw_copy_words(c[i].dest, h->payload_base + c[i].src_file_offset, c[i].length);
	for (u32 i = 0; i < h->zero_count; i++)
		ffl_hw_zero_words(z[i].dest, z[i].length);
	return FFL_OK;
}

static int table_ok(const struct ffl_header *h, u32 off, u32 count, u32 size, u32 limit)
{
	if (count > limit)
		return 0;
	if (count == 0)
		return 1;
	return (off & 3) == 0 && off >= sizeof(struct ffl_header) && off <= h->reloc_size
	    && count * size <= h->reloc_size - off;
}

int ffl_check_header(const struct ffl_header *h)
{
	if (h->magic != FFL_HEADER_MAGIC || h->version != FFL_HEADER_VERSION)
		return FFL_E_STATE;
	if (h->reloc_size == 0 || h->reloc_size > FFL_MAX_RELOC_SIZE || (h->reloc_size & 31)
	    || h->reloc_size < sizeof(struct ffl_header))
		return FFL_E_STATE;
	if (!table_ok(h, h->identity_off, h->identity_count, sizeof(struct ffl_identity), FFL_MAX_IDENTITY)
	    || !table_ok(h, h->loader_patch_off, h->loader_patch_count, sizeof(struct ffl_word_patch), FFL_MAX_LOADER_PATCHES)
	    || !table_ok(h, h->window_off, h->window_count, sizeof(struct ffl_window), FFL_MAX_WINDOWS)
	    || !table_ok(h, h->copy_off, h->copy_count, sizeof(struct ffl_copy), FFL_MAX_RECORDS)
	    || !table_ok(h, h->zero_off, h->zero_count, sizeof(struct ffl_zero), FFL_MAX_RECORDS))
		return FFL_E_STATE;
	for (u32 i = 0; i < h->window_count; i++)
		if (ffl_header_windows(h)[i].kind > FFL_WINDOW_CODE_REGION || ffl_header_windows(h)[i].low > ffl_header_windows(h)[i].high)
			return FFL_E_STATE;
	return FFL_OK;
}

static const void *table_at(const struct ffl_header *h, u32 off)
{
	const u8 *base = (const u8 *)h;
	__asm__("" : "+r"(base)); /* the tables follow the header in the relocated image */
	return base + off;
}

const struct ffl_identity *ffl_header_identity(const struct ffl_header *h) { return table_at(h, h->identity_off); }
const struct ffl_word_patch *ffl_header_loader_patches(const struct ffl_header *h) { return table_at(h, h->loader_patch_off); }
const struct ffl_window *ffl_header_windows(const struct ffl_header *h) { return table_at(h, h->window_off); }
const struct ffl_copy *ffl_header_copies(const struct ffl_header *h) { return table_at(h, h->copy_off); }
const struct ffl_zero *ffl_header_zeros(const struct ffl_header *h) { return table_at(h, h->zero_off); }
