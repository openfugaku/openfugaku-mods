/* json.c's structure check recurses once per nesting level: depths 0 to
 * X70_JSON_DEPTH, and the call that refuses one level deeper. */
#include "fm_json.h"
#include "fm_stack_budget.h"

FM_STACK_RECURSION(verify, X70_JSON_DEPTH + 2);
