/* The settings document's recursions, for the stack budget check: a save
 * emits one level per section path component, merge recurses once per JSON
 * nesting level up to X70_JSON_DEPTH plus the call that refuses, and an edit
 * descends once per key of its path. */
#include "fm_json.h"
#include "fm_stack_budget.h"
#include "x70_settings.h"

FM_STACK_RECURSION(emit_sections, X70_SETTINGS_SECTION_DEPTH);
FM_STACK_RECURSION(merge, X70_JSON_DEPTH + 2);
/* An edit's path has at most three keys; the level past the last emits. */
FM_STACK_RECURSION(replace_path, 4);
