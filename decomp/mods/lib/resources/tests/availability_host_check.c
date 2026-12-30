#include <assert.h>
#include "x70_mod_settings.h"

struct row_input {
    unsigned int key;
    int status;
};

static struct row_input inputs[] = {
    {0x2000, 3},
    {0x2200, 3},
    {0x2400, 3},
    {0x0180, 0},
    {0x0180, 3},
};
static struct x70_mod_setting settings[sizeof(inputs) / sizeof(inputs[0])];
static struct x70_mod_setting_state states[sizeof(inputs) / sizeof(inputs[0])];
static unsigned int owners[sizeof(inputs) / sizeof(inputs[0])];
static unsigned int stock_calls;
static unsigned int stock_parent;
static unsigned int stock_key;

static unsigned int current(void *context)
{
    (void)context;
    return 0;
}

static unsigned int count(void *context)
{
    (void)context;
    return 1;
}

static unsigned int key(void *context, unsigned int index)
{
    assert(index == 0);
    return ((struct row_input *)context)->key;
}

static unsigned int resource(void *context, unsigned int index)
{
    (void)context;
    assert(index == 0);
    return 1;
}

static int row_status(void *context)
{
    return ((struct row_input *)context)->status;
}

int x70_settings_availability_stock(unsigned int parent, unsigned int child_key)
{
    ++stock_calls;
    stock_parent = parent;
    stock_key = child_key;
    return 2;
}

int x70_qfn_catalog_availability(unsigned int parent, unsigned int child_key, int *status)
{
    (void)parent;
    (void)child_key;
    (void)status;
    return 0;
}

static void register_row(unsigned int index, unsigned int parent)
{
    settings[index] = (struct x70_mod_setting) {
        .parent_setting = parent,
        .row_key = inputs[index].key,
        .context = &inputs[index],
        .current = current,
        .count = count,
        .key = key,
        .resource = resource,
        .row_status = row_status,
        .native_transaction = {
            .owner = X70_MOD_SETTING_MOD_RAM,
        },
    };
    assert((x70_mod_setting_register)(&settings[index], &states[index], &owners[index]) == 0);
}

int main(void)
{
    register_row(0, 7);
    register_row(1, 7);
    register_row(2, 7);

    assert(x70_mod_setting_availability(7, 0x2000) == 3);
    assert(x70_mod_setting_availability(7, 0x2200) == 3);
    assert(x70_mod_setting_availability(7, 0x2400) == 3);
    assert(x70_mod_setting_availability(7, 0x2600) == 2);
    assert(stock_calls == 1);
    assert(stock_parent == 7 && stock_key == 0x2600);

    register_row(3, 5);
    assert(x70_mod_setting_availability(5, 0x0180) == 0);
    register_row(4, 5);
    assert(x70_mod_setting_availability(5, 0x0180) == 3);
    assert(stock_calls == 1);

    /* An open layout pass asks stock once per (id, key); a new pass asks again. */
    x70_mod_setting_availability_scope(1);
    assert(x70_mod_setting_availability(9, 0x10) == 2);
    assert(x70_mod_setting_availability(9, 0x10) == 2);
    assert(x70_mod_setting_availability(9, 0x11) == 2);
    assert(stock_calls == 3);
    x70_mod_setting_availability_scope(1);
    assert(x70_mod_setting_availability(9, 0x10) == 2);
    assert(stock_calls == 4);
    x70_mod_setting_availability_scope(0);
    assert(x70_mod_setting_availability(9, 0x10) == 2);
    assert(x70_mod_setting_availability(9, 0x10) == 2);
    assert(stock_calls == 6);

    /* A bypassing query neither reads nor fills the cache. */
    x70_mod_setting_availability_scope(1);
    assert(x70_mod_setting_availability(9, 0x20) == 2);
    assert(stock_calls == 7);
    x70_mod_setting_availability_uncached(1);
    assert(x70_mod_setting_availability(9, 0x20) == 2);
    assert(x70_mod_setting_availability(9, 0x21) == 2);
    x70_mod_setting_availability_uncached(0);
    assert(stock_calls == 9);
    assert(x70_mod_setting_availability(9, 0x21) == 2);
    assert(stock_calls == 10);
    assert(x70_mod_setting_availability(9, 0x21) == 2);
    assert(stock_calls == 10);
    x70_mod_setting_availability_scope(0);
    return 0;
}
