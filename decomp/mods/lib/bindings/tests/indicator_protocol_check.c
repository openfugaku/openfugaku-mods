/* The stock indicator draws only when no subscriber presents the change. */
#include "change.h"
#include "fujimod_bindings.h"
#include "x70_qfn.h"
#include <assert.h>
#include <string.h>

static struct FM_BindingChanged seen;
static int present, announced;

void FM_BindingChanged_emit(const struct FM_BindingChanged *change)
{
    seen = *change;
    ++announced;
    if (present) FM_bindingChangePresented();
}

unsigned int x70_mod_setting_id_for_owner(const void *owner)
{
    (void)owner;
    return 0x55;
}

static const struct x70_mod_setting setting = {.id = 0x55};

static int project(void *context, unsigned int key, struct x70_qfn_stock_choice *out)
{
    (void)context;
    if (key != 7) return 0;
    out->setting = 0x77;
    out->key = 9;
    return 1;
}

int main(void)
{
    struct x70_qfn_binding binding;
    memset(&binding, 0, sizeof binding);
    binding.owner = &binding;
    binding.setting = &setting;

    /* A subscriber presents the change: the stock indicator must not draw. */
    present = 1;
    assert(bindings_announce_change(&binding, 3) == 1);
    assert(announced == 1 && seen.setting == 0x55 && seen.key == 3);

    /* A subscriber declines: the stock indicator draws. */
    present = 0;
    assert(bindings_announce_change(&binding, 3) == 0);
    assert(announced == 2 && seen.setting == 0x55 && seen.key == 3);

    /* The enrollment's native projection is what the subscriber sees. */
    binding.stock_choice = project;
    present = 1;
    assert(bindings_announce_change(&binding, 7) == 1);
    assert(seen.setting == 0x77 && seen.key == 9);

    /* An action with no enrollment announces an empty setting. */
    assert(bindings_announce_change(0, 4) == 1);
    assert(seen.setting == 0 && seen.key == 4);
    return 0;
}
