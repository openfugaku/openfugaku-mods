/* api.h for AArch64 mods: the selected firmware's ledger declarations.
 * decomp/tools/aarch64_api.py writes api.generated.h beside each AArch64
 * target's symbols.tsv; the AArch64 compiler profile puts that directory on
 * the include path. The X70 api.h is an ILP32 API and is never used here. */
#include "api.generated.h"
