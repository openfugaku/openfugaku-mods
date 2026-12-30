/* Table preparation runs on the still task, whose VFP context is unknown.
 * Keep the shared algorithms unchanged and compile their copies with core
 * registers only, including structure copies in the setting resolver. */
#pragma GCC target("general-regs-only")
#pragma GCC optimize("no-strict-aliasing")
#pragma GCC optimize("no-tree-loop-distribute-patterns")
#include "../color_chrome.c"
#include "../packed.c"
#include "../setting.c"
