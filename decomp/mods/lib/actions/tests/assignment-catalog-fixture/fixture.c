/* A checked bootstrap codec must resolve the build-local vocabulary. */
#include "../../../settings/generated/controls_function.h"
#include "actions.generated.h"
#include "bindings.generated.h"
#include "fm_action_declare.h"
#include "x70mod.h"

static void run(uint32_t item)
{
    (void)item;
}

FM_ACTION(catalog_fixture_command,
    .label = "CATALOG FIXTURE",
    .name = "catalog_fixture_saved",
    .run = run,
    .assign = FM_ASSIGN_FN | FM_ASSIGN_CONTROL);

uint32_t catalog_fixture_action_id(void)
{
    return X70_ACTION_CATALOG_FIXTURE_SAVED;
}

uint32_t catalog_fixture_binding_id(void)
{
    return FUJIMOD_BINDING_CATALOG_FIXTURE_SAVED;
}

X70_TOOL_ENTRY(catalog_fixture_action_id);
X70_TOOL_ENTRY(catalog_fixture_binding_id);
