/* The saved choice of NEGATIVE. */
#include <assert.h>
#include <string.h>
#include "../negative_settings.h"
#include "saved.h"

int x70_settings_start(struct x70_settings_file *file, int period)
{
    (void)file;
    return period == 300 ? 0 : -1;
}

int main(void)
{
    static const char *const refused[] = {
        "{\"negative\":\"Maybe\"}", "{\"negative\":\"on\",\"x\":1}", "[]", "{\"negative\":1}",
        "{\"negative\":\"On\"}", "{\"negative\":\"OFF\"}",
    };
    assert(!strcmp(negative_settings.section, "film-negative"));
    accept(&negative_settings, "{\"negative\":\"on\"}", "{\"negative\":\"on\"}");
    for (unsigned int i = 0; i < sizeof refused / sizeof *refused; ++i)
        refuse(&negative_settings, refused[i]);
    assert(negative_enabled == 1);
    accept(&negative_settings, "{\"negative\":\"off\"}", "{}");
    assert(negative_enabled == 0);
    return 0;
}
