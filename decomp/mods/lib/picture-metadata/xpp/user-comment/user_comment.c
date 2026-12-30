/* X100F 2.12 mechanism (static, the X100F port notes): the Exif IFD table 0xea7738 (kind 1, 45 rows of
 * 32 bytes; table getter 0xc2d96c, count 0xc2da20) already carries the UserComment row, row 20
 * (as on the X70), switched on: flags 3, type 7 (UNDEFINED), count 256, no callback, value
 * offset 0x184. Rows without a callback take their bytes from the IFD's source block plus that
 * offset (both writers: 0xc2dab0 -> 0xc2d670 and 0xc2e094 -> 0xc2d670 read `src + row[0x1c]`).
 * Every Exif IFD is written through exif_ifd_write 0xc20f94(src, position) (four callers). So this
 * part fills src + 0x184 .. + 0x284 with the comment and zero padding at that function's entry,
 * before stock reads it. Without a comment it writes nothing (stock's own bytes stay). Only the
 * JPEG/RAF header bytes being built change.
 * X-E3 1.32 has the same UserComment offset and count on both payloads, and X-T20 2.11 in its table
 * 0xec92c0, written through 0xc24b60.
 */
#include <stdint.h>
#include "x70mod.h"
#include "fm_source_comment.h"

enum { FM_USER_COMMENT_OFFSET = 0x184 };

/* exif_ifd_write(src, position[, mode]): fill the row's source bytes, then stock runs. */
void FM_UserComment_beforeWrite(unsigned int source, unsigned int position, unsigned int mode, unsigned int unused)
{
    (void)position; (void)mode; (void)unused;
    FM_UserComment_fill((void *)(uintptr_t)source, FM_USER_COMMENT_OFFSET);
}
/* The long form: on the X-T20 the mod region can lie beyond branch reach of the writer. */
FM_ARM32_LONG_ENTRY_ARGS_OBSERVER(exif_ifd_write, FM_UserComment_beforeWrite, FM_STOCK_WORD(exif_ifd_write));
