/*
 * Resident hooks of the flash loader: apply the mod word sets at the points
 * where stock units become available. Every word is checked against its
 * expected old value; a mismatch is counted and never forced.
 */
#include "ffl_core.h"

static const struct ffl_word_patch *set_at(const struct ffl_resident_data *r, u32 off)
{
	const u8 *base = (const u8 *)r;
	__asm__("" : "+r"(base));
	return (const struct ffl_word_patch *)(base + off);
}

void ffl_handoff_main(struct ffl_resident_data *r)
{
	u32 core = ffl_hw_core_id() & 3u;
	r->handoff_calls[core]++;
	if (core == 0 && r->handoff_state == 0) {
		r->handoff_state = 1;
		ffl_hw_barrier();
		struct ffl_patch_result p = ffl_apply_words(set_at(r, r->set_handoff_off), r->set_handoff_count);
		r->handoff_applied += p.applied;
		r->handoff_mismatch += p.mismatch;
		if (p.mismatch)
			r->status |= FFL_STATUS_HANDOFF_MISMATCH;
		ffl_hw_code_sync();
		ffl_hw_barrier();
		r->handoff_state = 2;
		ffl_hw_barrier();
	} else if (core != 0) {
		for (u32 i = 0; r->handoff_state != 2; i++) {
			if (i >= r->spin_limit) {
				r->status |= FFL_STATUS_HANDOFF_TIMEOUT;
				break;
			}
			ffl_hw_spin_hint();
		}
		ffl_hw_code_sync();
	} else {
		ffl_hw_code_sync();
	}
	/* Only core 0 writes the mask; handoff_calls[] is the per-core record. */
	if (core == 0) {
		u32 mask = 0;
		for (u32 i = 0; i < 4; i++)
			mask |= r->handoff_calls[i] ? 1u << i : 0;
		r->handoff_core_mask = mask;
	}
}

u32 ffl_unit6_after(struct ffl_resident_data *r, u32 stock_result)
{
	r->unit6_calls++;
	struct ffl_patch_result p = ffl_apply_words(set_at(r, r->set_unit6_off), r->set_unit6_count);
	r->unit6_applied += p.applied;
	r->unit6_mismatch += p.mismatch;
	if (p.mismatch)
		r->status |= FFL_STATUS_UNIT6_MISMATCH;
	if (p.applied)
		ffl_hw_code_sync();
	return stock_result;
}

void ffl_overlay_main(struct ffl_resident_data *r, u32 bytes_loaded)
{
	const struct ffl_word_patch *set = set_at(r, r->set_overlay_off);
	u32 written = 0;
	r->overlay_calls++;
	if (bytes_loaded > r->overlay_high_water)
		r->overlay_high_water = bytes_loaded;
	while (r->overlay_cursor < r->set_overlay_count) {
		u32 address = set[r->overlay_cursor].address;
		if (address < r->overlay_base || address - r->overlay_base > bytes_loaded
		    || bytes_loaded - (address - r->overlay_base) < 4)
			break;
		/* The kernel maps an extent only after the stock callback published it: a store before that faults. */
		if (!ffl_hw_can_write(address))
			break;
		struct ffl_patch_result p = ffl_apply_words(&set[r->overlay_cursor], 1);
		r->overlay_applied += p.applied;
		written += p.applied;
		if (p.mismatch) {
			r->overlay_mismatch += p.mismatch;
			r->status |= FFL_STATUS_OVERLAY_MISMATCH;
		}
		r->overlay_cursor++;
	}
	r->overlay_pending = r->set_overlay_count - r->overlay_cursor;
	if (bytes_loaded >= r->overlay_total) {
		u32 applied = 0, mismatch = 0, pending = 0;
		for (u32 i = 0; i < r->set_overlay_count; i++) {
			if (!ffl_hw_can_write(set[i].address)) {
				/* Not mapped yet: a lazily mapped arena takes the word through a temporary mapping. */
				int w = ffl_hw_write_unmapped(set[i].address, set[i].expected, set[i].replacement);
				if (w == 1)
					applied++;
				else if (w == -1)
					mismatch++;
				else if (w == 0)
					pending++;
				continue;
			}
			struct ffl_patch_result p = ffl_apply_words(&set[i], 1);
			applied += p.applied;
			mismatch += p.mismatch;
		}
		r->overlay_applied += applied;
		written += applied;
		/* The final verify is authoritative: every word is applied, mismatched or pending. */
		r->overlay_mismatch = mismatch;
		r->overlay_pending = pending;
		if (mismatch)
			r->status |= FFL_STATUS_OVERLAY_MISMATCH;
		if (applied || mismatch || pending)
			r->status |= FFL_STATUS_OVERLAY_INCOMPLETE_AT_FINAL;
	}
	if (written)
		ffl_hw_code_sync();
}
