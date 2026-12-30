#include "x70mod.h"
typedef unsigned int u32;
void ui_apply_setting(u32,u32);
void system_get_properties17_18(unsigned short *,unsigned short *);
X70_SHARED volatile u32 film_probe_last_directory,film_probe_last_file,film_probe_set_calls;

__attribute__((section(".text.x70mod_runtime")))
u32 film_probe_set(u32 argument)
{
    film_probe_set_calls++;
    ui_apply_setting(argument & 0xffff, argument >> 16);
    return 0;
}

__attribute__((section(".text.x70mod_runtime")))
u32 film_probe_last_file_query(u32 unused)
{
    unsigned short directory = 0, file = 0;
    (void)unused;
    system_get_properties17_18(&directory, &file);
    film_probe_last_directory = directory;
    film_probe_last_file = file;
    return 0;
}
