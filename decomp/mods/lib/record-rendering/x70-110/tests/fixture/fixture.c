#include "x70mod.h"
#include "x70_record_rendering.h"

__attribute__((section(".text.x70mod_runtime")))
int rendering_fixture_begin(unsigned int generation) { return x70_record_rendering_begin(generation); }
__attribute__((section(".text.x70mod_runtime")))
int rendering_fixture_end(unsigned int generation) { return x70_record_rendering_end(generation); }
__attribute__((section(".text.x70mod_runtime")))
int rendering_fixture_ready(unsigned int generation) { return x70_record_rendering_ready(generation); }
