/* X-T4 2.12 mechanism (static analysis and the emulator, as the X100F's, ../../xpp/user-comment): the
 * Exif IFD is written by exif_ifd_write 0x0116887c(src, position, mode). It selects the Exif IFD table through
 * 0x01179190 (kind 1: table 0x015710e8, 48 rows of 32 bytes) and writes through
 * 0x01179898(kind, src, dst, ...). The UserComment row, index 23 at 0x015713c8, is
 * {0x00039286, 0x01000007, 0, 256, 0, 3, 0, 0x198}: tag 0x9286, type 7 UNDEFINED, count 256, no
 * callback, value offset 0x198 from `src` (X-T3 0x013d4560 and the X100F, which has 0x184, carry the same
 * row layout). Rows without a callback take their bytes from `src` plus that offset. In the emulator one
 * photo called 0x0116887c with src 0x033a9574 (the same address on two consecutive photos); stock blanks
 * src + 0x198 on every shot (two words of 0, then 62 words of 0x20202020, through the word fill 0x01281a18)
 * about 97,000 instructions before 0x0116887c runs, so the comment is filled at that function's entry.
 * Without a comment it writes nothing (stock's own bytes stay). Only the JPEG header bytes being built change.
 *
 * X-S10 3.11: exif_ifd_write is 0x01195a50 and row 23 of the table 0x01599808 is the X-T4's
 * (tests/test_xs10_exif_facts.py reads both from the image). */
#include <stdint.h>
#include "x70mod.h"
#include "fm_source_comment.h"

enum { FM_USER_COMMENT_OFFSET = 0x198 };

/* exif_ifd_write(src, position[, mode]): fill the row's source bytes, then stock runs. */
void FM_UserComment_beforeWrite(unsigned int source, unsigned int position, unsigned int mode, unsigned int unused)
{
    (void)position; (void)mode; (void)unused;
    FM_UserComment_fill((void *)(uintptr_t)source, FM_USER_COMMENT_OFFSET);
}
FM_HOOK_ENTRY_ARGS_OBSERVER(exif_ifd_write, FM_UserComment_beforeWrite, FM_STOCK_WORD(exif_ifd_write));
